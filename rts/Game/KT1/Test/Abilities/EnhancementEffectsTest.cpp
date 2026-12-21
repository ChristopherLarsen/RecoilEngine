/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (10-040): the enhancement effects and their bones, by hand from the Lua and our near values.

#include <string>
#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

std::vector<BoneCall> Calls(const State& s, const Upgraded& u) {
	std::vector<BoneCall> out;
	BonesOf(s, u, out);
	return out;
}

bool Shown(const std::vector<BoneCall>& calls, const std::string& name) {
	for (const BoneCall& c : calls) if (c.name == name && c.show) return true;
	return false;
}

bool AnyShown(const std::vector<BoneCall>& calls) {
	for (const BoneCall& c : calls) if (c.show) return true;
	return false;
}

State Set() {
	State s;
	s.names = {"T2", "T3", "NANO", "GUN", "RAS", "POD"};
	s.sets.resize(1);
	Upgrade t2, t3, nano, gun, ras, pod;
	t2.name = 1; t2.slot = 0; t2.healthAdd = 2100; t2.regenAdd = 10.5f; t2.rate = 44.1f; t2.showBones = {"Left_Upgrade"};
	t3.name = 2; t3.slot = 0; t3.healthAdd = 3150; t3.regenAdd = 21; t3.rate = 105;
	t3.requires_ = 1; t3.removes = {1, 2}; t3.showBones = {"Left_Upgrade"};
	nano.name = 3; nano.slot = 0; nano.healthAdd = 1575; nano.regenAdd = 42; nano.showBones = {"Left_Upgrade"};
	gun.name = 4; gun.slot = 1; gun.damageAdd = 105; gun.rangeUp = 31.5f * 8.0f; gun.showBones = {"Right_Upgrade"};
	ras.name = 5; ras.slot = 1; ras.energyAdd = 2625; ras.massAdd = 14.7f; ras.showBones = {"Right_Upgrade"};
	pod.name = 6; pod.slot = 2; pod.hideBones = {"Left_Upgrade"}; pod.showBones = {"Back_Upgrade_B01"};
	s.sets[0] = {{1, t2}, {2, t3}, {3, nano}, {4, gun}, {5, ras}, {6, pod}};
	s.values.gunRange = 22.5f * 8.0f;
	s.values.shotRange = 22.5f * 8.0f;
	s.values.roles[ENG2] = 1;
	s.values.roles[ENG3] = 2;
	s.values.roles[REPAIR] = 3;
	s.values.roles[GUN] = 4;
	s.values.roles[RES] = 5;
	s.values.roles[DRONE1] = 6;
	return s;
}
}

KT1_CASE("ABILITIES-BONES-BASE", "no install hides every bone the set names; installing T2 shows Left_Upgrade, removing it hides it again (CMD-008 v5)") {
	const State s = Set();
	Upgraded u;
	const std::vector<BoneCall> base = Calls(s, u);
	KT1_CHECK(!base.empty() && !AnyShown(base));
	for (const BoneCall& c : base) KT1_CHECK(c.name == "Left_Upgrade" || c.name == "Right_Upgrade" || c.name == "Back_Upgrade_B01");
	s.Install(u, *s.Find(u, 1));
	const std::vector<BoneCall> t2 = Calls(s, u);
	KT1_CHECK_EQ(t2.size(), base.size() + 1);
	KT1_CHECK((t2.back() == BoneCall{"Left_Upgrade", true}));
	KT1_CHECK(Shown(t2, "Left_Upgrade"));
	s.Empty(u, *s.Find(u, 1));
	KT1_CHECK(Calls(s, u) == base);
	Upgraded bad;
	bad.set = 7;
	KT1_CHECK(Calls(s, bad).empty());
}

