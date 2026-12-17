/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Dev-only counts for the HAPFS request batch. A logical lane owns its slot
// for its entire ordered slice. Read totals only after the pool has joined.
#ifndef KT1_PROF_PATHWORK_H
#define KT1_PROF_PATHWORK_H

#include <array>
#include <chrono>
#include <cstdint>
#include "System/Threading/SupComPathRequests.h"

namespace KT1::PathWork {

using Clock = std::chrono::steady_clock;
using Duration = Clock::duration;

struct alignas(64) Lane {
	Duration busy{};
	Duration extensions{};
	Duration longest{};
	unsigned requests = 0, extended = 0;
	unsigned fine = 0, medium = 0, coarse = 0;
	uint64_t fineTests = 0, mediumTests = 0, coarseTests = 0;
	unsigned rawOk = 0, sharedHits = 0, batchHits = 0;
};

using Lanes = std::array<Lane, SupComThreading::PATH_LANES>;
bool Enabled();
void Report(int step, int pending, Duration wall, const Lanes& lanes);

struct Request {
	Lane& lane;
	bool extension = false;
};
inline thread_local Request* current = nullptr;

inline void Kind(bool extension) {
	if (current) current->extension = extension;
}

inline void CacheHit(bool batch) {
	if (current) ++(batch ? current->lane.batchHits : current->lane.sharedHits);
}

// testedBlocks counts neighbor tests, not unique or expanded nodes.
inline void Search(bool fine, bool medium, unsigned tested, bool rawOk) {
	if (!current) return;
	Lane& l = current->lane;
	if (fine) {
		++l.fine;
		l.fineTests += tested;
	} else if (medium) {
		++l.medium;
		l.mediumTests += tested;
	} else {
		++l.coarse;
		l.coarseTests += tested;
	}
	l.rawOk += rawOk;
}

template<typename F>
void Run(int step, int count, int pending, const F& fn) {
	if (count == 0 || !Enabled() || !SupComThreading::PathRequestsSerial()) {
		SupComThreading::ForPathRequests(count, fn);
		return;
	}
	Lanes lanes{};
	const auto started = Clock::now();
	SupComThreading::ForPathRequests(count, [&](int i) {
		// The single-lane path uses slot 0. Never use the physical worker id.
		const int k = SupComThreading::pathLane;
		if (k < 0 || k >= static_cast<int>(lanes.size())) {
			fn(i);
			return;
		}
		auto& lane = lanes[k];
		Request request{lane};
		Request* previous = current;
		current = &request;
		const auto begin = Clock::now();
		fn(i);
		const auto elapsed = Clock::now() - begin;
		current = previous;
		++lane.requests;
		lane.busy += elapsed;
		if (request.extension) {
			++lane.extended;
			lane.extensions += elapsed;
		}
		if (elapsed > lane.longest) lane.longest = elapsed;
	});
	const auto wall = Clock::now() - started;
	Report(step, pending, wall, lanes);
}

} // namespace KT1::PathWork
#endif
