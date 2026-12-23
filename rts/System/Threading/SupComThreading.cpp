/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComThreading.h"
#include "System/SupComSimSwitch.h"

#include "System/Config/ConfigHandler.h"

CONFIG(bool, PathCacheMainThreadOnly).defaultValue(true).description("supcom: only the main thread outside parallel sections adds to the shared path cache, and parallel sections restore the thread's previous section flag (1, same results at any thread count); stock lets worker threads add to it concurrently (0).");

CONFIG(bool, PathRequestsSerial).defaultValue(true).description("supcom: the HAPFS path requests of a frame run serially on the main thread (1, the same result on any machine and load); stock runs them on worker threads (0).");

namespace SupComThreading {
	bool PathRequestsSerial()
	{
		static constinit const SupComSimSwitch::Switch on{"PathRequestsSerial", true};
		return on;
	}

	bool PathLanes()
	{
		if (configHandler == nullptr)
			return false;
		static constinit const SupComSimSwitch::Switch on{"PathLanes", true};
		return on;
	}

	bool PathCacheMainThreadOnly()
	{
		if (configHandler == nullptr)
			return true;
		static constinit const SupComSimSwitch::Switch on{"PathCacheMainThreadOnly", true};
		// every thread reads the same value, so the race on the first read in a match is benign
		const int now = on? 1: 0;
		if (pathCacheMainThreadOnly.load(std::memory_order_relaxed) != now)
			pathCacheMainThreadOnly.store(now, std::memory_order_relaxed);
		return (now != 0);
	}
}