KT1_CASE("ABILITIES-BONES-PRESET", "a T2 preset gives the same calls as a hand install; a shared bone stays shown while either upgrade is in (CMD-007 v3, CMD-008 v5)") {
	const State s = Set();
	Def d;
	d.preset = {1};
	Upgraded preset;
	preset.baseRate = 10;
	KT1_CHECK(s.InstallPreset(preset, d) == 1);
	Upgraded hand;
	hand.baseRate = 10;
	s.Install(hand, *s.Find(hand, 1));
	KT1_CHECK(Calls(s, preset) == Calls(s, hand));
	KT1_CHECK(Shown(Calls(s, preset), "Left_Upgrade"));

	State shared;
	shared.names = {"POD", "SHIELD"};
	shared.sets.resize(1);
	Upgrade pod, shield;
	pod.name = 1; pod.slot = 0; pod.showBones = {"Back_Upgrade_B01"};
	shield.name = 2; shield.slot = 1; shield.showBones = {"Back_Upgrade_B01"};
	shared.sets[0] = {{1, pod}, {2, shield}};
	Upgraded both;
	shared.Install(both, *shared.Find(both, 1));
	shared.Install(both, *shared.Find(both, 2));
	KT1_CHECK(Shown(Calls(shared, both), "Back_Upgrade_B01"));
	shared.Empty(both, *shared.Find(both, 1));
	KT1_CHECK(Shown(Calls(shared, both), "Back_Upgrade_B01"));
	shared.Empty(both, *shared.Find(both, 2));
	KT1_CHECK(!AnyShown(Calls(shared, both)));
}

KT1_CASE("ABILITIES-EFFECT-VALUES", "the audited near values: health, regen, rate, gun, energy and mass (CMD-008 R1 to R4)") {
	const State s = Set();
	Upgraded u;
	u.baseRate = 10;
	s.Install(u, *s.Find(u, 1));
	KT1_CHECK_EQ(EffectsOf(s, u).healthAdd, 2100.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 10.5f);
	KT1_CHECK_EQ(EffectsOf(s, u).rate, 44.1f);
	s.Install(u, *s.Find(u, 2));
	KT1_CHECK_EQ(EffectsOf(s, u).healthAdd, 3150.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 21.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).rate, 105.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).gunRange, 180.0f);
	s.Empty(u, *s.Find(u, 2));
	s.Empty(u, *s.Find(u, 1));
	s.Install(u, *s.Find(u, 3));
	KT1_CHECK_EQ(EffectsOf(s, u).healthAdd, 1575.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 42.0f);
	s.Empty(u, *s.Find(u, 3));
	s.Install(u, *s.Find(u, 4));
	KT1_CHECK_EQ(EffectsOf(s, u).gunDamage, 105.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).gunRange, 252.0f);
	s.Empty(u, *s.Find(u, 4));
	s.Install(u, *s.Find(u, 5));
	KT1_CHECK_EQ(EffectsOf(s, u).energy, 2625.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).mass, 14.7f);
}

KT1_CASE("ABILITIES-EFFECT-CHAINS", "DS-000266: the later stage of a paid chain takes effect, health and regeneration add to the first stage, the rest replaces it; removal undoes both") {
	State s = Set();
	s.names = {"T2", "T3", "NANO", "GUN", "RAS", "POD", "NANO_ADV", "GUN_ADV", "RAS_ADV"};
	Upgrade nano, gun, ras;
	nano.name = 7; nano.slot = 0; nano.healthAdd = 20000; nano.regenAdd = 150; nano.requires_ = 3; nano.removes = {3, 7};
	gun.name = 8; gun.slot = 1; gun.rangeUp = 35.0f * 8.0f; gun.requires_ = 4; gun.removes = {4, 8};
	ras.name = 9; ras.slot = 1; ras.energyAdd = 4000; ras.massAdd = 32; ras.requires_ = 5; ras.removes = {5, 9};
	s.sets[0][7] = nano;
	s.sets[0][8] = gun;
	s.sets[0][9] = ras;
	Upgraded u;
	u.baseRate = 10;
	s.Install(u, *s.Find(u, 3));
	s.Install(u, nano);
	KT1_CHECK_EQ(EffectsOf(s, u).healthAdd, 21575.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 192.0f);
	s.Empty(u, nano);
	KT1_CHECK_EQ(EffectsOf(s, u).healthAdd, 0.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 0.0f);
	s.Install(u, *s.Find(u, 4));
	s.Install(u, gun);
	KT1_CHECK_EQ(EffectsOf(s, u).gunRange, 280.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).shotRange, 280.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).gunDamage, 105.0f);   // the first stage's damage stays
	s.sets[0][8].damageAdd = 15.0f;
	KT1_CHECK_EQ(EffectsOf(s, u).gunDamage, 120.0f);
	s.Empty(u, gun);
	KT1_CHECK_EQ(EffectsOf(s, u).gunRange, 180.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).gunDamage, 0.0f);
	s.Install(u, *s.Find(u, 5));
	s.Install(u, ras);
	KT1_CHECK_EQ(EffectsOf(s, u).energy, 4000.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).mass, 32.0f);
	s.Empty(u, ras);
	KT1_CHECK_EQ(EffectsOf(s, u).energy, 0.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).mass, 0.0f);
}

