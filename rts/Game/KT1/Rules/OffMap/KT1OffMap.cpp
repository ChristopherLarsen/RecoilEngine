/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: OffMap (version 1). Aircraft of human players that stray off the playable rectangle are ordered back
// (port 03-072, Core/OffMap/OffMapCore.h has the pure parts).
//
// Switch:     mod option kt1_offmap = 1 (default) / 0 / check
// Config:     data/kt1/offmap.json (OffMapConfig.h): the zone width, the scan and watcher periods, the on-map
//             limit, the return inset and the allowed-time values, and the optional playable rectangle
//             (x0, z0, x1, z1 in elmos; unset, the map's own playable rectangle (MapTerrain), else the whole map)
// Phases:     AfterUnits  runs the watchers that are due, then scans the zone units (a watcher begun by the scan
//             starts counting at the next watcher step)
// Events:     none; the scan takes up units that exist already, and a watcher whose unit is gone is dropped
// State:      per watched unit: the on/off second counts (saved)
// Writes:     orders only, through the SimContext: clear the unit's orders, then a move to the nearest playable
//             point at the terrain height. In check mode they are skipped (the contract in KT1Register.h)
// Check:      as above; no value is published, the Lua side has no counterpart to compare against
// Defs:       per unit def, in Start: a bomber when customParam bomber = 1 or the eco_code carries -BOMB- or
//             -HBOMB- (the naming KT1Damage reads); a transport when customParam air_transport = 1 (as
//             AirAttack reads it) or the def is a transport unit with a capacity. "Has a target" is read at
//             watch time from the unit's weapons (CWeapon::HaveTarget), a weapon whose name carries "death"
//             (sp_death..., as elsewhere in the port) not counting
// Rule:       every scan_every_s, an air unit (unitDef->IsAirUnit()) in a border zone, not already watched,
//             whose team a human leads (a team with a skirmish AI in it, the Gaia team and leaderless teams are
//             never watched) gets a watcher; fake contacts are left out (Fakes::Is, seesFakes = false). Every
//             watcher_every_s each watcher steps once (OffMapCore.h):
//             more than on_map_s counted seconds on the map ends it; off the map, past the allowed seconds
//             (its speed in map units/s; a bomber's speed over bomber_divisor; a transport's transport_s; a
//             chasing unit's speed times chasing_mult, which wins) the unit's orders are cleared and it is
//             ordered to the nearest playable point, again each second while it stays off
// Determinism: the scan walks the active units, the watchers step in ascending id (std::map); no other order
//             reaches a result; float maths in Core in one fixed order
// Doc:        game-build docs/engine/rules/offmap.md

#include "Game/KT1/Data/Check.h"
#include "OffMapConfig.h"

#include <map>
#include <string>
#include <vector>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/OffMap/OffMapCore.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/Players/PlayerHandler.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1 {
namespace {

using Core::SimHost::Phase;
namespace OM = Core::OffMap;

constexpr const char* NAME = "OffMap";
constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when the saved fields change

bool Bomber(const UnitDef& ud) {
	if (DefParams::Is(ud, "bomber", "1")) return true;
	const std::string code = DefParams::Text(ud, "eco_code");
	return OM::BomberCode(code);
}

bool Transport(const UnitDef& ud) {
	return OM::Transports(DefParams::Is(ud, "air_transport", "1"), ud.IsTransportUnit() || ud.transportCapacity > 0,
		DefParams::Num(ud, "spc_carry_storage_slots").value_or(0.0f) > 0.0f);
}

// a weapon with a target that is not a death weapon (sp_death...): the unit is chasing
bool Chasing(const CUnit& u) {
	for (const CWeapon* w : u.weapons) {
		if (w != nullptr && w->weaponDef != nullptr && w->HaveTarget() && w->weaponDef->name.find("death") == std::string::npos) return true;
	}
	return false;
}

class OffMap : public Rule {
public:
	OffMap() : Rule({NAME, 1, true, "", true, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("zone_width", config.zone_width);
		v.Add("scan_every_s", config.scan_every_s);
		v.Add("watcher_every_s", config.watcher_every_s);
		v.Add("on_map_s", config.on_map_s);
		v.Add("inset", config.inset);
		v.Add("bomber_divisor", config.bomber_divisor);
		v.Add("transport_s", config.transport_s);
		v.Add("chasing_mult", config.chasing_mult);
		v.Add("x0", config.x0);
		v.Add("z0", config.z0);
		v.Add("x1", config.x1);
		v.Add("z1", config.z1);
	}

	void Start() override {
		params = {config.zone_width, config.inset, config.on_map_s, config.bomber_divisor, config.transport_s, config.chasing_mult};
		scanSteps = Core::Rate::Every(config.scan_every_s);
		watchSteps = Core::Rate::Every(config.watcher_every_s);
		configRect = {config.x0, config.z0, config.x1, config.z1};
		configSet = config.x0 >= 0.0f && config.z0 >= 0.0f && config.x1 >= 0.0f && config.z1 >= 0.0f;
		wholeRect = {0.0f, 0.0f, float(mapDims.mapx * SQUARE_SIZE), float(mapDims.mapy * SQUARE_SIZE)};
		rect = ChosenRect();
		const auto& uds = unitDefHandler->GetUnitDefsVec();
		kinds.assign(uds.size(), OM::Kind::Normal);
		for (size_t id = 1; id < uds.size(); ++id) {
			const UnitDef& ud = uds[id];
			kinds[id] = OM::Classify(Bomber(ud), Transport(ud));
		}
		watchers.clear();
		Phases::Add(NAME, Phase::AfterUnits, 0, 0, [this](const SimContext& c) { Step(c); });
	}

	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		out.U32(static_cast<uint32_t>(watchers.size()));
		for (const auto& [id, w] : watchers) {
			out.I32(id);
			out.I32(w.onSeconds);
			out.I32(w.offSeconds);
			out.F32(w.allowedS);
		}
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != SAVE_VERSION) return false;
		watchers.clear();
		for (uint32_t n = in.U32(); n > 0 && in.Ok(); --n) {
			const int id = in.I32();
			OM::Watcher w;
			OM::Begin(w, params);
			w.onSeconds = in.I32();
			w.offSeconds = in.I32();
			w.allowedS = in.F32();
			if (in.Ok()) watchers[id] = w;
		}
		return in.Ok();
	}

private:
	// a team's human: a valid team, not Gaia, with a player as leader and no skirmish AI playing it
	static bool HumanTeam(int team) {
		if (team < 0 || team == teamHandler.GaiaTeamID() || !teamHandler.IsValidTeam(team)) return false;
		const CTeam* t = teamHandler.Team(team);
		if (t == nullptr || !t->HasLeader() || !playerHandler.IsValidPlayer(static_cast<unsigned>(t->GetLeader()))) return false;
		return !skirmishAIHandler.HasSkirmishAIsInTeam(team);
	}

