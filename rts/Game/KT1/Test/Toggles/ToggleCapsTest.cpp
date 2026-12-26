/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Toggles core cases (port leaf 11-021): the cap weights and indices, the runtime mask, and the script-bit polarity.

#include <string>

#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Toggles;

KT1_CASE("TOGGLES-ALTERNATE-MODE", "13-027: the secondary mode starts off independently of power and changes both ways") {
	for (bool alternate : {false, true}) {
		KT1_CHECK(SlotVisible(false, -1, alternate) && !SlotVisible(true, -1, alternate));
		KT1_CHECK(SlotVisible(false, 0, alternate) == !alternate);
		KT1_CHECK(SlotVisible(false, 1, alternate) == alternate);
		KT1_CHECK(!SlotVisible(true, 0, alternate) && !SlotVisible(true, 1, alternate));
	}
	const auto mask = MaskFromKinds("weapon mode");
	KT1_CHECK(mask == Value(Cap::Weapon));
	for (bool powered : {false, true}) {
		auto bits = InitialBits(mask, powered);
		KT1_CHECK(!Working(bits, Cap::Weapon));
		bits = Set(bits, Cap::Weapon, true);
		KT1_CHECK(Working(bits, Cap::Weapon));
		bits = Flip(bits, Cap::Weapon);
		KT1_CHECK(!Working(bits, Cap::Weapon));
	}
}

constexpr Cap ORDER[] = {Cap::Shield, Cap::Weapon, Cap::Jamming, Cap::Intel, Cap::Production, Cap::Stealth, Cap::Generic,
	Cap::Special, Cap::Cloak};
constexpr uint32_t WEIGHT[] = {1, 2, 4, 8, 16, 32, 64, 128, 256};
}

KT1_CASE("TOGGLES-SENSORS", "11-114: generated sensors publish the intel button and preserve activation in older saves") {
	const uint32_t mask = MaskFromKinds("sensors");
	KT1_CHECK(mask == Value(Cap::Intel));
	KT1_CHECK(NamesForMask(mask) == "intel");
	const auto kinds = KT1::Core::HudOrders::ToggleKinds("sensors, intel");
	KT1_CHECK(kinds.size() == 1 && kinds.front() == "intel");
	KT1_CHECK(Working(InitialBits(mask, true), Cap::Intel));
	KT1_CHECK(!Working(InitialBits(mask, false), Cap::Intel));
	const auto combined = MaskFromKinds("shield, sensors, production");
	for (bool active : {false, true}) {
		const auto bits = InitialBits(combined, active);
		KT1_CHECK(Working(bits, Cap::Shield) == active);
		KT1_CHECK(Working(bits, Cap::Intel) == active);
		KT1_CHECK(Working(bits, Cap::Production) == active);
	}
}

KT1_CASE("TOGGLES-WEIGHT", "the cap weights are exact and each names its bit 0 to 8; 0 and 257 are invalid") {
	for (size_t i = 0; i < 9; ++i) {
		KT1_CHECK_EQ(Value(ORDER[i]), WEIGHT[i]);
		KT1_CHECK_EQ(BitIndex(WEIGHT[i]), static_cast<int>(i));
	}
	KT1_CHECK_EQ(BitIndex(3), 1);        // the highest set bit
	KT1_CHECK_EQ(BitIndex(255), 7);
	KT1_CHECK_EQ(BitIndex(0), -1);
	KT1_CHECK_EQ(BitIndex(257), -1);
	KT1_CHECK_EQ(MaskFromKinds("shield, stealth"), 33u);
	KT1_CHECK_EQ(MaskFromKinds("RULEUTC_Cloak"), 256u);
	KT1_CHECK_EQ(MaskFromKinds("RULEUTC_CloakToggle"), 256u);
	KT1_CHECK_EQ(MaskFromKinds("RULEUTC_ShieldToggle, RULEUTC_IntelToggle"), 9u);
	KT1_CHECK_EQ(MaskFromKinds("RULEUTC_Shield RULEUTC_Intel"), 9u);
	KT1_CHECK_EQ(MaskFromKinds("nonsense shield"), 1u);
	KT1_CHECK(KindFrom("RULEUTC_ShieldToggle") == Cap::Shield);
	KT1_CHECK(KindFrom("RULEUTC_CloakToggle") == Cap::Cloak);
	KT1_CHECK(KindFrom("stealth") == Cap::Stealth);
	KT1_CHECK(KindFrom("shield, stealth") == Cap::None);
	KT1_CHECK(KindFrom("nonsense") == Cap::None);
}

