/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchStart (version 2; LUA-FREE S27). The start layout, the prebuilt start, the early-attack restriction, the armies' start units.
//
// Replaces:   LuaRules/Gadgets/mch_start.lua, game_spawn.lua and the layout of gamedata/mch_logic.lua (REQ MCH-005, CMD-001 R1, R2). Two H07
//             passes keep the gadgets' places (StartPasses.cpp).
// Switch:     mod option kt1_matchstart (default off)
// Config:     data table gamedata/match_times (start), the match options, data/map_list.json; the values are saved
// Timer:      KT1::MatchStart
// Lua:        Spring.KT1.MatchStart (MatchStartLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: a draw that rounds up past its range (float) is kept in it; the Lua then indexed past its list.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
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
}
bool MatchStart::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != MS::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

std::vector<int32_t> MatchStart::Teams() const {
	std::vector<int32_t> out;
	for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) if (t != teamHandler.GaiaTeamID()) out.push_back(t);
	return out;
}

MS::Layout MatchStart::MakeLayout(MS::Spec spec) {
	const std::vector<int32_t> teams = Teams();
	spec.points.clear();
	for (const int32_t t : teams) {
		const float3& p = teamHandler.Team(t)->GetStartPos();
		spec.points.push_back({p.x, p.z});
	}
	spec.armies.resize(teams.size());
	spec.centreX = static_cast<float>(mapDims.mapx * SQUARE_SIZE) / 2;   // DESIGN: the middle
	spec.centreZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE) / 2;   // DESIGN: the middle
	state.positions.clear();
	state.pointOf.clear();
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
	return l;
}

int32_t MatchStart::Prebuilt(int32_t team, const std::vector<int32_t>& defs) {
	const auto it = state.positions.find(team);
	if (it == state.positions.end()) return 0;
	int32_t made = 0;
	for (size_t k = 0; k < defs.size(); ++k) {
		const UnitDef* d = defs[k] >= 0 ? unitDefHandler->GetUnitDefByID(defs[k]) : nullptr;
		if (d == nullptr) continue;
		const float x = it->second.x + static_cast<float>(k) * PREBUILT_GAP, z = it->second.z + PREBUILT_Z;
		const float3 at = CGameHelper::Pos2BuildPos({d, float3(x, CGround::GetHeightReal(x, z), z), FACING_SOUTH}, true);
		if (Doors::Create(d, at.x, at.y, at.z, FACING_SOUTH, team) != nullptr) made = made + 1;
	}
	return made;
}

bool MatchStart::ProtectCentre(int32_t team, float& x, float& z) const {
	const auto it = state.positions.find(team);
	if (it == state.positions.end()) return false;
	const auto point = state.pointOf.find(team);   // PARITY:15-060 the map's offset for the army's start point moves the centre
	const size_t k = point != state.pointOf.end() && point->second > 0 ? static_cast<size_t>(point->second - 1) : protectOffsets.size();
	x = it->second.x + (k < protectOffsets.size() ? protectOffsets[k].x : 0);
	z = it->second.z + (k < protectOffsets.size() ? protectOffsets[k].z : 0);
	return true;
}

bool MatchStart::Allow(int32_t team, int32_t cmd, const std::vector<float>& params) const {
	if (state.protectSteps <= 0 || static_cast<float>(gs->GetLuaSimFrame()) >= state.protectSteps) return true;
	// orders that would take a unit out: moving, fighting, patrolling, attacking and building
	if (cmd >= 0 && cmd != CMD_MOVE && cmd != CMD_FIGHT && cmd != CMD_PATROL && cmd != CMD_ATTACK) return true;
	const CUnit* target = (cmd == CMD_ATTACK && params.size() == 1) ? Doors::Unit(static_cast<int32_t>(params[0])) : nullptr;
	if (target == nullptr && params.size() < POINT) return true;
	float cx = 0, cz = 0;
	if (!ProtectCentre(team, cx, cz)) return true;
	const float x = (target != nullptr) ? target->pos.x : params[0], z = (target != nullptr) ? target->pos.z : params[2];   // DESIGN: x, y, z
	const float dx = x - cx, dz = z - cz;
	return math::sqrt(dx * dx + dz * dz) <= state.protectRadius;
}

// ORDER: 4825, no phase: the gadgets call it
KT1_REGISTER_SYSTEM(MatchStart, 4825, MatchStart)

} // namespace KT1
