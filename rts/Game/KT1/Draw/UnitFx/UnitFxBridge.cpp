/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: Spring.KT1.UnitFx, unsynced Lua only (LUA-FREE D03). Beside the calls UnitFxApi.h lists, what the
// forwarding half of gfx_unit_fx.lua hands over while its other senders are still Lua:
//   Foot(unit, x, y, z, "s" | "m" | "l" | "x", legs, step)      Blast(class, x, y, z, weaponDefID | nil, criteriaEffects)
//   Charge(unit, weapon, progress)    ChargeFired(unit, weapon)    DotTick(unit | -1, x, y, z, radius)

#include "Game/KT1/Draw/UnitFx/UnitFxApi.h"

#include <string_view>

#include "Game/KT1/Draw/UnitFx/UnitFxSystem.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "System/TimeProfiler.h"

namespace KT1::UnitFx {

AmbientLane* System::TraceAmbient(int32_t unit, bool reset) {
	auto& trace = counters.trace;
	if (unit == -1) {
		trace.lanes.clear();
		return nullptr;
	}
	trace.identity = [](int32_t id) -> const uint32_t* {
		const System* s = System::Running();
		if (s == nullptr || !s->prepared || s->view == nullptr || !HudMatch::Cheating() || HudMatch::Spectating()) return nullptr;
		UnitView u;
		if (!s->view->Unit(id, u) || u.hidden || !u.inLos || u.team != HudMatch::OwnTeam()) return nullptr;
		const auto* samples = s->view->Snapshots<Core::Fx::UnitFxSample>();
		return samples != nullptr ? samples->CurrentSerial(id) : nullptr;
	};
	return trace.Get(unit, reset);
}

namespace {

float Number(lua_State* L, int i) { return static_cast<float>(luaL_checknumber(L, i)); }
int32_t Whole(lua_State* L, int i) { return static_cast<int32_t>(luaL_checknumber(L, i)); }
Vec3 Point(lua_State* L, int first) { return {Number(L, first), Number(L, first + 1), Number(L, first + 2)}; }   // DESIGN: x, y, z

// PadSounds() -> { {x, y, z, level, pop, pad}, ... }: what each teleport pad end in sight sounds like in this frame: the level of
// a rising wind loop (0..1), and pop true in the one frame it fires
int LPadSounds(lua_State* L) {
	const System* s = System::Running();
	lua_newtable(L);
	if (s == nullptr) return 1;
	int i = 0;
	for (const PadSound& p : s->PadSounds()) {
		lua_newtable(L);
		LuaPushNamedNumber(L, "x", p.at.x);
		LuaPushNamedNumber(L, "y", p.at.y);
		LuaPushNamedNumber(L, "z", p.at.z);
		LuaPushNamedNumber(L, "level", p.level);
		LuaPushNamedBool(L, "pop", p.pop);
		LuaPushNamedNumber(L, "pad", p.end == 0 ? 1 : 0);      // 1: the pad, 0: the destination
		lua_rawseti(L, -2, ++i);                              // DESIGN: the list under the row
	}
	return 1;
}

int LStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const Counters& c = s->Stats();
	const auto skipped = [&c](Skip why) { return c.skipped[static_cast<size_t>(why)]; };
	lua_newtable(L);
	const struct { const char* name; uint32_t value; } rows[] = {
		{"units", c.units}, {"smoke", c.smoke}, {"fire", c.fire}, {"sparks", c.sparks}, {"glows", c.glows}, {"bursts", c.bursts},
		{"moveDust", c.moveDust}, {"moveSpray", c.moveSpray}, {"moveFoam", c.moveFoam}, {"moveBow", c.moveBow},
		{"moveRipple", c.moveRipple}, {"moveBubble", c.moveBubble}, {"moveCatchup", c.moveCatchup},
		{"wreck", c.wreck}, {"foot", c.foot}, {"footUnits", c.footUnits}, {"charges", c.charges}, {"chargeMotes", c.chargeMotes},
		{"departs", c.departs}, {"arrivals", c.arrivals}, {"lines", c.lines}, {"sacrifices", c.sacrifices},
		{"remnants", c.remnants}, {"ambUnits", c.ambUnits}, {"ambient", c.ambient}, {"craters", c.craters}, {"crashes", c.crashes},
		{"trail", c.trail}, {"unitWrecks", c.unitWrecks}, {"chargeGlows", c.chargeGlows}, {"chargeFires", c.chargeFires},
		{"dotTicks", c.dotTicks}, {"chargedHits", c.chargedHits}, {"xlBeamHits", c.xlBeamHits}, {"pieceTrail", c.pieceTrail},
		{"wreckTrail", c.wreckTrail}, {"contrail", c.contrail}, {"exhaust", c.exhaust}, {"treesLit", c.treesLit}, {"treeFire", c.treeFire},
		{"charred", c.charred}, {"spawned", s->Particles()}, {"requested", s->Particles() + skipped(Skip::Budget)}};
	for (const auto& row : rows) LuaPushNamedNumber(L, row.name, row.value);
	LuaPushNamedNumber(L, "padEnds", s->Pads().ends);
	LuaPushNamedNumber(L, "padPops", s->Pads().pops);
	LuaPushNamedNumber(L, "padCancels", s->Pads().cancels);
	LuaPushNamedNumber(L, "craterNoTex", 0);
	LuaPushNamedNumber(L, "wrecksDrawn", 0);     // the engine's own feature pass draws them
	const struct { const char* name; Skip why; } reasons[] = {{"guard", Skip::Guard}, {"switch", Skip::Switch},
		{"effects off", Skip::EffectsOff}, {"cap", Skip::Cap}, {"budget", Skip::Budget}, {"far", Skip::Far}, {"los", Skip::Los},
		{"cloak", Skip::Cloak}};
	lua_pushstring(L, "skipped");
	lua_newtable(L);
	for (const auto& r : reasons) LuaPushNamedNumber(L, r.name, skipped(r.why));
	lua_rawset(L, -3);   // DESIGN: the table under the key and value
	lua_pushstring(L, "craterNo");
	lua_newtable(L);
	LuaPushNamedNumber(L, "water", c.craterWater);
	LuaPushNamedNumber(L, "air", c.craterAir);
	lua_rawset(L, -3);   // DESIGN: the table under the key and value
	return 1;
}

// Unsynced dev scene: (id, true) starts a fresh window, (id) reads, (-1) clears all.
int LTraceAmbient(lua_State* L) {
	System* s = System::Running();
	const AmbientLane* lane = s != nullptr && HudMatch::Cheating() ? s->TraceAmbient(Whole(L, 1), lua_toboolean(L, 2)) : nullptr;
	if (lane == nullptr) {
		lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	LuaPushNamedNumber(L, "eligible", lane->eligible);
	LuaPushNamedNumber(L, "admitted", lane->admitted);
	LuaPushNamedNumber(L, "actual", lane->actual);
	LuaPushNamedNumber(L, "first", lane->first);
	LuaPushNamedNumber(L, "last", lane->last);
	if (const auto reach = KT1::Input::LiveRadii(Whole(L, 1))) {
		LuaPushNamedNumber(L, "radar", reach->radar);
		LuaPushNamedNumber(L, "omni", reach->omni);
		LuaPushNamedNumber(L, "jam", reach->jam);
		LuaPushNamedNumber(L, "stealthRadar", reach->stealthRadar);
		LuaPushNamedNumber(L, "stealthSonar", reach->stealthSonar);
	}
	return 1;
}

int LActive(lua_State* L) {
	const System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? s->HealthBandOfUnit(Whole(L, 1)) : 0);
	return 1;
}

int LState(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	lua_newtable(L);
	LuaPushNamedNumber(L, "damaged", s->Damaged());
	LuaPushNamedNumber(L, "walkers", s->Walking());
	return 1;
}

int LSetWreckPass(lua_State* L) {
	if (System* s = System::Running()) s->SetWreckPass(lua_toboolean(L, 1));
	return 0;
}

int LFoot(lua_State* L) {
	System* s = System::Running();
	if (s == nullptr) return 0;
	const std::string_view size = luaL_optstring(L, 5, "s");   // DESIGN: argument 5
	FootAsk m;
	m.unit = Whole(L, 1);
	m.at = Point(L, 2);   // DESIGN: arguments 2 to 4
	using Core::Fx::SizeBucket;
	m.size = size == "x" ? SizeBucket::X : size == "l" ? SizeBucket::L : size == "m" ? SizeBucket::M : SizeBucket::S;
	m.legs = Whole(L, 6);   // DESIGN: argument 6
	m.step = Whole(L, 7);   // DESIGN: argument 7
	s->Push(m);
	return 0;
}

int LBlast(lua_State* L) {
	System* s = System::Running();
	if (s == nullptr) return 0;
	BlastAsk m;
	m.cls = BlastClassOf(luaL_checkstring(L, 1));
	m.at = Point(L, 2);   // DESIGN: arguments 2 to 4
	m.weaponDef = lua_isnumber(L, 5) ? Whole(L, 5) : -1;   // DESIGN: argument 5
	m.criteria = lua_toboolean(L, 6);   // DESIGN: argument 6
	s->Push(m);
	return 0;
}

int LCharge(lua_State* L) {
	if (System* s = System::Running())
		s->Push(Core::TimedRules::ChargeProgress{Whole(L, 1), Whole(L, 2), Number(L, 3)});   // DESIGN: unit, weapon, progress
	return 0;
}

int LChargeFired(lua_State* L) {
	if (System* s = System::Running()) s->Push(Core::TimedRules::ChargeFired{Whole(L, 1), Whole(L, 2)});   // DESIGN: argument 2
	return 0;
}

int LDotTick(lua_State* L) {
	System* s = System::Running();
	if (s == nullptr) return 0;
	Core::Damage::DotTick m;
	m.unit = Whole(L, 1);
	const Vec3 at = Point(L, 2);   // DESIGN: arguments 2 to 4
	m.pos[0] = at.x;
	m.pos[1] = at.y;
	m.pos[2] = at.z;   // DESIGN: z
	m.radius = Number(L, 5);   // DESIGN: argument 5
	s->Push(m);
	return 0;
}

// the gadget draws the world pass itself, by Draw in its DrawWorld; the world phase then draws nothing
int LSetHosted(lua_State* L) {
	if (System* s = System::Installed()) s->SetHosted(lua_toboolean(L, 1));
	return 0;
}

int LDraw(lua_State* L) {
	bool drawn = false;
	System* s = System::Running();
	if (s != nullptr && LuaOpenGL::IsDrawingEnabled(L)) {
		SCOPED_TIMER("KT1::UnitFx");
		drawn = s->DrawHosted();
	}
	lua_pushboolean(L, drawn);
	return 1;
}

} // namespace

void PushUnitFxBridge(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "Draw", LDraw);
	LuaPushRawNamedCFunc(L, "Stats", LStats);
	LuaPushRawNamedCFunc(L, "PadSounds", LPadSounds);
	LuaPushRawNamedCFunc(L, "TraceAmbient", LTraceAmbient);
	LuaPushRawNamedCFunc(L, "Active", LActive);
	LuaPushRawNamedCFunc(L, "State", LState);
	LuaPushRawNamedCFunc(L, "SetWreckPass", LSetWreckPass);
	LuaPushRawNamedCFunc(L, "Foot", LFoot);
	LuaPushRawNamedCFunc(L, "Blast", LBlast);
	LuaPushRawNamedCFunc(L, "Charge", LCharge);
	LuaPushRawNamedCFunc(L, "ChargeFired", LChargeFired);
	LuaPushRawNamedCFunc(L, "DotTick", LDotTick);
}

// Rule::PushLua of the system
void System::PushLua(lua_State* L) { PushUnitFxBridge(L); }

} // namespace KT1::UnitFx
