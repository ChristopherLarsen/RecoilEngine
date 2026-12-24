/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/FxEvents FxRuleAdapter: the engine-free parts of the synced effect system's engine adapter.

#include "../KT1Test.h"

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxRuleAdapter.h"
#include "FxTestWorld.h"

using namespace KT1::Test::Fx;

namespace {

struct Recorder {                      // a DeliverFx sink that writes what it is asked, in order
	std::string log;
	void Event(const KT1::Core::SimHost::DisplayEvent&) { log += "e "; }
	void Spawn(const EffectSpawn& s) { log += "s" + std::to_string(s.effect) + " "; }
	void Wreck(const WreckWrite& w) { log += "w" + std::to_string(w.feature) + " "; }
	void Release(int32_t f) { log += "r" + std::to_string(f) + " "; }
	void Draw(int32_t f, bool hidden) { log += (hidden ? "hide" : "show") + std::to_string(f) + " "; }
};

uint32_t Hash(FxState& s) {
	KT1::Core::SimHost::StateHash h;
	HashFxState(s, h);
	return h.Get();
}

} // namespace

KT1_CASE("FXRULE-RANDOM", "math.random(lo, hi) from one draw: both ends, clamped, an equal pair") {
	KT1_CHECK_EQ(RandomRange(2, 5, 0.0f), 2);
	KT1_CHECK_EQ(RandomRange(2, 5, 0.24f), 2);
	KT1_CHECK_EQ(RandomRange(2, 5, 0.25f), 3);
	KT1_CHECK_EQ(RandomRange(2, 5, 0.999f), 5);
	KT1_CHECK_EQ(RandomRange(2, 5, 1.0f), 5);
	KT1_CHECK_EQ(RandomRange(7, 7, 0.9f), 7);
}

KT1_CASE("FXRULE-UNITS", "the Lua's per frame values: unchanged at 30 steps a second, three times at 10") {
	KT1_CHECK_EQ(StepOfLuaFrame(2.5f, 30), 2.5f);
	KT1_CHECK_EQ(StepOfLuaFrame(1.0f, 10), 3.0f);
	KT1_CHECK_EQ(LuaFrameOfStep(3.0f, 30), 3.0f);
	KT1_CHECK_EQ(LuaFrameOfStep(StepOfLuaFrame(2.0f, 10), 10), 2.0f);
}

KT1_CASE("FXRULE-OPTIONS", "the mod options and what they turn off in the config") {
	std::map<std::string, std::string> given;
	const auto value = [&](const char* key) { return given.count(key) != 0 ? given[key] : std::string(); };
	FxRuleOptions o = ReadFxOptions(value);
	FxEventsConfig c;
	ApplyToConfig(o, c);
	KT1_CHECK(!o.frontend && !o.relaysOff && !o.hasScale);
	KT1_CHECK(c.build.enabled && c.death.enabled && c.core.criteria_owns_hits);
	given = {{"fxev_off", "1"}, {"fx_bld_sets", "0"}, {"fx_dth_sets", "0"}, {"fx_scale", " 0.5 "}};
	o = ReadFxOptions(value);
	ApplyToConfig(o, c);
	KT1_CHECK(o.relaysOff && !o.frontend && o.hasScale);
	KT1_CHECK_EQ(o.scale, 0.5f);
	KT1_CHECK(!c.build.enabled && !c.death.enabled && c.core.criteria_owns_hits);
	given = {{"frontend", "1"}, {"fx_scale", "2x"}};
	o = ReadFxOptions(value);
	FxEventsConfig d;
	ApplyToConfig(o, d);
	KT1_CHECK(o.frontend && o.relaysOff && !o.hasScale && !d.core.criteria_owns_hits);
	given = {{"crit_fx_off", "1"}};
	FxEventsConfig e;
	ApplyToConfig(ReadFxOptions(value), e);
	KT1_CHECK(!e.core.criteria_owns_hits);
}

