/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/LatestFrame.h"
#include "Game/KT1/Core/DrawHost/StatusFrame.h"

#include <array>
#include <random>

using namespace KT1;

namespace {
struct Answer {
	int id = -1;
	int health = 0;
	int buildTarget = -1;
	bool operator==(const Answer&) const = default;
};

constexpr StatusKey key{11, 4, 2, 3, true, true, false, false};
}

KT1_CASE("DRAWHOST-STATUS-SCOPE", "a draw, step or viewer change rejects old answers without overwriting the caller") {
	StatusFrame<Answer> frame;
	frame.Init(8);
	frame.Begin(key);
	KT1_CHECK(frame.Add({7, 100, 6}));
	KT1_CHECK(!frame.Add({7, 15, 1}));
	KT1_CHECK(!frame.Add({-1, 0, 0}) && !frame.Add({8, 0, 0}));
	Answer out;
	KT1_CHECK(frame.Read(key, 7, out) && out.health == 100 && out.buildTarget == 6);
	std::array<StatusKey, 8> changes;
	changes.fill(key);
	++changes[0].draw;
	++changes[1].step;
	++changes[2].team;
	++changes[3].allyTeam;
	changes[4].spectator = false;
	changes[5].fullView = false;
	changes[6].fullSelect = true;
	changes[7].globalLos = true;
	for (const auto& other: changes) {
		out = {};
		KT1_CHECK(!frame.Read(other, 7, out) && out == Answer{});
	}
	frame.Begin(key);
	KT1_CHECK(frame.Add({2, 4, 5}));
	KT1_CHECK(!frame.Read(key, 7, out)); // same index, different id
	KT1_CHECK(frame.Add({7, 0, -1}));
	KT1_CHECK(frame.Read(key, 7, out) && out.health == 0 && out.buildTarget == -1);
	frame.Init(0);
	KT1_CHECK(!frame.Read(key, 7, out) && !frame.Add({0, 2, 1}));
}

KT1_CASE("DRAWHOST-STATUS-PUBLISH", "repeated ticks, changing fog, deaths, skipped publications and id reuse match a fresh map") {
	constexpr int capacity = 257;
	LatestFrame<StatusFrame<Answer>> exchange;
	exchange.Reset([](auto& f) { f.Init(capacity); });
	std::mt19937 rng(39823);
	const auto allocations = Test::AllocationCount();
	bool correct = true;
	for (uint32_t draw = 0; draw < 2048; ++draw) {
		std::array<Answer, capacity> expected{};
		auto k = key;
		k.draw = draw;
		k.step = int(draw / 3);
		k.fullView = draw % 5 == 0;
		auto& f = exchange.Writing();
		f.Begin(k);
		for (int id = 0; id < capacity; ++id) {
			if (rng() % 4 == 0 || (!k.fullView && rng() % 2 == 0)) continue;
			expected[id] = {id, int(rng() % 1000), int(rng() % capacity)};
			correct &= f.Add(expected[id]);
		}
		exchange.Publish();
		if (draw % 7 == 0) continue;
		const auto* published = exchange.Acquire();
		for (int id = 0; id < capacity; ++id) {
			Answer out;
			const bool found = published && published->Read(k, id, out);
			correct &= found == (expected[id].id != -1) && out == expected[id];
		}
	}
	KT1_CHECK(correct);
	KT1_CHECK(Test::AllocationCount() == allocations);
}
