/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the parts of the engine adapter (Rules/FxEvents) that need no engine: the Lua's number draws and
// units, the mod options, the wire names of Spring.KT1.Fx, the sync hash of the state and the order the outputs are
// carried out in. The def tables and effect names are FxDefsPlan.h's. No engine include.

#ifndef KT1_FX_RULE_ADAPTER_H
#define KT1_FX_RULE_ADAPTER_H

#include <cstdint>
#include <string>
#include <string_view>

#include "Game/KT1/Core/FxEvents/FxState.h"
#include "Game/KT1/Core/SimHost/StateHash.h"

namespace KT1::Core::Fx {

// ---------------------------------------------------------------- the Lua's numbers

// synced math.random(lo, hi) of the engine from one draw r of math.random(), in float, both ends included
int32_t RandomRange(int32_t lo, int32_t hi, float r);

// a speed or rate the Lua callers of Spring.KT1.Fx give per frame of 30 a second, as a per step value, and back
float StepOfLuaFrame(float perLuaFrame, int32_t stepsPerSecond);
float LuaFrameOfStep(float perStep, int32_t stepsPerSecond);

// ---------------------------------------------------------------- mod options

struct FxRuleOptions {
	bool frontend = false;       // frontend "1": no blasts, no criteria effects, no ability relays
	bool relaysOff = false;      // frontend "1" or fxev_off "1"
	bool buildSetsOff = false;   // fx_bld_sets "0"
	bool deathSetsOff = false;   // fx_dth_sets "0"
	bool criteriaOff = false;    // crit_fx_off "1"
	bool hasScale = false;       // fx_scale is a number
	float scale = 0.0f;
};

// the Lua's tonumber of an option's text; false: not a number
bool OptionNumber(const std::string& text, float& out);

// value(key) -> the mod option's text, empty when it is not given
template<class F> FxRuleOptions ReadFxOptions(F&& value) {
	FxRuleOptions o;
	o.frontend = value("frontend") == "1";
	o.relaysOff = o.frontend || value("fxev_off") == "1";
	o.buildSetsOff = value("fx_bld_sets") == "0";
	o.deathSetsOff = value("fx_dth_sets") == "0";
	o.criteriaOff = value("crit_fx_off") == "1";
	o.hasScale = OptionNumber(value("fx_scale"), o.scale);
	return o;
}

// the switches the Core reads from its config; the options that change def tables are LoadFxDefs' own
void ApplyToConfig(const FxRuleOptions& o, FxEventsConfig& config);

// ---------------------------------------------------------------- wire names (Spring.KT1.Fx)

Priority ParsePriority(std::string_view name);           // unknown: Hit, as the Lua
BlastClass ParseBlastClass(std::string_view name);       // unknown: None
BlastFamily ParseBlastFamily(std::string_view name);     // unknown: None
const char* ClassName(BlastClass c);                    // nullptr: none
const char* FamilyName(BlastFamily f);                  // nullptr: none
bool ParseFaction(int32_t luaIndex, Faction& out);      // 1 .. 4 (gamedata/fx_factions.lua order)
bool ParseTeleportKind(std::string_view name, TeleportKind& out);
bool ParseTeleportPadKind(std::string_view name, TeleportPadKind& out);   // charge, fire, cancel
bool ParseMoveKind(std::string_view name, MoveKind& out);
const char* MoveKindName(MoveKind k);
bool ParseSize(std::string_view name, SizeBucket& out);
std::string MoveName(MoveKind k, SizeBucket size);      // sp_mv_<kind>_<size>
ScriptTree ParseScriptTree(std::string_view name);      // unknown: None
// "hit <spawned>/<requested> death ..." (GG.Fx.Counts)
std::string CountsText(const BudgetStats& stats);

// ---------------------------------------------------------------- sync state

// every part of the state that decides a later random draw or a wreck's place, in a fixed order
void HashFxState(FxState& state, SimHost::StateHash& h);

// ---------------------------------------------------------------- outputs

// Carries one call's outputs out and clears them: display events in order, effect spawns, then the writes: wreck places,
// releases, hide and show. Sink: Event, Spawn, Wreck, Release, Draw(feature, hidden).
template<class Sink> void DeliverFx(FxOutput& out, Sink&& sink) {
	for (const auto& e: out.events) sink.Event(e);
	for (const EffectSpawn& s: out.spawns) sink.Spawn(s);
	for (const WreckWrite& w: out.wreckWrites) sink.Wreck(w);
	for (const int32_t f: out.releaseWrecks) sink.Release(f);
	for (const int32_t f: out.hideFeatures) sink.Draw(f, true);
	for (const int32_t f: out.showFeatures) sink.Draw(f, false);
	out.Clear();
}

} // namespace KT1::Core::Fx

#endif
