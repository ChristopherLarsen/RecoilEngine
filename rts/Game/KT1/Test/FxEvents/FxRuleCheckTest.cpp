/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/FxEvents FxRuleCheck: check mode's compare of the native events and wreck_impulse with what the Lua reports.

#include "../KT1Test.h"

#include <array>

#include "Game/KT1/Core/FxEvents/FxRuleCheck.h"
#include "FxTestWorld.h"

using namespace KT1::Test::Fx;

namespace {

template<size_t N> bool Say(FxRuleCheck& c, const char* message, const std::array<float, N>& args) {
	return c.Lua(message, args);
}

void Take(FxRuleCheck& c, Rig& r) {
	for (const auto& e: r.out.events) c.Native(e);
	r.out.Clear();
}

} // namespace

KT1_CASE("FXRULE-CHECK-EVENTS", "the Core's relay events against the same messages: no difference") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	Rig r;
	r.AllRows();
	r.Init();
	FxRuleCheck c;
	StartStep(r.Env(0));
	Teleport t;
	t.kind = TeleportKind::Jump;
	t.unit = 4;
	t.from = {1.0f, 0.0f, 2.0f};
	t.to = {3.0f, 0.0f, 4.0f};
	t.value = 5.0f;
	RelayTeleport(r.Env(0), t);
	RelayCrash(r.Env(0), 6);
	RelayRemnant(r.Env(0), 7, {8.0f, 9.0f, 10.0f});
	Sacrifice s;
	s.engineer = 11;
	s.site = 12;
	s.pos = {13.0f, 14.0f, 15.0f};
	s.before = 0.25f;
	s.after = 0.5f;
	RelaySacrifice(r.Env(0), s);
	Intercept(r.Env(0), {1.0f, 2.0f, 3.0f}, nullptr);
	const Vec3 from = {4.0f, 5.0f, 6.0f};
	Intercept(r.Env(0), {1.0f, 2.0f, 3.0f}, &from);
	Take(c, r);
	KT1_CHECK((Say<1>(c, "fx_scale", {1.0f})));
	KT1_CHECK((Say<7>(c, "fxev_tele", {2.0f, 4.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f})));
	KT1_CHECK((Say<1>(c, "fxev_crash", {6.0f})));
	KT1_CHECK((Say<4>(c, "fxev_rem", {7.0f, 8.0f, 9.0f, 10.0f})));
	KT1_CHECK((Say<7>(c, "fxev_sac", {11.0f, 12.0f, 13.0f, 14.0f, 15.0f, 0.25f, 0.5f})));
	KT1_CHECK((Say<6>(c, "fx_depth_intercept", {1.0f, 2.0f, 3.0f, -1e9f, 0.0f, 0.0f})));
	KT1_CHECK((Say<6>(c, "fx_depth_intercept", {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f})));
	const CheckResult res = c.Close(r.state.wrecks);
	KT1_CHECK_EQ(res.compared, 7);
	KT1_CHECK_EQ(res.differed, 0);
	KT1_CHECK(res.detail.empty());
}

KT1_CASE("FXRULE-CHECK-EXPLOSION", "an explosion's marks: parity scorch, depth hit, script tree; the rest is left out") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(2);
	SynWeapon& w = r.defs.weapons[1];
	w.decal = true;
	w.decalSize = 20.0f;
	w.decalLife = 30.0f;
	w.depthTier = 3;
	w.script = ScriptTree::ClsA;
	w.scorchWatched = true;
	w.blastClass = BlastClass::TankShell;
	w.blastFamily = BlastFamily::Cannon;
	r.Init();
	FxRuleCheck c;
	OnExplosion(r.Env(1), {1, -1, {100.0f, 50.0f, 200.0f}});
	Take(c, r);
	Say<5>(c, "fx_parity_scorch", {1.0f, 100.0f, 200.0f, 20.0f, 30.0f});
	Say<4>(c, "fx_depth_hit", {100.0f, 50.0f, 200.0f, 3.0f});
	Say<4>(c, "fx_script_blast", {static_cast<float>(ScriptTree::ClsA), 100.0f, 50.0f, 200.0f});
	const CheckResult res = c.Close(r.state.wrecks);
	KT1_CHECK_EQ(res.compared, 3);
	KT1_CHECK_EQ(res.differed, 0);
	KT1_CHECK(!c.Lua("scorch", {}));
	KT1_CHECK(!c.Lua("cfx_blast", {}));
}

KT1_CASE("FXRULE-CHECK-ORDER", "order, a field's last bit and a missing message are differences") {
	FxRuleCheck c;
	const WreckState none;
	KT1::Core::SimHost::DisplayEvent a, b;
	Crash one, two;
	one.unit = 1;
	two.unit = 2;
	a.SetPayload(one);
	b.SetPayload(two);
	c.Native(a);
	c.Native(b);
	Say<1>(c, "fxev_crash", {2.0f});
	Say<1>(c, "fxev_crash", {1.0f});
	CheckResult res = c.Close(none);
	KT1_CHECK_EQ(res.compared, 2);
	KT1_CHECK_EQ(res.differed, 2);
	KT1_CHECK(!res.detail.empty());
	c.Native(a);                            // no message for it
	KT1_CHECK_EQ(c.Close(none).differed, 1);
	Say<1>(c, "fxev_crash", {1.0f});        // a message with no native event
	KT1_CHECK_EQ(c.Close(none).differed, 1);
	Scale s;
	s.scale = 1.0f;
	a.SetPayload(s);
	c.Native(a);
	Say<1>(c, "fx_scale", {1.0000001f});
	KT1_CHECK_EQ(c.Close(none).differed, 1);
	KT1_CHECK_EQ(c.Close(none).compared, 0);
}

KT1_CASE("FXRULE-CHECK-COLUMN", "wreck_impulse: the native pushes of a step against the Lua's, per wreck") {
	FxRuleCheck c;
	WreckState w;
	WreckConfig config;
	InitWrecks(w, 64);
	c.StartStep();
	PushWreck(w, config, 5, 1.0f, 2.0f, 3.0f, 0.5f);
	PushWreck(w, config, 5, 0.5f, 0.25f, 0.0f, 0.0f);
	c.LuaImpulse(5, 1.0f, 3.0f, 2.0f);
	c.LuaImpulse(5, 0.5f, 0.0f, 0.25f);
	CheckResult res = c.Close(w);
	KT1_CHECK_EQ(res.compared, 1);
	KT1_CHECK_EQ(res.differed, 0);
	c.LuaImpulse(6, 1.0f, 0.0f, 0.0f);      // a push the native side never gave
	res = c.Close(w);
	KT1_CHECK_EQ(res.compared, 2);
	KT1_CHECK_EQ(res.differed, 1);
	c.LuaImpulseGone(6);
	KT1_CHECK_EQ(c.Close(w).differed, 0);
	c.LuaImpulseClear();                    // the Lua cleared its column, the native one still holds the push
	KT1_CHECK_EQ(c.Close(w).differed, 1);
	c.StartStep();
}
