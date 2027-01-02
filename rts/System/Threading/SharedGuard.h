/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SHARED_GUARD_H
#define SHARED_GUARD_H

// KT1: reports changes of shared match state made by a job of a threaded loop. There the order, or even the result, hangs on the threads,
// so two PCs can play different matches. Functions that change such state begin with KT1_SHARED("what"). Only in builds with the CMake
// option KT1_SHARED_GUARD; in every other build the macros are empty. Writes straight into another unit's fields are not seen.
// The report: a log line "[KT1SharedGuard] <what> in a threaded loop" with the call chain, once per kind and call chain.
// Places and explained cases: workspace QA/2027-01-02/code-review-2/b-raw/B5-thread-order.md.
#if defined(KT1_SHARED_GUARD) && defined(THREADPOOL)

#include <atomic>

namespace KT1::SharedGuard {
	// > 0: this thread runs its jobs one after another in a fixed order, although it is marked as inside a threaded section
	inline thread_local int inOrder = 0;
	inline std::atomic<unsigned> seen = {0};

	struct InOrder {
		InOrder() { ++inOrder; }
		~InOrder() { --inOrder; }
	};

	void Check(const char* what);   // ThreadPool.cpp
}

#define KT1_SHARED(what) ::KT1::SharedGuard::Check(what)
#define KT1_SHARED_IN_ORDER() const ::KT1::SharedGuard::InOrder kt1SharedInOrder

#else

#define KT1_SHARED(what) ((void) 0)
#define KT1_SHARED_IN_ORDER() ((void) 0)

#endif

#endif
