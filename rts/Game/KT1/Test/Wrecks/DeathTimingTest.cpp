/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// death-wreck-timing: when the wreck of a dying unit appears

#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Core/Wrecks/DeathVariants.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::Wrecks::Timing;

KT1_CASE("WRECK-TIME-ANIM", "on land the wreck waits for a death animation longer than the delay; 0 means none") {
	KT1_CHECK_EQ(LandSeconds(0.2f, 0.0f), 0.2f);
	KT1_CHECK_EQ(LandSeconds(0.2f, 3.5f), 3.5f);
	KT1_CHECK_EQ(LandSeconds(1.0f, 0.5f), 1.0f);
}

KT1_CASE("WRECK-TIME-BUILDING", "a building of size 1 or more stands 0.4 s past its death animation, for its blast; without an animation nothing changes") {
	KT1_CHECK(BlastsAfterAnim(true, 8.0f, 8.0f) && !BlastsAfterAnim(true, 4.0f, 4.0f) && !BlastsAfterAnim(false, 32.0f, 32.0f));
	KT1_CHECK(BlastsAfterAnim(true, 6.0f, 10.0f) && !BlastsAfterAnim(true, 6.0f, 9.0f));   // the mean of the two
	// a one-cell footprint (2 by 2 squares) is size 1 for sinking; the small building on it is not size 1
	KT1_CHECK_EQ(SinkScale(2, 2), 1.0f);
	KT1_CHECK(!BlastsAfterAnim(true, 6.4f, 6.4f));
	KT1_CHECK_EQ(BuildingSeconds(1.667f, BlastsAfterAnim(true, 6.4f, 6.4f)), 1.667f);
	KT1_CHECK_EQ(BuildingSeconds(5.0f, true), 5.4f);
	KT1_CHECK_EQ(BuildingSeconds(5.0f, false), 5.0f);
	KT1_CHECK_EQ(BuildingSeconds(0.0f, true), 0.0f);
}

KT1_CASE("WRECK-TIME-STEPS", "the hull's hold and the wreck's delay are the same whole number of steps, however long") {
	KT1_CHECK_EQ(Steps(0.2f, 30), 6);
	KT1_CHECK_EQ(Steps(5.0f, 30), 150);        // L21265: 33 ms to a step made it 151, and 262 for the next
	KT1_CHECK_EQ(Steps(8.667f, 30), 260);
	KT1_CHECK_EQ(Steps(78.6f, 30), 2358);
	KT1_CHECK_EQ(Steps(1.733f, 30), 52);
	KT1_CHECK_EQ(Steps(0.0f, 30), 1);
	KT1_CHECK_EQ(Steps(5.0f, 60), 300);
}

KT1_CASE("WRECK-TIME-SINK", "a sinking unit waits 4 ticks per unit of scale (2 to 7), then falls from rest to the sea floor") {
	// PARITY: Sinker_script.lua Start (WaitTicks) and StartSinking, Sinker_proj.bp SinkSpeed 0.05
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	KT1_CHECK_EQ(SinkScale(4, 4), 2.0f);        // an original 2x2 blueprint
	KT1_CHECK(near(SinkSeconds(SinkScale(2, 2), 0, 0, 0.5f), 0.8f));     // small: clamps up to 2; already on the floor
	KT1_CHECK(near(SinkSeconds(SinkScale(10, 6), 0, 0, 0.5f), 1.6f));    // scale 4
	KT1_CHECK(near(SinkSeconds(SinkScale(40, 20), 0, 0, 0.5f), 2.8f));   // large: clamps down to 7
	KT1_CHECK(near(SinkSeconds(4, 10, 0, 0.5f), 21.6f));    // 10 map units deep: 20 s of fall
	KT1_CHECK(near(SinkSeconds(4, 2.5f, 0, 0.5f), 11.6f));  // a quarter of the depth: half the fall
}

KT1_CASE("WRECK-TIME-SINK-RANDOM", "the two draws: up to 0.5 s before it starts, and the pull 0.03 to 0.07") {
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	KT1_CHECK(near(SinkSeconds(4, 0, 1, 0.5f), 2.1f));
	KT1_CHECK(near(SinkSeconds(4, 10, 0, 0), 1.6f + 25.8199f));   // the weakest pull
	KT1_CHECK(near(SinkSeconds(4, 10, 0, 1), 1.6f + 16.9031f));   // the strongest
}

