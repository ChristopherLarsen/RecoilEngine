/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#pragma once

// The calling thread's number and the most threads there can be, for headers that keep one slot per thread. ThreadPool.h
// brings in the pool itself (futures, timers, tracy) and is for the files that run tasks.

namespace ThreadPool {
#ifndef THREADPOOL
	static inline int GetThreadNum() { return 0; }

	static constexpr int MAX_THREADS = 1;
#else
	int GetThreadNum();

	static constexpr int MAX_THREADS = 32;
#endif
}
