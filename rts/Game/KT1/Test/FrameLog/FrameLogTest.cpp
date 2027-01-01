/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 frame rate log, engine-free. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only FRAMELOG-

#include "../KT1Test.h"

#include "Game/KT1/Core/FrameLog/SlowSpell.h"

#include <array>
#include <string>
#include <vector>

using namespace KT1::Core::FrameLog;

namespace {

constexpr int STEPS_A_SECOND = 30;
constexpr float GOOD = 16.7f, HALF = 33.3f;   // ms a picture: 60 and 30 a second

struct Run {
	SlowSpells spells;
	Place place;
	std::vector<std::string> lines;
	std::vector<Sums> told;
	int begun = 0;

	void Heed(SlowSpells::News news) {
		if (news == SlowSpells::News::Begun) ++begun;
		if (news != SlowSpells::News::Told) return;
		told.push_back(spells.Spell());
		lines.push_back(Line(spells, place, STEPS_A_SECOND, 8000));
	}
	// pictures of one length for so many seconds; the processor's 20 threads are 10 % busy elsewhere, 25 % here
	void Play(float seconds, float ms, const std::array<float, PARTS>& part, float card, float limit = LIMIT) {
		for (float t = 0.0f; t < seconds * 1000.0f; t += ms) {
			since += ms;
			if (!spells.Picture(ms, part, card)) continue;
			Heed(spells.Close(limit, 20.0f * since, 2.0f * since, 5.0f * since));
			since = 0.0f;
		}
	}
	float since = 0.0f;
};

//                                        steps update world interface rest wait
constexpr std::array<float, PARTS> EASY = {1.0f, 1.0f, 5.0f, 2.0f, 0.5f, 7.2f};
constexpr std::array<float, PARTS> DRAWN = {1.0f, 1.0f, 12.0f, 3.5f, 0.5f, 15.3f};

} // namespace

KT1_CASE("FRAMELOG-HALF", "twenty seconds at a flat 30 between good ones: one line, with the length, the rate, the longest part and the other load") {
	Run r;
	r.place.step = 41 * 60 * STEPS_A_SECOND;
	r.place.units = 220;
	r.place.zoom = 5;
	r.Play(10.0f, GOOD, EASY, 9.0f);
	r.Play(20.0f, HALF, DRAWN, 12.0f);
	r.Play(10.0f, GOOD, EASY, 9.0f);
	KT1_CHECK_EQ(r.lines.size(), size_t{1});
	KT1_CHECK_EQ(r.begun, 1);
	if (r.lines.empty()) return;
	KT1_CHECK(r.told[0].ms > 19500.0f && r.told[0].ms < 20600.0f);
	KT1_CHECK(r.told[0].Rate() > 29.0f && r.told[0].Rate() < 31.5f);
	const std::string& line = r.lines[0];
	for (const char* part: {"match 41:00", "longest part world", "220 units", "zoom 5", "other programs 10 %", "game 25 %", "8000 MB"})
		KT1_CHECK_MSG(line.find(part) != std::string::npos, part);
	KT1_CHECK(line.find("going on") == std::string::npos);
}

KT1_CASE("FRAMELOG-QUIET", "no line: a steady 60, a steady 52, a dip under a second, single long pictures") {
	Run r;
	r.Play(30.0f, GOOD, EASY, 9.0f);
	r.Play(10.0f, 19.2f, EASY, 9.0f);
	r.Play(0.6f, HALF, DRAWN, 12.0f);
	r.Play(5.0f, GOOD, EASY, 9.0f);
	for (int i = 0; i < 5; ++i) {
		r.Play(0.1f, 200.0f, DRAWN, 12.0f);
		r.Play(3.0f, GOOD, EASY, 9.0f);
	}
	r.Heed(r.spells.Stop());
	KT1_CHECK(r.lines.empty());
	KT1_CHECK_EQ(r.begun, 0);
}

KT1_CASE("FRAMELOG-HITCH", "one picture that takes longer than a second is told, with its length") {
	Run r;
	r.Play(3.0f, GOOD, EASY, 9.0f);
	r.Play(1.0f, 1400.0f, {1300.0f, 10.0f, 50.0f, 10.0f, 10.0f, 20.0f}, 12.0f);
	r.Play(3.0f, GOOD, EASY, 9.0f);
	KT1_CHECK_EQ(r.lines.size(), size_t{1});
	if (r.lines.empty()) return;
	KT1_CHECK(r.told[0].worst == 1400.0f);
	KT1_CHECK(r.lines[0].find("longest part steps") != std::string::npos);
}

KT1_CASE("FRAMELOG-LASTS", "a slow spell that lasts is told each half minute, its length counted from its start, and a game that ends in it tells the rest") {
	Run r;
	r.Play(70.0f, HALF, DRAWN, 12.0f);
	KT1_CHECK_EQ(r.lines.size(), size_t{2});
	r.Heed(r.spells.Stop());
	KT1_CHECK_EQ(r.lines.size(), size_t{3});
	if (r.lines.size() != 3) return;
	KT1_CHECK(r.lines[0].find("slow for 30.") == 0 && r.lines[0].find("going on") != std::string::npos);
	KT1_CHECK(r.lines[1].find("slow for 60.") == 0);
	KT1_CHECK(r.lines[2].find("slow for 70.") == 0 || r.lines[2].find("slow for 69.") == 0);
	KT1_CHECK(r.lines[2].find("going on") == std::string::npos);
	// the next one is counted afresh
	r.Play(5.0f, GOOD, EASY, 9.0f);
	r.Play(3.0f, HALF, DRAWN, 12.0f);
	r.Play(5.0f, GOOD, EASY, 9.0f);
	KT1_CHECK_EQ(r.lines.size(), size_t{4});
	KT1_CHECK(r.lines.back().find("slow for 3.") == 0 || r.lines.back().find("slow for 2.") == 0);
}

KT1_CASE("FRAMELOG-FLICKER", "good moments shorter than half a second do not cut a spell in two") {
	Run r;
	for (int i = 0; i < 6; ++i) {
		r.Play(1.0f, HALF, DRAWN, 12.0f);
		r.Play(0.25f, GOOD, EASY, 9.0f);
	}
	r.Play(3.0f, GOOD, EASY, 9.0f);
	KT1_CHECK_EQ(r.lines.size(), size_t{1});
}

KT1_CASE("FRAMELOG-LONGEST", "the longest part: the card when it works longer than the processor, waiting when neither was busy for half the picture") {
	Sums s;
	s.pictures = s.cardPictures = 1;
	s.ms = 33.3f;
	s.part = DRAWN;
	s.card = 12.0f;
	KT1_CHECK(Longest(s) == std::string("world"));
	s.card = 25.0f;
	KT1_CHECK(Longest(s) == std::string("card"));
	s.part = EASY;
	s.part[WAIT] = 23.8f;
	s.card = 8.0f;
	KT1_CHECK(Longest(s) == std::string("wait"));
	s.cardPictures = 0;   // a card that cannot be timed
	KT1_CHECK(Longest(s) == std::string("wait"));
	KT1_CHECK(s.Card() < 0.0f);
}

KT1_CASE("FRAMELOG-CAP", "a player's own cap of 30 is no slow spell: the limit follows the cap") {
	Run r;
	r.Play(20.0f, HALF, EASY, 9.0f, 24.0f);
	KT1_CHECK(r.lines.empty());
}