KT1_CASE("TOGGLES-GRANTS", "granted switches appear in the HUD, keep their settings and disappear on removal") {
	const uint32_t managed = MaskFromKinds("shield, stealth, cloak");
	uint32_t runtime = 0, bits = 0;
	SyncUpgrades(0, managed, Value(Cap::Stealth), runtime, bits);
	KT1_CHECK(NamesForMask(runtime) == "stealth" && Working(bits, Cap::Stealth));
	bits = Flip(bits, Cap::Stealth);
	SyncUpgrades(0, managed, MaskFromKinds("stealth, cloak"), runtime, bits);
	KT1_CHECK(!Working(bits, Cap::Stealth) && Working(bits, Cap::Cloak));
	KT1_CHECK(KT1::Core::HudOrders::ToggleKinds(NamesForMask(runtime)).size() == 2);
	SyncUpgrades(0, managed, 0, runtime, bits);
	KT1_CHECK(NamesForMask(runtime).empty());
	SyncUpgrades(0, managed, Value(Cap::Shield), runtime, bits);
	KT1_CHECK(Working(bits, Cap::Shield));
	bits = Flip(bits, Cap::Shield);
	SyncUpgrades(0, managed, Value(Cap::Shield), runtime, bits);
	KT1_CHECK(!Working(bits, Cap::Shield));
	runtime |= Value(Cap::Jamming);
	SyncUpgrades(Value(Cap::Shield), managed, 0, runtime, bits);
	KT1_CHECK(runtime == MaskFromKinds("shield, jamming") && !Working(bits, Cap::Shield));
}

KT1_CASE("TOGGLES-TAKEN", "V19 URL0001_script.lua:234-236: with the cloak generator the stealth switch is gone, its setting stays") {
	const uint32_t both = MaskFromKinds("stealth, cloak");
	KT1_CHECK(NamesForMask(Offered(both, false, Value(Cap::Stealth))) == "cloak");
	KT1_CHECK(Offered(both, false, 0) == both);
	KT1_CHECK(Working(0, Cap::Stealth));                      // the runtime mask and the bit are untouched
}

KT1_CASE("TOGGLES-CAPS", "Add and Remove edit the runtime mask only; Restore copies the blueprint; a carrier may not flip") {
	const uint32_t blueprint = MaskFromKinds("shield, stealth");
	KT1_CHECK(Test(blueprint, Cap::Shield) && Test(blueprint, Cap::Stealth));
	KT1_CHECK(!Test(blueprint, Cap::Weapon) && !Test(blueprint, Cap::Cloak));

	uint32_t runtime = blueprint;
	KT1_CHECK(Allowed(runtime, Cap::Shield) && Allowed(runtime, Cap::Stealth));
	runtime = RemoveCap(runtime, Cap::Stealth);
	KT1_CHECK(!Allowed(runtime, Cap::Stealth));
	KT1_CHECK(Test(blueprint, Cap::Stealth));        // the blueprint is untouched
	runtime = AddCap(runtime, Cap::Jamming);
	KT1_CHECK(Allowed(runtime, Cap::Jamming));
	runtime = RestoreCaps(blueprint);
	KT1_CHECK_EQ(runtime, blueprint);

	KT1_CHECK(MayFlip(blueprint, Cap::Shield, false));
	KT1_CHECK(!MayFlip(blueprint, Cap::Shield, true));
	KT1_CHECK(!MayFlip(blueprint, Cap::Weapon, false));
}

KT1_CASE("TOGGLES-WORKING", "on, off and absent flips; shield set is on while generic set is paused; weapon is raw") {
	KT1_CHECK(Wanted(true, 1.0f, false));
	KT1_CHECK(!Wanted(true, 0.0f, true));
	KT1_CHECK(Wanted(false, 0.0f, false));
	KT1_CHECK(!Wanted(false, 0.0f, true));

	KT1_CHECK(Working(Set(0, Cap::Shield, true), Cap::Shield));
	KT1_CHECK(!Working(0, Cap::Shield));
	KT1_CHECK(Working(0, Cap::Generic));
	KT1_CHECK(!Working(Set(0, Cap::Generic, true), Cap::Generic));
	KT1_CHECK(Working(0, Cap::Jamming));
	KT1_CHECK(!Working(Set(0, Cap::Jamming, true), Cap::Jamming));
	KT1_CHECK(Working(0, Cap::Intel));
	KT1_CHECK(!Working(Set(0, Cap::Intel, true), Cap::Intel));
	KT1_CHECK(Working(0, Cap::Production));
	KT1_CHECK(!Working(Set(0, Cap::Production, true), Cap::Production));
	KT1_CHECK(Working(0, Cap::Stealth));
	KT1_CHECK(!Working(Set(0, Cap::Stealth, true), Cap::Stealth));
	KT1_CHECK(Working(0, Cap::Cloak));
	KT1_CHECK(!Working(Set(0, Cap::Cloak, true), Cap::Cloak));
	KT1_CHECK(Working(Set(0, Cap::Weapon, true), Cap::Weapon));
	KT1_CHECK(!Working(0, Cap::Weapon));
	KT1_CHECK(Working(Set(0, Cap::Special, true), Cap::Special));

	KT1_CHECK(!Inverted(Cap::Shield) && !Inverted(Cap::Weapon) && !Inverted(Cap::Special));
	KT1_CHECK(Inverted(Cap::Jamming) && Inverted(Cap::Intel) && Inverted(Cap::Production) && Inverted(Cap::Stealth));
	KT1_CHECK(Inverted(Cap::Generic) && Inverted(Cap::Cloak));
	KT1_CHECK_EQ(Flip(0, Cap::Shield), 1u);
	KT1_CHECK_EQ(Flip(1u, Cap::Shield), 0u);
	KT1_CHECK_EQ(Set(1u, Cap::Shield, false), 0u);
}

