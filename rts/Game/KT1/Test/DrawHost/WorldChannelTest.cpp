/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/WorldChannel.h"

#include <atomic>
#include <thread>

using namespace KT1;

namespace {
struct Facts { int step, health; };
using Channel = WorldChannel<Facts>;
constexpr WorldViewer player{1, 2, 3, false, false, false, false};
constexpr WorldUnit original{1, 4, 1};
constexpr Channel::Sphere left{-10, 0, 0, 1};
constexpr Channel::Sphere right{10, 0, 0, 1};
}

KT1_CASE("DRAWHOST-WORLD-LIFETIME", "filtered camera sets, stale selection, epochs and malformed frames fail closed") {
	Channel channel;
	channel.Init(8);
	KT1_CHECK(!channel.Acquire(player));
	const auto before = Test::AllocationCount();
	bool ok = channel.Publish(player, 20, [](auto add) {
		add(4, 1, {20, 50}, left);
		add(3, 1, {20, 0}, std::nullopt);
		add(7, 1, {20, 70}, right);
	});
	const auto* f = channel.Acquire(player);
	Facts result{};
	int hits = 0;
	ok &= f && f->Read(player, {1, 3, 1}, result) && result.step == 20;
	for (const int side: {-1, 1}) {
		ok &= f && f->Cull(player, [side](const auto& s) { return s.x * side > s.radius; }, [&](WorldUnit u) {
			++hits;
			ok &= u.id == (side < 0 ? 4 : 7) && f->Read(player, u, result) && result.health == (side < 0 ? 50 : 70);
		});
	}
	ok &= hits == 2;
	auto changed = player;
	changed.fullView = true;
	result = {99, 99};
	ok &= f && !f->Read(changed, original, result) && result.step == 99;
	ok &= f && !f->Cull(changed, [](auto) { return true; }, [&](auto) { ++hits; }) && hits == 2;
	ok &= channel.Acquire(changed) == nullptr;
	ok &= channel.Publish(player, 21, [](auto add) { add(4, 2, {21, 99}, right); });
	f = channel.Acquire(player);
	ok &= f && !f->Read(player, original, result) && f->Read(player, {1, 4, 2}, result) && result.step == 21;
	changed = player;
	++changed.epoch;
	ok &= !channel.Acquire(changed);
	ok &= channel.Publish(changed, 20, [](auto add) { add(4, 1, {20, 5}, left); });
	f = channel.Acquire(changed);
	ok &= f && !f->Read(changed, original, result) && f->Read(changed, {2, 4, 1}, result) && result.health == 5;
	ok &= !channel.Publish(changed, 21, [](auto add) {
		add(4, 1, {21, 5}, left);
		add(4, 2, {21, 8}, right);
	});
	ok &= !channel.Acquire(changed);
	ok &= !channel.Publish(changed, 22, [](auto add) { add(8, 1, {22, 1}, left); });
	ok &= !channel.Acquire(changed);
	ok &= !channel.Publish(changed, 23, [](auto add) { add(4, 0, {23, 1}, left); });
	ok &= !channel.Acquire(changed);
	const bool stable = Test::AllocationCount() == before;
	KT1_CHECK(ok && stable);
}

KT1_CASE("DRAWHOST-WORLD-OVERLAP", "two cameras and UI keep a complete 4000-unit world during publication and slot reuse") {
	Channel channel;
	constexpr int count = 4000, last = 512;
	channel.Init(count);
	std::atomic<bool> partial{false}, scanned{false}, done{false};
	auto produce = [&](int tick) {
		return channel.Publish(player, tick, [&](auto add) {
			for (int id = 0; id < count; ++id) {
				if (tick == 2 && id == count / 2) {
					partial.store(true);
					while (!scanned.load()) std::this_thread::yield();
				}
				const auto x = float(id + tick);
				add(id, uint64_t(tick), {tick, id + tick}, Channel::Sphere{x, 0, 0, 1});
			}
		});
	};
	bool valid = produce(1), written = true;
	std::thread writer([&] {
		for (int t = 2; t <= last; ++t) written &= produce(t);
		done.store(true);
	});
	while (!partial.load()) std::this_thread::yield();
	auto verify = [&](const Channel::Frame* f, int tick) {
		if (!f || f->Step() != tick) return false;
		int seen = 0;
		bool ok = true;
		for (const int side: {0, 1}) {
			auto camera = [=](auto s) { return (s.x >= float(tick + count / 2)) == bool(side); };
			ok &= f->Cull(player, camera, [&](WorldUnit unit) {
				Facts out{};
				ok &= unit.id == seen && unit.incarnation == uint64_t(tick) && f->Read(player, unit, out)
					&& out.step == tick && out.health == seen + tick;
				++seen;
			});
			ok &= seen == (side + 1) * count / 2;
		}
		return ok;
	};
	const auto* first = channel.Acquire(player);
	valid &= verify(first, 1);
	scanned.store(true);
	do { valid &= verify(first, 1); } while (!done.load());
	// The consumer can keep its first frame even after the writer wraps many times.
	writer.join();
	valid &= written && verify(first, 1);
	const auto* final = channel.Acquire(player);
	valid &= verify(final, last);
	Facts out{};
	valid &= final && !final->Read(player, original, out);
	KT1_CHECK(valid);
}
