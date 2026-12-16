/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// One producer and one consumer. Each owns a private slot. The third slot belongs
// to the atomic exchange. Either side can fall behind without stalling the other.
// A frame is replaceable state. Never use this for commands or one-shot events.
#ifndef KT1_DRAWHOST_LATESTFRAME_H
#define KT1_DRAWHOST_LATESTFRAME_H

#include <atomic>

namespace KT1 {

template<typename Frame>
class LatestFrame {
public:
	// Producer only. All writes must finish before Publish. References into the
	// old write slot are invalid once the frame has been published.
	Frame& Writing() { return frames[writing]; }

	void Publish() {
		writing = middle.exchange(writing | Ready, std::memory_order_acq_rel) & Index;
	}

	// Consumer only. The reference stays valid until the next Acquire. Between
	// load and exchange only the producer can change middle, always setting Ready.
	// Both exchanges release the outgoing slot and acquire the incoming slot.
	const Frame* Acquire() {
		if ((middle.load(std::memory_order_acquire) & Ready) != 0) {
			reading = middle.exchange(reading, std::memory_order_acq_rel) & Index;
			haveFrame = true;
		}
		return haveFrame ? &frames[reading] : nullptr;
	}

	// Setup and teardown only, after joining both sides.
	template<typename InitFn>
	void Reset(InitFn init) {
		for (auto& f: frames) init(f);
		writing = 0;
		reading = 1;
		middle.store(2, std::memory_order_relaxed);
		haveFrame = false;
	}

private:
	static constexpr unsigned Index = 3;
	static constexpr unsigned Ready = 4;
	Frame frames[3]{};
	unsigned writing = 0;
	unsigned reading = 1;
	bool haveFrame = false;
	std::atomic<unsigned> middle{2};
};

} // namespace KT1
#endif