KT1_CASE("TOGGLES-PAUSED-LOOK", "DS-000068: a unit whose shield, radar or other switch is off counts as switched off") {
	const uint32_t shield = Value(Cap::Shield), intel = Value(Cap::Intel), weapon = Value(Cap::Weapon), special = Value(Cap::Special);
	KT1_CHECK(!PausedLook(shield, shield) && PausedLook(shield, 0));
	KT1_CHECK(!PausedLook(intel, 0) && PausedLook(intel, intel));
	KT1_CHECK(PausedLook(shield | intel, shield | intel) && !PausedLook(shield | intel, shield));
	KT1_CHECK(!PausedLook(weapon | special, 0) && !PausedLook(weapon | special, weapon | special));
	KT1_CHECK(!PausedLook(0, intel) && !PausedLook(0, 0));   // a switch the unit lacks says nothing
}

KT1_CASE("TOGGLES-ORDER", "the toggle command is 39412 and parses as toggle") {
	using KT1::Core::Orders::CommandKind;
	KT1_CHECK_EQ(KT1::Core::Orders::CUSTOM_TOGGLE, 39412);
	KT1_CHECK(KT1::Core::Orders::CustomKind(39412) == CommandKind::Toggle);
	KT1_CHECK_EQ(KT1::Core::Orders::CustomId(CommandKind::Toggle), 39412);
	KT1_CHECK(KT1::Core::Orders::ParseCommandKind("toggle") == CommandKind::Toggle);
	KT1_CHECK_EQ(std::string(KT1::Core::Orders::CommandKindName(CommandKind::Toggle)), std::string("toggle"));
}

KT1_CASE("TOGGLES-KINDS", "a kind's RULEUTC_*Toggle spelling and capitals normalise to the short tile name") {
	const auto kinds = KT1::Core::HudOrders::ToggleKinds("RULEUTC_ShieldToggle, RULEUTC_IntelToggle;STEALTH");
	KT1_CHECK_EQ(kinds.size(), 3u);
	KT1_CHECK_EQ(kinds[0], std::string("shield"));
	KT1_CHECK_EQ(kinds[1], std::string("intel"));
	KT1_CHECK_EQ(kinds[2], std::string("stealth"));
	KT1_CHECK(KT1::Core::HudOrders::ToggleKinds("nonsense").empty());
}

KT1_CASE("TOGGLES-MODE-WAS-SET", "N45: a changed weapon mode is remembered, also once it is back; no other switch and no unchanged one counts") {
	uint32_t bits = Value(Cap::Shield);
	const auto set = [&](Cap cap, bool on) { bits = NoteMode(bits, Set(bits, cap, on)); return (bits & MODE_WAS_SET) != 0; };
	KT1_CHECK(!set(Cap::Shield, false));
	KT1_CHECK(!set(Cap::Weapon, false));
	KT1_CHECK(set(Cap::Weapon, true) && Working(bits, Cap::Weapon));
	KT1_CHECK(set(Cap::Weapon, false) && !Working(bits, Cap::Weapon));
	KT1_CHECK(set(Cap::Shield, true));
}

KT1_CASE("TOGGLE-UPGRADE", "V19 T1-MEX: an upgrading structure offers no weapon, production, generic or special switch") {
	using namespace KT1::Core::Toggles;
	const uint32_t caps = MaskFromKinds("shield, weapon, jamming, intel, production, stealth, generic, special, cloak");
	KT1_CHECK(Unlocked(caps, false) == caps);
	KT1_CHECK(NamesForMask(Unlocked(caps, true)) == "shield,jamming,intel,stealth,cloak");
	KT1_CHECK(UpgradeLocked(Cap::Production, true) && !UpgradeLocked(Cap::Production, false));
	KT1_CHECK(!UpgradeLocked(Cap::Intel, true) && !UpgradeLocked(Cap::Shield, true));
	// the setting stays: an extractor switched on keeps working, and paying, through its upgrade
	KT1_CHECK(Working(0, Cap::Production) && Allowed(MaskFromKinds("production"), Cap::Production));
}
