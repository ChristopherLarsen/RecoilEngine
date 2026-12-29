/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: Spring.KT1.FxBuild, unsynced Lua only (LUA-FREE D15). Beside the calls FxBuildApi.h lists, what the
// forwarding halves of the gadgets need while their callers are still Lua:
//   Hit(x, y, z, weaponDefID | nil)      a weapon hit's flash (fx_blasts.lua through GG.CriteriaFx.Hit)
//   TakeMarks() -> { { x, z, size, life, alpha }, ... }    death marks while the engine's decal system is off
//   SetHosted(part, on)                  "puff" | "criteria" | "beams" | "stream": the gadget draws that part itself,
//   Draw(part) -> drawn                  by this call in its DrawWorld; the world phase then leaves the part out
// Stats() also answers the old gadget's names (zaps, reclaim, frames, ghosts, wire) for the dev scenes that read them.

#include "Game/KT1/Draw/FxBuild/FxBuildApi.h"

#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "System/TimeProfiler.h"

namespace KT1::FxBuild {
namespace {

float Number(lua_State* L, int i) { return static_cast<float>(luaL_checknumber(L, i)); }

Part PartOf(lua_State* L, int i) {
	static const char* const NAMES[] = {"puff", "criteria", "beams", "stream", nullptr};   // as enum Part
	return static_cast<Part>(luaL_checkoption(L, i, nullptr, NAMES));
}

int LSetHosted(lua_State* L) {
	const Part part = PartOf(L, 1);
	if (System* s = System::Installed()) s->SetHosted(part, lua_toboolean(L, 2));
	return 0;
}

int LDraw(lua_State* L) {
	const Part part = PartOf(L, 1);
	bool drawn = false;
	System* s = System::Running();
	if (s != nullptr && LuaOpenGL::IsDrawingEnabled(L)) {
		SCOPED_TIMER("KT1::FxBuild");
		drawn = s->DrawHosted(part);
	}
	lua_pushboolean(L, drawn);
	return 1;
}

struct Row { const char* name; float value; };

template<size_t N> int PushRows(lua_State* L, const Row (&rows)[N]) {
	lua_newtable(L);
	for (const Row& r : rows) LuaPushNamedNumber(L, r.name, r.value);
	return 1;
}

float F(uint32_t v) { return static_cast<float>(v); }

// QA only. Inspect one submitted Human feeder, never a predicted target or an attachment cache.
int LHumanTrial(lua_State* L) {
	const auto& opts = CGameSetup::GetModOptions();
	const auto film = opts.find("buildfilm"), trial = opts.find("p01_human");
	if (film == opts.end() || film->second != "1" || trial == opts.end() || trial->second != "1") return 0;
	const System* s = System::Running();
	const BeamsState* state = s ? s->TrialBeams() : nullptr;
	if (!state) return 0;
	const KT1::FxDraw::BeamInstance* first = nullptr;
	int count = 0;
	for (const auto& item : state->beams.items) {
		if (item.params[2] != BeamShape::FORM_TEX_BEAM || item.params[1] != static_cast<float>(Core::Fx::Faction::Human)) continue;
		if (++count == 1) first = &item;
	}
	lua_pushinteger(L, count);
	if (count != 1) return 1;
	for (int i = 0; i < 3; ++i) lua_pushnumber(L, first->startW[i]);
	for (float v : first->endPhase) lua_pushnumber(L, v);
	return 8;
}

int LStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const BuildStats& b = s->Beams();
	const Row rows[] = {{"beams", F(b.beams)}, {"bands", F(b.bands)}, {"welds", F(b.welds)}, {"sparks", F(b.sparks)},
		{"build_a", F(b.textured[0])}, {"build_x", F(b.textured[1])}, {"build_y", F(b.textured[2])}, {"build_z", F(b.textured[3])},
		{"shower_a", F(b.showers[0])}, {"shower_x", F(b.showers[1])}, {"shower_y", F(b.showers[2])}, {"shower_z", F(b.showers[3])},
		{"orbs", F(b.orbs)}, {"cost", b.costMs}, {"zaps", F(b.welds)}, {"reclaim", F(s->Reclaimers())}, {"frames", F(b.bands)},
		{"ghosts", F(s->Ghosts())}, {"wire", 0.0f}};
	return PushRows(L, rows);
}

int LState(lua_State* L) {
	const KT1::FxDraw::SwitchState st = KT1::FxDraw::View().State(KT1::FxDraw::Switch::BuildFx);
	lua_newtable(L);
	LuaPushNamedBool(L, "effects", st.effects);
	LuaPushNamedBool(L, "on", st.on);
	LuaPushNamedBool(L, "limiting", st.limiting);
	LuaPushNamedBool(L, "guard", st.guard);
	return 1;
}

int LCriteriaStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const CriteriaStats& c = s->Criteria();
	const Row rows[] = {{"hits", F(c.hits)}, {"deaths", F(c.deaths)}, {"chains", F(c.chains)}, {"debris", F(c.debris)},
		{"plumes", F(c.plumes)}, {"scorches", F(c.scorches)}, {"shakes", F(c.shakes)}, {"chain", F(c.chains)},
		{"calls", F(s->HitCalls())}, {"chunks", F(c.chunks)}};
	return PushRows(L, rows);
}

int LReclaimStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const ReclaimStats& r = s->Reclaim();
	const Row rows[] = {{"parts", F(r.parts)}, {"emitters", F(r.emitters)}, {"spawned", F(r.spawned)}};
	return PushRows(L, rows);
}

int LHit(lua_State* L) {
	const int32_t weapon = lua_isnumber(L, 4) ? static_cast<int32_t>(lua_tonumber(L, 4)) : -1;   // DESIGN: argument 4
	Hit(Number(L, 1), Number(L, 2), Number(L, 3), weapon);   // DESIGN: x, y, z
	return 0;
}

int LTakeMarks(lua_State* L) {
	lua_newtable(L);
	System* s = System::Running();
	if (s == nullptr) return 1;
	int n = 0;
	for (const DeathMarkAsk& m : s->TakeMarks()) {
		lua_newtable(L);
		LuaPushNamedNumber(L, "x", m.x);
		LuaPushNamedNumber(L, "z", m.z);
		LuaPushNamedNumber(L, "size", m.size);
		LuaPushNamedNumber(L, "life", m.life);
		LuaPushNamedNumber(L, "alpha", m.alpha);
		lua_rawseti(L, -2, ++n);   // DESIGN: the table under the new entry
	}
	return 1;
}

} // namespace

void PushFxBuildBridge(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
	LuaPushRawNamedCFunc(L, "Stats", LStats);
	LuaPushRawNamedCFunc(L, "HumanTrial", LHumanTrial);
	LuaPushRawNamedCFunc(L, "State", LState);
	LuaPushRawNamedCFunc(L, "CriteriaStats", LCriteriaStats);
	LuaPushRawNamedCFunc(L, "ReclaimStats", LReclaimStats);
	LuaPushRawNamedCFunc(L, "Hit", LHit);
	LuaPushRawNamedCFunc(L, "TakeMarks", LTakeMarks);
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "Draw", LDraw);
}

// Rule::PushLua of the system
void System::PushLua(lua_State* L) { PushFxBuildBridge(L); }

} // namespace KT1::FxBuild
