/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: VisionPoints (version 1). Port leaves 12-060 (death vision) and 12-061 (vision markers); the point that remote
// viewing (12-049..051) places.
//
// A point is a marker unit (def spc_vision_point: no model, cloaked, radar and sonar stealth, neutral, blocks and stops
// nothing) of the army's team, with sight (and optionally omni) of the point's radius, removed at its end.
// Unit data:  customParams kt1_visionpoints_death_r (map units) and kt1_visionpoints_death_s (seconds; 0 or none: forever)
// Switch:     mod option kt1_visionpoints (default on; nothing happens until a def or a call asks for a point)
// Config:     data/kt1/visionpoints.json: elmos_per_mu
// Lua (synced): Spring.KT1.VisionPoints.Add(team, x, z, radius, seconds [, omni]) -> point id (the marker's unit id) or nil
//               Spring.KT1.VisionPoints.Move(id, x, z)   Spring.KT1.VisionPoints.Remove(id)
// Remote viewing (12-049..051, PARITY:IN8a): a def with kt1_visionpoints_rv_r gets the map-target order CMD_REMOTE_VIEW. Every
//   order pays kt1_visionpoints_rv_charge energy over one second (only steps paid in full count, a shortage waits; a
//   new order meanwhile only changes the place). Then one point of rv_r, seeing into water too, stands at the place and the
//   unit pays kt1_visionpoints_rv_upkeep per second; idle it pays nothing. Upkeep not met in full, its sensor switch off or
//   the army's store run empty take the view away; it is back kt1_visionpoints_rv_cooldown seconds later.
//   The rule itself is Core/VisionPoints/VisionPoints.h, Viewer. The upkeep is the unit's own (Economy::AddUpkeep), so
//   adjacency, the unit card and the army's demand count it; eco_upkeep_energy must be 0 on such a def.
// A shell's split leaves one through VisionPointsApi (Damage: frag_sight_r, frag_sight_s).
// A death point is left only where a finished aircraft comes down (LeavesSight), and is made at the next step (a unit is not
// created inside a death call-in).
// Determinism: points in id order; synced reads only.
// Saved game: Persist::Saved, Core/VisionPoints/VisionPoints.h (the markers are units, saved by the engine).
// ORDER: 4004, before IntelCoverage (4005).

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/CommandHooks.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/UnitCap/UnitCapWorld.h"
#include "Game/KT1/Rules/VisionPoints/VisionPointsApi.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {
namespace {

namespace VP = Core::VisionPoints;
namespace IC = Core::IntelCoverage;
constexpr const char* NAME = "VisionPoints";
using VP::MARKER;
constexpr int32_t CMD_REMOTE_VIEW = 39570;   // DESIGN: our own order id
constexpr int FALLBACK_ORDER = 4004;         // DESIGN: the rule's own place
constexpr float CHECK_S = 0.5f;              // PARITY:IN8a RemoteViewing.lua:182-186

class VisionPoints : public Rule {
public:
	VisionPoints() : Rule({NAME, 1, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		const int n = unitDefHandler->NumUnitDefs();
		deathR.assign(n + 1, 0);
		deathS.assign(n + 1, 0);
		rv.assign(n + 1, {});
		grows.assign(n + 1, 0);
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			deathR[d] = DefNum(ud, "visionpoints", "death_r", 0);
			deathS[d] = DefNum(ud, "visionpoints", "death_s", 0);
			rv[d] = {DefNum(ud, "visionpoints", "rv_r", 0), DefNum(ud, "visionpoints", "rv_charge", 0),
				DefNum(ud, "visionpoints", "rv_upkeep", 0), DefNum(ud, "visionpoints", "rv_cooldown", 0)};
			anyViewer = anyViewer || rv[d].r > 0;
			grows[d] = DefNum(ud, "intel", "expand_max", 0) > 0;
		}
		CommandHooks::AddFallback(NAME, FALLBACK_ORDER, [this](const CUnit* u, const Command& c, Faked) { return Order(u, c); });
		// The original hands over a new unit: its charge and its view are gone. The upkeep and the old marker go at the next step.
		SimHooks::AddUnitGiven(NAME, 0, [this](const CUnit* u, int oldTeam, int newTeam) {
			const auto it = state.viewers.find(u->id);
			if (oldTeam != newTeam && it != state.viewers.end()) it->second = VP::Handed(it->second);
		});
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) {
			if (u->unitDef->name == MARKER) {
				state.Destroyed(u->id);
				return;
			}
			const int d = u->unitDef->id;
			const bool inAir = u->IsCrashing() || (u->unitDef->canfly && u->IsInAir() && !u->IsInWater());
			if (d < (int)deathR.size() && deathR[d] > 0 && VP::LeavesSight(u->beingBuilt, u->kt1Stored, u->removedNotKilled, inAir)) state.deaths.push_back({u->team, u->pos.x, u->pos.z, deathR[d], deathS[d]});
			if (d < (int)grows.size() && grows[d] != 0 && !u->removedNotKilled && u->realLosRadius > 0)
				state.shrinks.push_back({u->team, u->pos.x, u->pos.z, static_cast<float>(u->realLosRadius) / config.elmos_per_mu, 0});
		});
	}

	void GameFrame(int f) override {
		if (f == GAME_SPEED) {   // PARITY:MR1 one second in
			const std::string on = MatchFacts::Given("civilian_reveal").value_or("");
			if (on == "1" || on == "true") RevealCivilians(f);
		}
		for (const VP::Left& p : state.deaths) Add(p.team, p.x, p.z, p.r, p.s, false, f);
		state.deaths.clear();
		for (const VP::Left& p : state.shrinks)
			if (const int32_t id = Add(p.team, p.x, p.z, VP::ShrunkRadius(p.r, 0, GAME_SPEED), 0, false, f); id >= 0) {
				state.AddShrinking(id, f, p.r, GAME_SPEED);
				OtherSenses(id, p.r);
			}
		state.shrinks.clear();
		for (const int32_t id : state.Expire(f)) Drop(id);
		Shrink(f);
		if (anyViewer) {
			// VisionPoints starts at 4004, before the economy exists (4620).
			// Register on the first frame, before exposing any viewer commands.
			if (consumer == 0 && Economy::Active()) consumer = Economy::AddConsumer(NAME, this, &VisionPoints::Granted);
			Viewers(f);
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Add", LAdd);
		LuaPushRawNamedCFunc(L, "Move", LMove);
		LuaPushRawNamedCFunc(L, "Remove", LRemove);
	}

	uint32_t MinLoadVersion() const override { return VP::OLD_SAVE_VERSION; }
	uint32_t SaveVersion() const override { return VP::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version < VP::OLD_SAVE_VERSION || version > VP::SAVE_VERSION || !state.Load(in, version)) return false;
		for (const int32_t id : state.Markers())   // DS-000206: the units are loaded by now, their draw state is not saved
			if (CUnit* m = Marker(id)) Hide(*m);
		return true;
	}

	void Leave(const VP::Left& p) { state.deaths.push_back(p); }

	// a point for team at x, z; its marker's id, else -1
	int32_t Add(int32_t team, float x, float z, float r, float seconds, bool omni, int f, bool water = false) {
		const UnitDef* def = unitDefHandler->GetUnitDefByName(std::string(MARKER));
		if (def == nullptr || r <= 0) return -1;
		CUnit* m = Doors::Create(def, x, 0, z, 0, team);
		if (m == nullptr) return -1;
		Hide(*m);
		m->SetNeutral(true);                                             // KT1 lint: allow direct-write nothing targets it
		m->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);   // KT1 lint: allow direct-write blocks nothing
		m->UnBlock();                                                    // KT1 lint: allow direct-write blocks nothing
		m->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);   // KT1 lint: allow direct-write stops no shot
		m->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);   // KT1 lint: allow direct-write never picked
		Doors::Param(*m, "int_vision_live", r * config.elmos_per_mu, Doors::ALLIED);
		m->realLosRadius = static_cast<int>(r * config.elmos_per_mu);
		m->realAirLosRadius = m->realLosRadius;
		m->ChangeLos(m->realLosRadius, m->realAirLosRadius);
		if (IntelCoverage* cov = IntelCoverage::Find()) {
			cov->SetRadius(m->id, IC::VISION, r);
			if (omni) cov->SetRadius(m->id, IC::OMNI, r);
			if (water) cov->SetRadius(m->id, IC::WATER_VISION, r);
		}
		state.Add(m->id, f, seconds, GAME_SPEED);
		return m->id;
	}

