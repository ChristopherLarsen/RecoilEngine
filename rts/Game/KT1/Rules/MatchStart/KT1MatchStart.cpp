/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchStart (version 2; LUA-FREE S27). The start layout, the prebuilt start, the early-attack restriction, the armies' start units.
//
// Replaces:   LuaRules/Gadgets/mch_start.lua, game_spawn.lua and the layout of gamedata/mch_logic.lua (REQ MCH-005, CMD-001 R1, R2). Two H07
//             passes keep the gadgets' places (StartPasses.cpp).
// Switch:     mod option kt1_matchstart (default off)
// Config:     data table gamedata/match_times (start), not design: mch_recall_roster (protect_radius), the match options, data/map_list.json; the values are saved
// Timer:      KT1::MatchStart
// Lua:        Spring.KT1.MatchStart (MatchStartLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: a draw that rounds up past its range (float) is kept in it; the Lua then indexed past its list.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Lifecycle/Lifecycle.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Relations/Relations.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace MS = Core::MatchStart;

namespace {
constexpr const char* NAME = "MatchStart";
constexpr int VERSION = 2;                             // DESIGN: v2 runs the gadgets' call-ins itself
constexpr size_t POINT = 3;                            // DESIGN: a point order's parameters
constexpr float PREBUILT_GAP = 64, PREBUILT_Z = 96;    // DESIGN (mch_start.lua): elmos between and before the prebuilt units
} // namespace

MatchStart::MatchStart() : Rule({NAME, VERSION, true, "LuaRules/Gadgets/mch_start.lua, game_spawn.lua", false, false, true, Core::Registry::Persist::Saved}) {}

MatchStart* MatchStart::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<MatchStart*>(r) : nullptr;
}
void MatchStart::Start() { CTimeProfiler::RegisterTimer("KT1::MatchStart"); }
void MatchStart::Save(Core::Registry::Writer& w) const {
	MS::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
	std::vector<MS::Seated> further = seated;
	a(further);
}
bool MatchStart::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version < 1 || version > MS::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	seated.clear();
	if (version >= 2) a(seated);
	return a.Ok();
}

bool MatchStart::Civilian(int32_t team) const {
	const auto& keys = teamHandler.Team(team)->GetAllValues();
	const auto it = keys.find("civilian");
	return it != keys.end() && Core::Relations::CivilianKey(it->second);
}

std::vector<int32_t> MatchStart::Teams() const {
	std::vector<int32_t> out;
	for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) {
		if (t == teamHandler.GaiaTeamID()) continue;
		// Civilian scenario groups have no player start, commander or start base.
		if (!Civilian(t)) out.push_back(t);
	}
	return out;
}

MS::Layout MatchStart::MakeLayout(MS::Spec spec) {
	const std::vector<int32_t> teams = Teams();
	std::vector<MS::Seat> seats = Further();
	std::erase_if(seats, [&teams](const MS::Seat& s) { return std::find(teams.begin(), teams.end(), s.team) == teams.end(); });
	std::vector<MS::Point> starts;
	for (const int32_t t : teams) {
		const float3& p = teamHandler.Team(t)->GetStartPos();
		starts.push_back({p.x, p.z});
	}
	MS::AddSeats(spec, teams, seats, starts);
	spec.centreX = static_cast<float>(mapDims.mapx * SQUARE_SIZE) / 2;   // DESIGN: the middle
	spec.centreZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE) / 2;   // DESIGN: the middle
	state.positions.clear();
	state.pointOf.clear();
	seated.clear();
	state.hasLayout = !teams.empty();
	if (teams.empty()) return {};
	const MS::Layout l = MS::Assign(spec);
	for (size_t i = 0; i < teams.size(); ++i) {
		const int32_t p = l.pointOf[i];
		if (p < 1 || static_cast<size_t>(p) > spec.points.size()) continue;
		const MS::Point& at = spec.points[p - 1];
		state.positions[teams[i]] = {at.x, CGround::GetHeightReal(at.x, at.z), at.z};
		state.pointOf[teams[i]] = p;
		const int32_t los = state.revealed ? Doors::PUBLIC : Doors::ALLIED;   // R4
		Doors::TeamParam(teams[i], "mch_start_x", at.x, los);
		Doors::TeamParam(teams[i], "mch_start_z", at.z, los);
	}
	for (size_t j = 0; j < seats.size(); ++j) {
		const int32_t p = l.pointOf[teams.size() + j];
		if (p < 1 || static_cast<size_t>(p) > spec.points.size()) continue;
		const MS::Point& at = spec.points[p - 1];
		seated.push_back({seats[j].team, p, seats[j].side, {at.x, CGround::GetHeightReal(at.x, at.z), at.z}});
		LOG("[MCH] start layout (%s): a further player of army %d -> point %d", spec.mode.c_str(), seats[j].team, p);
	}
	return l;
}

