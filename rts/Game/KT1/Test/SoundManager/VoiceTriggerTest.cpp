/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 computer voice triggers (row 23-023), engine-free: which HUD alert line maps to which voice kind, and how long
// each kind stays locked. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only VO-TRIGGER-

#include "../KT1Test.h"

#include "Game/KT1/Audio/Manager/VoicePolicy.h"
#include "Game/KT1/Audio/Sounds/Policy.h"

using namespace KT1::Audio::Rules;

KT1_CASE("SOUND-PAUSE-CLOCK", "23-010 pending speech and loop deadlines retain their remaining time over pauses") {
	KT1::Audio::PlaybackClock clock;
	KT1_CHECK(clock.SetPaused(true, 3.0f) && clock.Paused());
	KT1_CHECK(!clock.SetPaused(true, 5.0f) && clock.Read(75.0f) == 3.0f);
	KT1_CHECK(clock.SetPaused(false, 80.0f) && clock.Read(81.0f) == 4.0f);
	KT1_CHECK(!clock.SetPaused(false, 81.0f));
	KT1_CHECK(clock.SetPaused(true, 82.0f) && clock.SetPaused(false, 84.0f));
	KT1_CHECK(clock.Read(86.0f) == 7.0f);
	KT1_CHECK(!KT1::Audio::MutedWhenPaused("snd_volui"));
}

KT1_CASE("VO-TRIGGER-ECONOMY", "economy rows each reach their own voice kind") {
	KT1_CHECK(AlertOfText("Material low") == "mass_low" && AlertOfText("Material depleted") == "mass_critical");
	KT1_CHECK(AlertOfText("Power low") == "energy_low" && AlertOfText("Power depleted") == "energy_critical");
	KT1_CHECK(AlertOfText("Material storage full") == "storage_full");
}

KT1_CASE("VO-TRIGGER-ORDERS", "construction, upgrade, enhancement, transfer and match rows are voiced") {
	KT1_CHECK(AlertOfText("Construction complete: Tank") == "built");
	KT1_CHECK(AlertOfText("Upgrade complete: Mass extractor") == "upgraded");
	KT1_CHECK(AlertOfText("Enhancement complete: Shield") == "enhanced");
	KT1_CHECK(AlertOfText("Unit transferred: Tank") == "transferred");
	KT1_CHECK(AlertOfText("No-rush period over").empty());   // HudScore warns it directly; no second line
	KT1_CHECK(AlertOfText("Something else").empty());
}

KT1_CASE("VO-TRIGGER-COMBAT", "combat and commander rows reach the right kinds, most specific first") {
	KT1_CHECK(AlertOfText("Commander under attack") == "commander_attack" && AlertOfText("Commander destroyed") == "commander_lost");
	KT1_CHECK(AlertOfText("Commander health below 25%") == "commander_health");
	KT1_CHECK(AlertOfText("Base under attack") == "base_attack" && AlertOfText("Units under attack") == "attack");
	KT1_CHECK(AlertOfText("Unit lost") == "unit_lost" && AlertOfText("Unit cap reached") == "unit_cap");
}

KT1_CASE("VO-TRIGGER-GAPS", "per-kind lock gaps follow the original's voice timeouts") {
	using KT1::Audio::VoiceGap;
	KT1_CHECK(VoiceGap("commander_attack") >= 15.0f && VoiceGap("commander_attack") < 16.0f);   // PARITY 15 s
	KT1_CHECK(VoiceGap("unit_cap") >= 10.0f && VoiceGap("transfer_failed") == VoiceGap("unit_cap"));   // PARITY 10 s
	KT1_CHECK(VoiceGap("staging") >= 5.0f && VoiceGap("staging") < 6.0f);   // PARITY 5 s
	KT1_CHECK(VoiceGap("transport_full") >= 1.0f && VoiceGap("nuke") < 2.0f);   // PARITY 1 s
	KT1_CHECK(VoiceGap("mass_low") > 0.0f && VoiceGap("energy_critical") > 0.0f && VoiceGap("base_attack") > 0.0f);
	KT1_CHECK(VoiceGap("attack") == 0.0f && VoiceGap("built") == 0.0f && VoiceGap("unit_lost") == 0.0f);
}

KT1_CASE("VO-TRIGGER-LOCK", "an economy line repeats only after its gap, per army") {
	KT1::Audio::VoiceThrottle t(1.05f, 60.5f);
	KT1_CHECK(t.Lock(1, "mass_low", 0.0f) && !t.Lock(1, "mass_low", 5.0f) && t.Lock(2, "mass_low", 5.0f));
	KT1_CHECK(t.Lock(1, "mass_low", 11.0f));
	KT1_CHECK(t.Lock(1, "energy_low", 5.0f));   // another kind is unaffected
	KT1_CHECK(t.Lock(1, "built", 0.0f) && t.Lock(1, "built", 0.0f));
}