private:
	static bool Civilian(int32_t t) { return t != teamHandler.GaiaTeamID() && UnitCapWorld::ScoreValue(t, "mch_civilian") == 1; }

	// PARITY:MR1 sight over every civilian unit, mobile ones too; it stays where the unit was. One circle per side: allies share sight
	void RevealCivilians(int f) {
		std::map<int32_t, int32_t> sides;   // ally team -> the army that carries its circles
		for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t)
			if (t != teamHandler.GaiaTeamID() && !Civilian(t) && !teamHandler.Team(t)->isDead) sides.emplace(teamHandler.AllyTeam(t), t);
		std::vector<VP::Left> seen;
		for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) {
			if (!Civilian(t)) continue;
			for (const CUnit* u : unitHandler.GetUnitsByTeam(t)) {
				if (u->unitDef->name == MARKER) continue;
				const auto& cp = u->unitDef->customParams;
				const auto own = cp.find("int_vision");
				const float vision = (own != cp.end() ? MatchFacts::ToNumber(own->second) : std::nullopt).value_or(u->unitDef->losRadius / config.elmos_per_mu);
				for (const auto& [side, army] : sides)
					if (side != u->allyteam) seen.push_back({army, u->pos.x, u->pos.z, VP::RevealRadius(vision), VP::REVEAL_S});
			}
		}
		for (const VP::Left& p : seen) Add(p.team, p.x, p.z, p.r, p.s, false, f);
	}

	// PARITY:IN8b (XRB3301_script.lua:40-56, lua/sim/VizMarker.lua OnCreate): the original's marker names no sense, so it gets water sight,
	// radar and omni too, at the radius the viewer died with; only its sight shrinks, the others go with the marker
	static void OtherSenses(int32_t id, float r) {
		if (IntelCoverage* cov = IntelCoverage::Find())
			for (const IC::Kind kind : {IC::WATER_VISION, IC::RADAR, IC::OMNI}) cov->SetRadius(id, kind, r);
	}

	// PARITY:IN8b the circle a killed growing viewer leaves gets smaller each tick
	void Shrink(int f) {
		IntelCoverage* cov = IntelCoverage::Find();
		if (cov == nullptr) return;
		for (const auto& [id, p] : state.points) {
			if (p.from <= 0) continue;
			const float r = VP::State::RadiusAt(p, f, GAME_SPEED);
			if (r != VP::State::RadiusAt(p, f - 1, GAME_SPEED) && Marker(id) != nullptr) cov->SetRadius(id, IC::VISION, r);
		}
	}

	struct Rv { float r = 0, charge = 0, upkeep = 0, cooldown = 0; };

	const Rv& RvOf(const CUnit& u) const { return rv[u.unitDef->id]; }

	VP::Times TimesOf(const CUnit& u) const {
		return {static_cast<int32_t>(CHECK_S * GAME_SPEED), static_cast<int32_t>(RvOf(u).cooldown * GAME_SPEED)};
	}

	static bool SwitchedOn(const CUnit& u) {
		constexpr auto cap = Core::Toggles::Cap::Intel;
		return Toggles::Active() && Toggles::Test(u.id, cap) ? Toggles::Working(u.id, cap) : u.activated;
	}

	// new viewers get the order; gone ones lose their point; each other one takes a step, and its marker and upkeep follow
	void Viewers(int f) {
		for (const CUnit* cu : unitHandler.GetActiveUnits()) {
			if (cu->beingBuilt || RvOf(*cu).r <= 0 || state.viewers.count(cu->id) != 0) continue;
			CUnit& u = *unitHandler.GetUnit(cu->id);
			SCommandDescription c;
			c.id = CMD_REMOTE_VIEW;
			c.type = CMDTYPE_ICON_MAP;
			c.name = "Remote view";
			c.action = "remoteview";
			c.tooltip = "See a point of the map while energy lasts";
			Doors::InsertDesc(u, c);
			state.viewers[u.id] = {};
		}
		const SimContext ctx = Doors::Now();
		for (auto it = state.viewers.begin(); it != state.viewers.end();) {
			VP::Viewer& v = it->second;
			const CUnit* u = Doors::Living(it->first);
			if (u == nullptr) {
				Unplace(v);
				it = state.viewers.erase(it);
				continue;
			}
			float share = 0;
			if (!Economy::Active() || RvOf(*u).upkeep <= 0) share = 1;
			else if (!Economy::UpkeepShare(ctx, u->id, share)) share = 0;
			v.Step(f, SwitchedOn(*u), !Economy::StoreDepleted(ctx, u->team), share, TimesOf(*u));
			if (v.charging) Charge(ctx, *u, v, f);
			Follow(ctx, *u, v, f);
			++it;
		}
	}

	// one step of the charge, cheaper beside generators as the upkeep is when it starts
	void Charge(const SimContext& ctx, const CUnit& u, VP::Viewer& v, int f) {
		const float charge = RvOf(u).charge;
		const float sps = static_cast<float>(Core::Rate::StepsPerSecond());
		if (consumer != 0 && charge > 0 && !(v.cost > 0) && v.paid == 0 && v.rest == 0) {
			float energy = 1, mass = 1, upkeep = 1;
			Economy::Adjacency(ctx, u.id, energy, mass, upkeep);
			v.Price(charge * upkeep);
		}
		if (!(v.cost > 0)) { v.Free(f, sps, TimesOf(u)); return; }
		const float want = v.Ask(sps);
		if (want > 0) Economy::Request(ctx, u.team, {0, want}, consumer, -1, static_cast<uint32_t>(u.id));
	}

	// the marker and the standing upkeep as the viewer's state has them
	void Follow(const SimContext& ctx, const CUnit& u, VP::Viewer& v, int f) {
		if (v.drain != v.drawn && Economy::Active()) {
			Economy::AddUpkeep(ctx, u.id, {0, v.drain ? RvOf(u).upkeep : -RvOf(u).upkeep});
			v.drawn = v.drain;
		}
		CUnit* m = state.points.contains(v.point) ? Marker(v.point) : nullptr;
		if (!v.show || (m != nullptr && m->team != u.team)) {
			Unplace(v);
			m = nullptr;
		}
		if (!v.show || (m != nullptr && v.px == v.vx && v.pz == v.vz)) return;
		if (m != nullptr) Doors::Place(*m, v.vx, v.vz);
		else v.point = Add(u.team, v.vx, v.vz, RvOf(u).r, 0, false, f, true);
		v.px = v.vx;
		v.pz = v.vz;
	}

	void Unplace(VP::Viewer& v) {
		if (state.Remove(v.point)) Drop(v.point);
		v.point = -1;
	}

	Fallback Order(const CUnit* u, const Command& c) {
		if (c.GetID() != CMD_REMOTE_VIEW) return Fallback::Pass;
		const auto it = state.viewers.find(u->id);
		if (it == state.viewers.end() || c.GetNumParams() < 3) return Fallback::Done;
		if (!float3(c.GetParam(0), 0, c.GetParam(2)).IsInBounds()) return Fallback::Done;
		it->second.Order(c.GetParam(0), c.GetParam(2));
		return Fallback::Done;
	}

	static void Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
		VisionPoints* r = static_cast<VisionPoints*>(self);
		const int32_t id = static_cast<int32_t>(tag);
		const auto it = r->state.viewers.find(id);
		const CUnit* u = Doors::Living(id);
		// What is drawn counts toward the running tick; with no charge waiting, rejecting returns the exact amount drawn
		if (it != r->state.viewers.end() && u != nullptr && it->second.Grant(gs->frameNum, share, static_cast<float>(Core::Rate::StepsPerSecond()), r->TimesOf(*u))) return;
		Economy::Running()->Done(false);
	}

	static void Hide(CUnit& m) {
		m.engineDrawMask = 0;   // KT1 lint: allow direct-write never drawn. Draw state
		m.noDraw = true;        // KT1 lint: allow direct-write the passes of our own (building pads, the shape behind a hill) read this one. Draw state
		m.noMinimap = true;     // KT1 lint: allow direct-write not on the minimap. Draw state
	}

	static CUnit* Marker(int32_t id) {
		CUnit* m = id >= 0 ? Doors::Living(id) : nullptr;
		return m != nullptr && m->unitDef->name == MARKER ? m : nullptr;
	}

	static void Drop(int32_t id) {
		CUnit* m = Marker(id);
		if (m == nullptr) return;
		// PARITY:faf-re entity/intel/CIntelPosHandle.cpp:169-175: a marker's sight goes with it. The stock engine keeps a dead unit's for 1.5 s more
		losHandler->UnitTaken(m, m->team, m->team);
		Doors::Kill(*m, false, true);   // reclaimed: no wreck, no death effects
	}

	static VisionPoints* SyncedSelf(lua_State* L) {
		VisionPoints* r = static_cast<VisionPoints*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static int LAdd(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = r->Add(luaL_checkint(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4),
			luaL_optfloat(L, 5, 0), luaL_optboolean(L, 6, false), gs->frameNum);
		if (id < 0) return 0;
		lua_pushnumber(L, id);
		return 1;
	}
	static int LMove(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = luaL_checkint(L, 1);
		CUnit* m = r->state.points.count(id) ? Marker(id) : nullptr;
		if (m != nullptr) Doors::Place(*m, luaL_checkfloat(L, 2), luaL_checkfloat(L, 3));
		return 0;
	}
	static int LRemove(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = luaL_checkint(L, 1);
		if (r->state.Destroyed(id)) Drop(id);
		return 0;
	}

	VP::Config config;
	VP::State state;
	std::vector<float> deathR, deathS;   // per def id
	std::vector<uint8_t> grows;          // per def id: its sight grows (IN8b)
	std::vector<Rv> rv;                  // per def id: remote viewing
	bool anyViewer = false;
	Economy::ConsumerId consumer = 0;
};

} // namespace

void VisionPointsApi::Leave(int32_t team, float x, float z, float r, float seconds) {
	auto* rule = static_cast<VisionPoints*>(Registry::Get().Find(NAME));
	if (rule != nullptr && rule->Enabled()) rule->Leave({team, x, z, r, seconds});
}

KT1_REGISTER_SYSTEM(VisionPoints, 4004, VisionPoints)

} // namespace KT1
