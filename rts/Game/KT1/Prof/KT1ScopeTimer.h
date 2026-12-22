/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Prof: a named timer for the engine profiler that costs one flag read while the profiler is off (SupComProfiler=1 or
// "debug 1" turn it on). For places SCOPED_TIMER does not fit: names made at run time, and calls too frequent to look a name up
// each time. Main thread only. Never open the same name inside itself: the inner time would count twice.

#ifndef KT1_SCOPE_TIMER_H
#define KT1_SCOPE_TIMER_H

#include "System/StringHash.h"
#include "System/TimeProfiler.h"

#include <string>
#include <unordered_set>

namespace KT1::Prof {

inline bool Recording() { return CTimeProfiler::GetInstance().IsEnabled(); }

class ScopeTimer {
public:
	ScopeTimer() = default;
	explicit ScopeTimer(const char* name) { if (Recording()) Start(name); }
	~ScopeTimer() {
		if (hash == 0) return;
		CTimeProfiler::GetInstance().AddTime(hash, from, spring_gettime() - from, false, false, false);
	}
	ScopeTimer(const ScopeTimer&) = delete;
	ScopeTimer& operator=(const ScopeTimer&) = delete;

	void Start(const char* name) {              // only while Recording()
		static std::unordered_set<unsigned> known;
		hash = hashString(name);
		if (known.insert(hash).second) CTimeProfiler::RegisterTimer(name);
		from = spring_gettime();
	}

private:
	unsigned hash = 0;                          // 0: not running
	spring_time from;
};

} // namespace KT1::Prof

#endif
