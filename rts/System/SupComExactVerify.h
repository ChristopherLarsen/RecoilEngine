/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
/* SupCom: the debug check of exact reuse. Exact reuse is a result kept because every input it was computed from is unchanged, so
 * it returns what the full computation would give; it is not deferral, and the owner's one-tick cap (2026-12-06) does not apply
 * to it (coordinator ruling 2026-12-07). This switch checks that claim in a real game: with mod option supcomexactverify = 1
 * every reuse site still computes in full where it would have reused, and Check() compares the full result with the reused one.
 * A mismatch logs "[EXACTVERIFY] MISMATCH" (the first MAX_LOG per kind); every REPORT_FRAMES a summary line per kind gives the
 * checks and mismatches so far. A verified reuse does not refresh its record, so the verify run reuses (and checks) exactly where
 * a normal run would. Off by default; a mod option, so every client has the same setting. */
#ifndef SUPCOM_EXACT_VERIFY_H
#define SUPCOM_EXACT_VERIFY_H

#include <atomic>

#include "Sim/Misc/GlobalSynced.h"
#include "System/Log/ILog.h"
#include "System/SupComSimSwitch.h"

namespace SupComExactVerify {
	enum Kind { INTEL_DETECT = 0, WATERLINE = 1, PIECES = 2, IDLE_HEADING = 3, IDLE_PRE = 4, STANCE = 5, KINDS = 6 };
	constexpr int MAX_LOG = 20;           // DESIGN: mismatch lines logged per kind
	constexpr int REPORT_FRAMES = 900;    // DESIGN: summary line period (30 s at 30 Hz)

	inline const char* Name(int k) {
		static const char* const names[KINDS] = {"intel_detect", "waterline", "pieces", "idle_heading", "idle_pre", "stance"};
		return (k >= 0 && k < KINDS) ? names[k] : "?";
	}

	inline bool On() { static const SupComSimSwitch::Switch on{"SupComExactVerify", false}; return on; }

	struct Counts { std::atomic<unsigned long long> checked{0}, bad{0}; std::atomic<int> logged{0}; };
	inline Counts counts[KINDS];
	inline std::atomic<int> lastReport{-1};

	/// a reuse site computed in full where it would have reused: same is true when the full result equals the reused one
	inline void Check(Kind k, bool same, int unitId, int extra = -1) {
		Counts& c = counts[k];
		c.checked.fetch_add(1, std::memory_order_relaxed);
		if (!same) {
			c.bad.fetch_add(1, std::memory_order_relaxed);
			if (c.logged.fetch_add(1, std::memory_order_relaxed) < MAX_LOG)
				LOG_L(L_ERROR, "[EXACTVERIFY] MISMATCH f=%d %s unit %d (%d)", gs->frameNum, Name(k), unitId, extra);
		}
		const int f = gs->frameNum;
		if (f % REPORT_FRAMES != 0)
			return;
		int prev = lastReport.load(std::memory_order_relaxed);
		if (prev == f || !lastReport.compare_exchange_strong(prev, f))
			return;
		for (int i = 0; i < KINDS; ++i)
			LOG("[EXACTVERIFY] f=%d %s checked %llu mismatched %llu", f, Name(i), counts[i].checked.load(), counts[i].bad.load());
	}
}

#endif
