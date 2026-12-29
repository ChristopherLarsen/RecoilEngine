/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Capture: the one question the frame loop asks the native frame capture (LUA-FREE-WORKPACKAGES F07). The capture
// itself is a draw system (KT1Capture.cpp). Included by the stock files with a "// KT1 hook: Capture" line.

#ifndef KT1_CAPTURE_H
#define KT1_CAPTURE_H

#include <atomic>
#include <climits>
#include <cstdint>

namespace KT1::Capture {
	// QA-only surface_trial=2, first draw of the two retained middle frames.
	void SurfaceBegin();
	void SurfaceTap(const char* pass);

	// The last sim step the server may issue (INT_MAX: no limit; only a capture run, kt1_capture=1 on a solo host, sets
	// one). Header-only for the server: the dedicated server compiles GameServer.cpp but links no KT1 source.
	inline std::atomic<int> holdStep{INT_MAX};

	// True when no step after `step` (the last one issued) may be issued now. A hold only delays steps, as a pause does:
	// none is dropped or merged, and what each computes is unchanged. Callers depend on this function only.
	inline bool HoldAt(int step) { return step >= holdStep.load(std::memory_order_acquire); }

	// Set for the whole of a capture run, read by the frame loop (draw thread only): the engine draws no pointer, which
	// would stand wherever the machine's mouse is and differ between two pictures of the same frame.
	inline bool pointerHidden = false;
	inline bool PointerHidden() { return pointerHidden; }

	// D13 diagnostic only: the script picks the visible renderer while OrderLines remains active.
	inline bool ribbonScheduleReplay = false;
	inline bool RibbonScheduleReplay() { return ribbonScheduleReplay; }

	// The PreDraw phase arms exactly the draw that FrameEnd will read back. Zero means no capture is due.
	inline uint32_t dueDraw = 0;
	inline uint32_t DueDraw() { return dueDraw; }
}

#endif