KT1_CASE("WRECK-TIME-DEPTH", "the depth counts from the hull, at most from the surface") {
	KT1_CHECK_EQ(SinkDepth(0, -80), 10.0f);
	KT1_CHECK_EQ(SinkDepth(6, -80), 10.0f);     // a waterline above the surface adds nothing
	KT1_CHECK_EQ(SinkDepth(-16, -80), 8.0f);    // a dived submarine has less to go
	KT1_CHECK_EQ(SinkDepth(0, 5), 0.0f);
}

KT1_CASE("WRECK-TIME-NAVAL", "a naval unit is known by its code") {
	KT1_CHECK(Naval(Is("T2-NAV-DEST", Race::Arachnid)) && Naval(Is("T4-NAV-GIANT")));
	KT1_CHECK(!Naval(Is("T1-LAND-HOVER", Race::Grey)) && !Naval(Is("T1-LAND-TANK")) && !Naval({}));
	KT1_CHECK_EQ(LandAnimSeconds(21.7f, true), 0.0f);
	KT1_CHECK_EQ(LandAnimSeconds(3.5f, false), 3.5f);
	KT1_CHECK(!Naval(Is("T1-BLD-FAC-NAV", Race::Hadean)) && !Naval(Is("T3-BLD-ANNEX-NAV", Race::Hadean)));   // a shipyard is a structure
	KT1_CHECK_EQ(LandAnimSeconds(21.7f, true, 3.0f), 3.0f);          // a naval unit's own land clip
	KT1_CHECK_EQ(LandAnimSeconds(3.5f, false, 0.0f, true), 0.0f);    // killed in flight
}

KT1_CASE("WRECK-TIME-SEA", "a ship with a death animation leaves its wreck when it ends; others at the sea floor") {
	KT1_CHECK_EQ(SeaSeconds(16.0f, 0.0f, true), 16.0f);
	KT1_CHECK_EQ(SeaSeconds(16.0f, 9.0f, true), 9.0f);
	KT1_CHECK_EQ(SeaSeconds(16.0f, 9.0f, false), 16.0f);   // a non-naval unit over water sinks without its animation
}

KT1_CASE("WRECK-TIME-FLOOR", "a ship's death animation ends when its hull touches the sea floor; in deep water at its own end") {
	// PARITY: Unit.lua SeabedWatcher, with the path of UES0103 (T1-NAV-FRIG-A): touches at 11.9, 13.8 and 17 s, 23.333 s long
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.5f; };
	const FloorTouch frigate{9.8f, 0.75f};
	KT1_CHECK(near(ClipSeconds(23.333f, frigate, 2.5f), 11.9f));
	KT1_CHECK(near(ClipSeconds(23.333f, frigate, 5), 13.8f));
	KT1_CHECK(near(ClipSeconds(23.333f, frigate, 10), 17.0f));
	KT1_CHECK_EQ(ClipSeconds(23.333f, frigate, 40), 23.333f);         // the clip ends first
	KT1_CHECK_EQ(ClipSeconds(23.333f, FloorTouch{}, 2.5f), 23.333f);   // no path known
}

KT1_CASE("DEATH-MOTION-STRETCH", "a unit with no death clip plays its built-in fall or sink over the whole hold, never frozen") {
	KT1_CHECK_EQ(MotionSeconds(0.2f, LandSeconds(0.2f, 3.5f)), 3.5f);   // land: the 0.2 s fall stretches to death_anim_s
	KT1_CHECK_EQ(MotionSeconds(0.2f, LandSeconds(0.2f, 0.0f)), 0.2f);   // no death_anim_s: as before
	KT1_CHECK_EQ(MotionSeconds(16.0f, SeaSeconds(16.0f, 30.0f, true)), 30.0f);   // a ship sinks over its 30 s, no wait
	KT1_CHECK_EQ(MotionSeconds(2.0f, 1.0f), 2.0f);   // a hold shorter than the delay never shortens the motion
}

KT1_CASE("DEATH-MOTION-STRUCTURE", "a scriptless structure with a death animation length stays until its wreck") {
	KT1_CHECK(HoldsStructure(false, true, 3.0f));
	KT1_CHECK(!HoldsStructure(false, true, 0.0f));   // no length: removed at once, as before
	KT1_CHECK(!HoldsStructure(true, true, 3.0f));    // an animated script has its own death
	KT1_CHECK(!HoldsStructure(false, false, 3.0f));  // a mobile unit
	// its wreck is due when the motion ends: the book's land time and the motion agree
	KT1_CHECK_EQ(MotionSeconds(0.2f, 4.0f), LandSeconds(0.2f, 4.0f));
}

