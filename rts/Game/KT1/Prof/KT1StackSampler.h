/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FrameBench: where every thread of the process stands, 50 times a second (setting KT1FrameBench, 16). Windows only.
#pragma once

namespace KT1::StackSampler {
	void Start();      // from the main thread
	void Stop();
}