KT1_CASE("FXRULE-WIRE", "the names of Spring.KT1.Fx and their numbers") {
	KT1_CHECK(ParsePriority("ambient") == Priority::Ambient);
	KT1_CHECK(ParsePriority("") == Priority::Hit);
	KT1_CHECK(ParseBlastClass("small_arms") == BlastClass::SmallArms);
	KT1_CHECK(ParseBlastClass("experimental_death") == BlastClass::ExperimentalDeath);
	KT1_CHECK(ParseBlastClass("none") == BlastClass::None);
	KT1_CHECK(ParseBlastFamily("flame") == BlastFamily::Flame);
	KT1_CHECK_EQ(std::string(ClassName(BlastClass::TankShell)), std::string("tank_shell"));
	KT1_CHECK(ClassName(BlastClass::None) == nullptr && FamilyName(BlastFamily::None) == nullptr);
	Faction f = Faction::Human;
	KT1_CHECK(ParseFaction(4, f) && f == Faction::Hadean);
	KT1_CHECK(!ParseFaction(0, f) && !ParseFaction(5, f));
	TeleportKind k = TeleportKind::Start;
	KT1_CHECK(ParseTeleportKind("cancel", k) && k == TeleportKind::Cancel);
	KT1_CHECK(!ParseTeleportKind("hop", k));
	MoveKind m = MoveKind::Dust;
	SizeBucket b = SizeBucket::S;
	KT1_CHECK(ParseMoveKind("downwash", m) && ParseSize("x", b));
	KT1_CHECK_EQ(MoveName(m, b), std::string("sp_mv_downwash_x"));
	KT1_CHECK(!ParseMoveKind("smoke", m) && !ParseSize("xl", b));
	KT1_CHECK(ParseScriptTree("nuk_dq") == ScriptTree::NukDq);
	KT1_CHECK(ParseScriptTree("stm_dh") == ScriptTree::StmDh);
	KT1_CHECK(ParseScriptTree("lch_dz") == ScriptTree::LchDz);
	KT1_CHECK(ParseScriptTree("x") == ScriptTree::None);
	BudgetStats stats;
	stats.requested = {5, 4, 3, 2, 1, 0};
	stats.spawned = {5, 3, 2, 1, 0, 0};
	KT1_CHECK_EQ(CountsText(stats), std::string("hit 5/5 death 3/4 shield 2/3 trail 1/2 state 0/1 ambient 0/0"));
}

KT1_CASE("FXRULE-DELIVER", "outputs: events, spawns, wreck writes, releases, hide, show; then empty") {
	FxOutput out;
	out.showFeatures.push_back(6);
	out.hideFeatures.push_back(5);
	out.releaseWrecks.push_back(4);
	out.wreckWrites.push_back({3, {}, {}, false});
	out.spawns.push_back({2, {}, {}, 0.0f, Priority::Hit});
	out.Raise(Scale{});
	out.Raise(Scale{});
	Recorder r;
	DeliverFx(out, r);
	KT1_CHECK_EQ(r.log, std::string("e e s2 w3 r4 hide5 show6 "));
	KT1_CHECK(out.events.empty() && out.spawns.empty() && out.wreckWrites.empty() && out.releaseWrecks.empty());
	KT1_CHECK(out.hideFeatures.empty() && out.showFeatures.empty());
}

KT1_CASE("FXRULE-HASH", "the sync hash moves with every part that decides a draw or a wreck") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	Rig r;
	r.Init();
	const uint32_t empty = Hash(r.state);
	r.state.building.Add(3);
	const uint32_t building = Hash(r.state);
	KT1_CHECK(building != empty);
	r.state.slot[r.state.building.SlotOf(3)] = 2;
	KT1_CHECK(Hash(r.state) != building);
	const uint32_t before = Hash(r.state);
	r.state.pending.push_back({10, 1, 4, 2, {}});
	KT1_CHECK(Hash(r.state) != before);
	const uint32_t queued = Hash(r.state);
	PushWreck(r.state.wrecks, r.config.wreck, 7, 1.0f, 0.0f, 0.0f, 0.0f);
	KT1_CHECK(Hash(r.state) != queued);
	const uint32_t pushed = Hash(r.state);
	KT1_CHECK_EQ(Hash(r.state), pushed);
	r.state.damaged.Add(9);
	KT1_CHECK(Hash(r.state) != pushed);
}