KT1_CASE("WRK-DEATH-LAYER", "a hull sinks from the water and sub layers alone and is held until its wreck is due; one ashore, in the shallows or on the sea floor is not") {
	for (const char* layer : {"water", "sub"}) KT1_CHECK(Sinks(layer));
	for (const char* layer : {"land", "seabed", "air", ""}) KT1_CHECK(!Sinks(layer));
	KT1_CHECK_EQ(HullSeconds(true, 8.0f, 21.0f, 0.0f), 21.0f);    // the hull is not removed before the wreck appears
	KT1_CHECK_EQ(HullSeconds(true, 28.0f, 21.0f, 0.0f), 28.0f);
	KT1_CHECK_EQ(HullSeconds(false, 0.3f, 21.0f, 0.0f), 0.3f);
	KT1_CHECK_EQ(HullSeconds(false, 0.3f, 21.0f, 4.0f), LandSeconds(0.3f, 4.0f));
}

KT1_CASE("WRK-HULL-TICK", "the engine takes the hull away one tick after its wreck comes, at 10 steps a second too; at 30 as it was") {
	constexpr int TAKEN = 2;   // steps the engine needs once it is told
	KT1_CHECK_EQ(HullLead(30), 0);
	KT1_CHECK_EQ(static_cast<float>(TAKEN - HullLead(10)) / 10.0f, 0.1f);
}

KT1_CASE("WRK-DEATH-FLOATS", "a hover and a floating-amphibious unit sink over water as a ship does; a walker, a tracked unit and an aircraft do not") {
	KT1_CHECK(Floats("hover") && Floats("floating amphibious"));
	for (const char* mode : {"land", "amphibious", "surface ship", "submarine", "aircraft", ""}) KT1_CHECK(!Floats(mode));
}

namespace {
namespace DV = KT1::Core::Wrecks::DeathVariants;
// how often each of `list` is taken when every whole number from 0 to the weights' sum comes up once
std::vector<int> Shares(const DV::List& list) {
	uint64_t total = 0;
	for (const DV::Variant& v : list) total += static_cast<uint64_t>(v.weight);
	std::vector<int> out(list.size(), 0);
	for (uint64_t num = 0; num <= total; ++num) out[DV::Choose(list, static_cast<uint32_t>((((2 * num + 1) << 32) / (2 * (total + 1)))))] += 1;
	return out;
}
} // namespace

KT1_CASE("DEATH-VARIANT-PARSE", "the unit data's list of death animations; a broken one is none") {
	// PARITY: UAL0106 (T1-LAND-BOT-B): the first block is the rare one, our Death2
	const DV::List list = DV::Parse("2:10:1.1:0.75:1.25 1:90:1.1:0.75:1.25");
	KT1_CHECK_EQ(static_cast<int>(list.size()), 2);
	KT1_CHECK(list[0].clip == 2 && list[0].weight == 10 && list[0].clipS == 1.1f && list[0].rateMin == 0.75f && list[0].rateMax == 1.25f);
	KT1_CHECK(list[1].clip == 1 && list[1].weight == 90);
	for (const char* broken : {"", " ", "6:1:1:1:1", "0:1:1:1:1", "1:0:1:1:1", "1:1:0:1:1", "1:1:1:0:1", "1:1:1:2:1", "1:1:1:1", "1:1:1:1:1:1", "1:1:1:1:1x", "1:1:1:1:1 2:a:1:1:1", "Death"})
		KT1_CHECK(DV::Parse(broken).empty());
}

KT1_CASE("DEATH-VARIANT-FIVE", "a unit with five death animations keeps its whole list, and each one is drawn") {
	const DV::List list = DV::Parse("1:1:1:1:1 2:1:2:1:1 3:1:3:1:1 4:1:4:1:1 5:1:5:1:1");
	KT1_CHECK_EQ(static_cast<int>(list.size()), 5);
	const std::vector<int> shares = Shares(list);
	for (int i = 0; i < 5; ++i) {
		KT1_CHECK(shares[i] == (i == 0 ? 2 : 1));                  // the first has one chance more
		DV::Draw d;
		d.choice = static_cast<uint32_t>(((2ull * (i + 1) + 1) << 32) / 12);   // the middle of value i + 1 of 0 to 5
		const DV::Played played = DV::Of(list, d, 1.0f);
		KT1_CHECK(played.clip == i + 1 && played.seconds == static_cast<float>(i + 1));
	}
}