	OM::Kind KindOf(const CUnit& u) const {
		const int d = u.unitDef->id;
		return (d >= 0 && d < static_cast<int>(kinds.size())) ? kinds[d] : OM::Kind::Normal;
	}

	// KT1 hot
	void Step(const SimContext& c) {
		rect = ChosenRect();
		if (c.frame % watchSteps == 0) Watch(c);
		if (c.frame % scanSteps == 0) Scan();
	}

	// KT1 hot
	void Scan() {
		for (CUnit* u : unitHandler.GetActiveUnits()) {
			if (u == nullptr || u->isDead || u->beingBuilt || !u->unitDef->IsAirUnit() || Fakes::Is(u)) continue;
			if (watchers.count(u->id) != 0 || !HumanTeam(u->team)) continue;
			const OM::BorderZone zone = OM::Zone(rect, u->pos.x, u->pos.z, params.zoneWidth);
			if (zone == OM::BorderZone::Inside || zone == OM::BorderZone::Far) continue;
			OM::Watcher w;
			OM::Begin(w, params);
			watchers[u->id] = w;
		}
	}

	// KT1 hot
	void Watch(const SimContext& c) {
		for (auto it = watchers.begin(); it != watchers.end();) {
			CUnit* u = unitHandler.GetUnit(it->first);
			if (u == nullptr || u->isDead || u->beingBuilt || !u->unitDef->IsAirUnit() || Fakes::Is(u) || !HumanTeam(u->team)) {
				it = watchers.erase(it);
				continue;
			}
			const bool onMap = OM::OnMap(rect, u->pos.x, u->pos.z);
			const float allowed = OM::AllowedFromDef(u->unitDef->speed, SQUARE_SIZE, KindOf(*u), Chasing(*u), params);
			if (OM::Step(it->second, onMap, allowed) == OM::StepResult::Order) Send(c, *u);
			if (it->second.active) ++it;
			else it = watchers.erase(it);
		}
	}

	// the map's playable rectangle can change in play (MapTerrain::SetPlayable), so it is read again at each use
	OM::Rect ChosenRect() const {
		const auto& b = Core::TerrainTypes::PathBounds();
		return OM::ChooseRect(configSet, configRect, b.bounded, {b.x0, b.z0, b.x1, b.z1}, wholeRect);
	}

	void Send(const SimContext& c, CUnit& u) {
		const OM::Point p = OM::NearestPoint(rect, u.pos.x, u.pos.z, params.inset);
		const float3 at(p.x, CGround::GetHeightReal(p.x, p.z), p.z);
		c.Order(u.id, Command(CMD_STOP));
		c.Order(u.id, Command(CMD_MOVE, at));
	}

	OffMapConfig config;
	OM::Params params;
	OM::Rect rect{0.0f, 0.0f, 0.0f, 0.0f};
	OM::Rect configRect, wholeRect;
	bool configSet = false;
	int scanSteps = 1;
	int watchSteps = 1;
	std::vector<OM::Kind> kinds;                 // per unit def id
	std::map<int, OM::Watcher> watchers;         // unit id -> watcher, ascending
};

} // namespace

KT1_REGISTER_SYSTEM(OffMap, 4857, OffMap)

} // namespace KT1
