/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 computer voice triggers (row 23-023), engine-free: which HUD alert line maps to which voice kind, and how long
// each kind stays locked. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only VO-TRIGGER-

#include "../KT1Test.h"

#include "Game/KT1/Audio/Manager/AlertQueue.h"
#include "Game/KT1/Audio/Manager/VoicePolicy.h"
#include "Game/KT1/Audio/Sounds/Policy.h"
#include "Game/KT1/Core/HudAlerts/Alerts.h"
#include "Game/KT1/Core/HudKit/Format.h"

#include <vector>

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
	KT1_CHECK(AlertOfText("Unit lost") == "unit_lost" && AlertOfText("Unit cap reached").empty());
}

KT1_CASE("VO-ORIGINAL-ONLY", "ui-scan UI25: without the extravoices option only the original's voices play (lua/aibrain.lua:249-256 VOSounds, no-rush end, overcharge, match result)") {
	for (const char* k: {"nuclear_launch", "strategic_launch", "transport_full", "transfer_failed", "staging_none", "staging_busy",
		"commander_attack", "commander_health", "norush_end", "shot_ready", "victory", "defeat"}) KT1_CHECK(OriginalVoice(k));
	for (const char* k: {"mass_low", "mass_critical", "energy_low", "energy_critical", "storage_full", "resource", "base_attack", "attack",
		"built", "upgraded", "enhanced", "transferred", "unit_lost", "commander_lost", "experimental", "nuclear_intercept"}) KT1_CHECK(!OriginalVoice(k));
}

KT1_CASE("VO-TRIGGER-GAPS", "per-kind lock gaps follow the original's voice timeouts") {
	using KT1::Audio::VoiceGap;
	KT1_CHECK(VoiceGap("transfer_failed") == 0.0f && KT1::Core::HudAlerts::Throttle("transfer_failed") == 10.0f);   // PARITY lua/aibrain.lua:252, held by its row
	KT1_CHECK(VoiceGap("transport_full") >= 1.0f && VoiceGap("nuke") < 2.0f);   // PARITY 1 s
	KT1_CHECK(VoiceGap("mass_low") > 0.0f && VoiceGap("energy_critical") > 0.0f && VoiceGap("base_attack") > 0.0f);
	KT1_CHECK(VoiceGap("attack") == 0.0f && VoiceGap("built") == 0.0f && VoiceGap("unit_lost") == 0.0f);
}

namespace {
// a row of the HUD through its throttle, the sound manager's mapping and the alert queue, as KT1HudAlerts and
// KT1SoundManager::HudAlert join them; speed: sim seconds a wall second. Returns the sim times at which the line plays.
std::vector<int> Played(const char* kind, const char* text, const std::vector<int>& at, float speed) {
	namespace A = KT1::Core::HudAlerts;
	using namespace KT1::Audio;
	double wall = 0.0;
	std::vector<int> played;
	int now = 0;
	AlertQueue queue({6.0, 30.0, 10.0, 0.15, {"low", "high", "critical"}, {{"commander_attack", {"c", "high"}}, {"staging_none", {"n", "low"}}, {"staging_busy", {"b", "low"}}, {"transfer_failed", {"t", "low"}}}},
		{[&] { return wall; }, [&](const AlertEntry&) { played.push_back(now); return std::optional(1.0); }, {}, {}});
	A::Alerts rows;
	for (const int t: at) {
		now = t;
		wall = t / speed;
		if (rows.Raise(kind, text, "caution", A::Pos{1, 0, 1}, static_cast<float>(wall), static_cast<float>(t))) {
			const auto voice = Rules::AlertOfText(text);
			queue.Request({voice, {}, AlertPosition{1, 1}, A::SimPaced(voice)});
		}
		queue.Step();
	}
	return played;
}
std::vector<int> Every(int step, int last) {
	std::vector<int> out;
	for (int t = 0; t <= last; t += step) out.push_back(t);
	return out;
}
} // namespace

KT1_CASE("VO-TRIGGER-COMMANDER", "SF1: under steady fire the commander's line plays at 0, 15 and 30 s, at any game speed") {
	for (const float speed: {0.5f, 1.0f, 4.0f})
		KT1_CHECK((Played("commander_attack", "Commander under attack", Every(1, 40), speed) == std::vector<int>{0, 15, 30}));
}

KT1_CASE("VO-TRIGGER-PADS", "SF1, UI9: the two air pad lines play at most every 5 s, also inside the queue's merge window") {
	for (const float speed: {1.0f, 4.0f}) {
		KT1_CHECK((Played("staging_none", "No air pad", {0, 3, 6, 9, 12}, speed) == std::vector<int>{0, 6, 12}));
		KT1_CHECK((Played("staging_busy", "Air pads busy", {0, 5, 10, 15}, speed) == std::vector<int>{0, 5, 10, 15}));
	}
}

KT1_CASE("VO-TRIGGER-TRANSFER", "UI9: transfers refused at the cap are voiced at most every 10 s of the game (lua/aibrain.lua:188-191, 252)") {
	for (const float speed: {1.0f, 4.0f})
		KT1_CHECK((Played("transfer_failed", "Transfer refused: unit cap", {0, 1, 5, 10, 12, 21}, speed) == std::vector<int>{0, 10, 21}));
}

KT1_CASE("VO-TRIGGER-LOCK", "an economy line repeats only after its gap, per army") {
	KT1::Audio::VoiceThrottle t(1.05f, 60.5f);
	KT1_CHECK(t.Lock(1, "mass_low", 0.0f) && !t.Lock(1, "mass_low", 5.0f) && t.Lock(2, "mass_low", 5.0f));
	KT1_CHECK(t.Lock(1, "mass_low", 11.0f));
	KT1_CHECK(t.Lock(1, "energy_low", 5.0f));   // another kind is unaffected
	KT1_CHECK(t.Lock(1, "built", 0.0f) && t.Lock(1, "built", 0.0f));
}