int32_t MatchStart::Prebuilt(int32_t team, const std::vector<int32_t>& defs, const MS::Place* where) {
	const auto it = state.positions.find(team);
	if (where == nullptr && it == state.positions.end()) return 0;
	const MS::Place from = where != nullptr ? *where : it->second;
	int32_t made = 0;
	for (size_t k = 0; k < defs.size(); ++k) {
		const UnitDef* d = defs[k] >= 0 ? unitDefHandler->GetUnitDefByID(defs[k]) : nullptr;
		if (d == nullptr) continue;
		const float x = from.x + static_cast<float>(k) * PREBUILT_GAP, z = from.z + PREBUILT_Z;
		const float3 at = CGameHelper::Pos2BuildPos({d, float3(x, CGround::GetHeightReal(x, z), z), FACING_SOUTH}, true);
		if (Doors::Create(d, at.x, at.y, at.z, Core::Lifecycle::DEFAULT_SPAWN_FACING, team) != nullptr) made = made + 1;
	}
	return made;
}

bool MatchStart::Circle(int32_t team, Core::MatchStart::NoRush& out) const {
	const auto it = state.positions.find(team);
	if (it == state.positions.end()) return false;
	const auto point = state.pointOf.find(team);   // PARITY:15-060 the map's offset for the army's start point moves the centre
	out = Core::MatchStart::NoRushAt(noRushMap, it->second.x, it->second.z, point != state.pointOf.end() ? point->second : 0, state.protectRadius);
	return true;
}

bool MatchStart::Allow(int32_t team, int32_t cmd, const std::vector<float>& params) const {
	if (state.protectSteps <= 0 || static_cast<float>(gs->GetLuaSimFrame()) >= state.protectSteps) return true;
	// Check the destination for both direct and inserted orders. Untargeted
	// factory production, stops and state toggles remain available.
	size_t first = 0;
	if (cmd == CMD_INSERT) {
		if (params.size() < POINT) return false;
		cmd = static_cast<int>(params[1]);
		first = POINT;
		if (cmd == CMD_INSERT) return false;
	}
	Command order(cmd);
	const bool engines = order.IsMoveCommand() || cmd == CMD_LOAD_ONTO;
	const auto own = engines ? Core::MatchStart::OwnTarget::None : Core::MatchStart::TargetOfOwn(cmd, params.size() - first);
	if (!engines && own == Core::MatchStart::OwnTarget::None) return true;
	for (size_t i = first; i < params.size(); ++i) order.PushParam(params[i]);
	Core::MatchStart::NoRush circle;
	if (state.protectRadius <= 0 || !Circle(team, circle)) return true;
	const auto inside = [&](float x, float z) { return circle.Contains(x, z); };
	if (own == Core::MatchStart::OwnTarget::Point) {
		for (size_t i = 0; i < Core::TerrainTypes::ChosenPoints(cmd, params.size() - first); ++i)   // a ferry's two ends
			if (!inside(params[first + i * POINT], params[first + i * POINT + 2])) return false;
		return true;
	}
	if (own == Core::MatchStart::OwnTarget::Unit) {
		const auto* target = Doors::Unit(static_cast<int>(params[first]));
		return target == nullptr || inside(target->pos.x, target->pos.z);
	}
	int index = 0;
	// UNLOAD_UNIT has a passenger id in slot four, but its target is the ground.
	if (cmd != CMD_UNLOAD_UNIT && order.IsObjectCommand(index)) {
		const int id = static_cast<int>(params[first + index]);
		const int limit = static_cast<int>(unitHandler.MaxUnits());
		if (id >= limit && (cmd == CMD_RECLAIM || cmd == CMD_RESURRECT)) {
			const auto* f = featureHandler.GetFeature(id - limit);
			return f != nullptr && inside(f->pos.x, f->pos.z);
		}
		const auto* unit = Doors::Unit(id);
		return unit != nullptr && inside(unit->pos.x, unit->pos.z);
	}
	return params.size() - first < POINT || inside(params[first], params[first + 2]);
}

// ORDER: 4825, no phase: the gadgets call it
KT1_REGISTER_SYSTEM(MatchStart, 4825, MatchStart)

} // namespace KT1
