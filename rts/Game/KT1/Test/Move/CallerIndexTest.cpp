/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/CallerIndex.h"

#include <algorithm>
#include <cstdint>
#include <vector>

// march-speed 2026-12-22 (mod option supcomcallerindex): the caller index answers like the registry scan it replaces.

namespace {

using KT1::Core::CallerIndex::Index;

struct Req { std::uint32_t id; const void* caller; bool alive; };

// the old scan: the first live request whose caller matches (newest first, as the registry's view walks)
bool Scan(const std::vector<Req>& reqs, const void* caller, std::uint32_t& out) {
	if (caller == nullptr) return false;
	for (auto it = reqs.rbegin(); it != reqs.rend(); ++it) {
		if (it->alive && it->caller == caller) { out = it->id; return true; }
	}
	return false;
}

struct Lcg {
	std::uint32_t s = 12345u;
	std::uint32_t Next() { s = s * 1664525u + 1013904223u; return s >> 8; }
};

} // namespace

KT1_CASE("PATH-CALLER-INDEX", "the caller index finds the same request as the registry scan through creates, replaces and destroys") {
	int callers[12];
	Lcg rng;
	std::vector<Req> reqs;
	Index<std::uint32_t> index;
	std::uint32_t nextId = 1;
	int mismatches = 0, lookups = 0;
	const auto alive = [&](std::uint32_t id) { return std::any_of(reqs.begin(), reqs.end(), [&](const Req& r) { return r.id == id && r.alive; }); };

	for (int step = 0; step < 4000; ++step) {
		const void* caller = (rng.Next() % 13 == 0) ? nullptr : static_cast<const void*>(&callers[rng.Next() % 12]);
		const std::uint32_t op = rng.Next() % 4;
		std::uint32_t scan = 0, got = 0;
		const bool had = Scan(reqs, caller, scan);
		if (op == 0) {   // request path: create, or replace in place (the entity stays) when the caller has one
			if (!had) {
				reqs.push_back({nextId, caller, true});
				index.Add(caller, nextId);
				++nextId;
			}
		} else if (op == 1) {   // the queue drains: destroy it
			if (caller != nullptr && had) {
				for (Req& r : reqs) if (r.id == scan) r.alive = false;
				index.Remove(caller, scan);
			}
		} else if (op == 2) {   // a request without a caller (never looked up)
			reqs.push_back({nextId, nullptr, true});
			index.Add(nullptr, nextId);
			++nextId;
		}
		const bool found = index.Find(caller, alive, got);
		++lookups;
		const bool has = Scan(reqs, caller, scan);   // again: this step may have made or destroyed the request
		if (found != has || (found && got != scan)) ++mismatches;
		const std::size_t live = static_cast<std::size_t>(std::count_if(reqs.begin(), reqs.end(), [](const Req& r) { return r.alive; }));
		if (!index.InSync(live)) ++mismatches;
	}
	KT1_CHECK_EQ(mismatches, 0);
	KT1_CHECK(lookups > 3000);
}

KT1_CASE("PATH-CALLER-INDEX-REBUILD", "a rebuilt index matches the scan, and an out-of-step count is detected") {
	int callers[4];
	std::vector<Req> reqs = {{1, &callers[0], true}, {2, &callers[1], true}, {3, nullptr, true}, {4, &callers[2], true}};
	Index<std::uint32_t> index;
	index.Add(&callers[0], 1);   // the index missed requests 2 to 4, as after a load
	KT1_CHECK(!index.InSync(reqs.size()));

	std::vector<std::uint32_t> ids;
	for (const Req& r : reqs) ids.push_back(r.id);
	index.Rebuild(ids, [&](std::uint32_t id) { return reqs[id - 1].caller; });
	KT1_CHECK(index.InSync(reqs.size()));
	const auto alive = [&](std::uint32_t id) { return reqs[id - 1].alive; };
	for (int i = 0; i < 4; ++i) {
		std::uint32_t scan = 0, got = 0;
		const void* c = static_cast<const void*>(&callers[i]);
		const bool had = Scan(reqs, c, scan);
		KT1_CHECK_EQ(index.Find(c, alive, got), had);
		if (had) KT1_CHECK_EQ(got, scan);
	}
	std::uint32_t none = 0;
	KT1_CHECK(!index.Find(nullptr, alive, none));
}

KT1_CASE("PATH-CALLER-INDEX-STALE", "a stale entry for a destroyed request is never returned and a reused id cannot be taken for the caller") {
	int a = 0, b = 0;
	std::vector<Req> reqs = {{7, &a, true}};
	Index<std::uint32_t> index;
	index.Add(&a, 7);
	reqs[0].alive = false;   // destroyed without telling the index
	const auto alive = [&](std::uint32_t id) { return std::any_of(reqs.begin(), reqs.end(), [&](const Req& r) { return r.id == id && r.alive; }); };
	std::uint32_t got = 0;
	KT1_CHECK(!index.Find(&a, alive, got));
	// Remove of another caller's id leaves the entry alone
	index.Remove(&b, 7);
	KT1_CHECK(index.Find(&a, [](std::uint32_t) { return true; }, got));
	KT1_CHECK_EQ(got, 7u);
}