KT1_CASE("ABILITIES-EFFECT-DEPUTY", "DS-000266: an upgrade without a fixed role gives its build rate and regeneration, and removal restores the unit's own") {
	State s;
	s.names = {"FOCUS", "INTEGRITY"};
	s.sets.resize(1);
	Upgrade focus, integrity;
	focus.name = 1; focus.slot = 0; focus.rate = 98;
	integrity.name = 2; integrity.slot = 0; integrity.regenAdd = 283;
	s.sets[0] = {{1, focus}, {2, integrity}};
	Upgraded u;
	u.baseRate = 56;
	KT1_CHECK_EQ(EffectsOf(s, u).rate, 56.0f);
	s.Install(u, focus);
	KT1_CHECK_EQ(EffectsOf(s, u).rate, 98.0f);
	s.Empty(u, focus);
	KT1_CHECK_EQ(EffectsOf(s, u).rate, 56.0f);
	s.Install(u, integrity);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 283.0f);
	KT1_CHECK_EQ(EffectsOf(s, u).rate, 56.0f);
	s.Empty(u, integrity);
	KT1_CHECK_EQ(EffectsOf(s, u).regen, 0.0f);
}

KT1_CASE("ABILITIES-GATED-WEAPON", "a weapon gated by an upgrade is on only while that upgrade is installed; removal turns it off (port 06-075)") {
	State s = Set();
	Upgraded u;
	KT1_CHECK(GatedOn(s, u, ""));          // ungated: always on
	KT1_CHECK(!GatedOn(s, u, "GUN"));
	u.installed.insert(4);
	KT1_CHECK(GatedOn(s, u, "GUN"));
	KT1_CHECK(!GatedOn(s, u, "RAS"));
	u.installed.erase(4);                  // removal is symmetric
	KT1_CHECK(!GatedOn(s, u, "GUN"));
}

KT1_CASE("ABILITIES-UPKEEP-STEALTH-CLOAK", "installed upgrades sum their energy upkeep: stealth 50, cloak on top 2950 gives the original's 3000; removal takes it off") {
	State s;
	s.names = {"STEALTH", "CLOAK"};
	s.sets.resize(1);
	Upgrade stealth, cloak;
	stealth.name = 1; stealth.slot = 1; stealth.upkeep = 50;
	cloak.name = 2; cloak.slot = 1; cloak.upkeep = 2950; cloak.requires_ = 1; cloak.removes = {1, 2};
	s.sets[0] = {{1, stealth}, {2, cloak}};
	Upgraded u;
	KT1_CHECK(UpkeepOf(s, u) == 0.0f);
	u.installed = {1};
	KT1_CHECK(UpkeepOf(s, u) == 50.0f);
	u.installed = {1, 2};
	KT1_CHECK(UpkeepOf(s, u) == 3000.0f);
	u.installed.clear();
	KT1_CHECK(UpkeepOf(s, u) == 0.0f);
}

KT1_CASE("ABILITIES-EMP-CHARGE", "CMB-023 R6: the EMP charge switches the gun's stun on while installed; a set without one leaves the switch alone") {
	KT1_CHECK(!StunGate({}, {1, 2}).has_value());
	KT1_CHECK(StunGate({3}, {1, 2}) == std::optional<bool>(false));
	KT1_CHECK(StunGate({3}, {1, 3}) == std::optional<bool>(true));
	KT1_CHECK(StunGate({3}, {}) == std::optional<bool>(false));   // removed
}