KT1_CASE("DEATH-VARIANT-WEIGHTS", "the original's choice: each by its weight, the first with one chance more") {
	// PARITY: Unit.lua ChooseAnimBlock: Random(0, sum) has sum + 1 values, and the running sum starts at 1
	const std::vector<int> bot = Shares(DV::Parse("2:10:1.1:0.75:1.25 1:90:1.1:0.75:1.25"));
	KT1_CHECK(bot[0] == 11 && bot[1] == 90);
	const std::vector<int> even = Shares(DV::Parse("1:1:1:1:1 2:1:1:1:1 3:1:1:1:1"));   // PARITY: XRL0305, weights 1: a half and two quarters
	KT1_CHECK(even[0] == 2 && even[1] == 1 && even[2] == 1);
	const std::vector<int> ship = Shares(DV::Parse("1:100:1:1:1 2:100:1:1:1 3:100:1:1:1"));
	KT1_CHECK(ship[0] == 101 && ship[1] == 100 && ship[2] == 100);
	const DV::List list = DV::Parse("1:1:1:1:1 2:1:1:1:1");
	KT1_CHECK(DV::Choose(list, 0) == 0 && DV::Choose(list, 0xffffffffu) == 1);
}

KT1_CASE("DEATH-VARIANT-LENGTH", "the drawn animation at the drawn rate; a unit without a list keeps its one length") {
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	// PARITY: UES0302 (T3-NAV-BATT-A): 39.3, 16.667 and 39.3 s, each at 0.5 to 1.5
	const DV::List list = DV::Parse("1:100:39.3:0.5:1.5 2:100:16.667:0.5:1.5 3:100:39.3:0.5:1.5");
	const auto at = [&](uint32_t choice, float rate) { DV::Draw d; d.choice = choice; d.rate = rate; return DV::Of(list, d, 39.3f); };
	KT1_CHECK(at(0, 0.5f).clip == 1 && near(at(0, 0.5f).seconds, 39.3f) && near(at(0, 0.5f).slower, 1.0f));
	KT1_CHECK(at(0x80000000u, 0.5f).clip == 2 && near(at(0x80000000u, 0.5f).seconds, 16.667f));
	KT1_CHECK(at(0xffffffffu, 0.0f).clip == 3 && near(at(0xffffffffu, 0.0f).seconds, 78.6f) && near(at(0xffffffffu, 0.0f).slower, 2.0f));
	KT1_CHECK(near(at(0, 1.0f).seconds, 26.2f));
	const FloorTouch slow = DV::Touch({4.0f, 1.5f}, at(0, 0.0f));   // at half the rate each depth is reached in twice the time
	KT1_CHECK(near(slow.start, 8.0f) && near(slow.perMu, 3.0f));
	const DV::Played plain = DV::Of({}, {}, 4.0f), none = DV::Of(list, {}, 0.0f);
	KT1_CHECK(plain.clip == 1 && plain.seconds == 4.0f && plain.slower == 1.0f);
	KT1_CHECK(none.clip == 1 && none.seconds == 0.0f);              // no death animation in this data set
}

KT1_CASE("DEATH-VARIANT-DRAW", "the draw is the same for whoever asks, and spreads over units, steps and matches") {
	constexpr int DEATHS = 3000;
	const DV::List list = DV::Parse("1:100:1:1:1 2:100:1:1:1 3:100:1:1:1");
	for (int by = 0; by < 3; ++by) {
		std::vector<int> count(list.size(), 0);
		float sum = 0, low = 1, high = 0;
		for (int i = 0; i < DEATHS; ++i) {
			const auto draw = [&]() { return DV::DrawFor(by == 2 ? 18655u + static_cast<uint32_t>(i) : 18655u, by == 0 ? i : 7, by == 1 ? i : 900); };
			const DV::Draw d = draw(), again = draw();
			KT1_CHECK(d.choice == again.choice && d.rate == again.rate && d.rate >= 0.0f && d.rate < 1.0f);
			count[DV::Choose(list, d.choice)] += 1;
			sum += d.rate;
			low = std::min(low, d.rate);
			high = std::max(high, d.rate);
		}
		for (const int n : count) KT1_CHECK(n > 850 && n < 1150);   // a third is 1000; 150 is more than five standard deviations
		KT1_CHECK(std::abs(sum / DEATHS - 0.5f) < 0.03f && low < 0.01f && high > 0.99f);
	}
}
