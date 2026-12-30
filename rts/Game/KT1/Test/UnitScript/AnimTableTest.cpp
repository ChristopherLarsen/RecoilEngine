/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// kt1steplight 64: a clip's joints found by table and its keys by hint give what the plain searches give.

#include <algorithm>
#include <random>
#include <vector>

#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Core/UnitScript/AnimTable.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::UnitScript::AnimTable;

KT1_CASE("US-ANIM-TABLE", "the table finds each joint where a search of the script's list from the front does, as the list grows") {
	struct Anim { int kind, piece, axis; };
	std::mt19937 rng(41);
	const auto pick = [&](int n) { return int(rng() % unsigned(n)); };
	AnimTable table;   // one for all scripts, of any number of pieces
	int wrong = 0, found = 0;
	for (int round = 0; round < 3000; ++round) {
		const int pieces = 1 + pick(40);
		std::vector<Anim> list;
		for (int i = pick(60); i > 0; --i) {
			const int kind = pick(4);   // 3: a scale, which has no axis
			list.push_back({kind, pick(pieces), kind == 3 ? -1 : pick(3)});   // a joint may stand there twice: the first counts
		}
		table.Begin(size_t(pieces));
		for (size_t i = 0; i < list.size(); ++i) table.Put(list[i].kind, list[i].piece, list[i].axis, int(i));
		for (int i = 0; i < 50; ++i) {
			const Anim a{pick(3), pick(pieces), pick(3)};
			const auto at = std::find_if(list.begin(), list.end(), [&](const Anim& o) { return o.kind == a.kind && o.piece == a.piece && o.axis == a.axis; });
			const int plain = at == list.end() ? -1 : int(at - list.begin());
			wrong += table.Find(a.kind, a.piece, a.axis) != plain;
			found += plain >= 0;
			if (plain < 0) { table.Put(a.kind, a.piece, a.axis, int(list.size())); list.push_back(a); }
		}
	}
	KT1_CHECK(wrong == 0 && found > 1000);
}

KT1_CASE("US-CLIP-SAMPLE-NEAR", "a clip's key found from the last track's gives the plain search's value to the bit, whatever the hint") {
	namespace AC = KT1::Core::UnitAnim::AraCommander;
	std::mt19937 rng(43);
	const auto pick = [&](int n) { return int(rng() % unsigned(n)); };
	int wrong = 0;
	for (int round = 0; round < 4000; ++round) {
		std::vector<std::vector<AC::Key>> tracks(1 + pick(6));
		for (auto& keys : tracks) {
			float t = 0.0f;
			for (int i = 1 + pick(20); i > 0; --i) { keys.push_back({t, float(pick(2000)) * 0.1f - 100.0f}); t += float(pick(4)) * 0.05f; }   // two keys may share a time
		}
		size_t hint = size_t(pick(25));
		for (int i = 0; i < 6; ++i) {
			const float time = pick(4) == 0 ? tracks[0][pick(int(tracks[0].size()))].time : float(pick(3200)) * 0.001f - 0.05f;
			for (const auto& keys : tracks) wrong += AC::Sample(keys, time) != AC::SampleNear(keys, time, hint);
		}
	}
	KT1_CHECK(wrong == 0);
}
