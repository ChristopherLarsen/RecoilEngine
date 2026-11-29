/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host (Core, no engine include): a per-frame result that is made only while someone reads it.
//
// NewFrame keeps what the result is made from as it stands then (for the units in view: the camera's planes), so a build
// at a later read never sees what a later pass has put in its place. While the result is read in every frame it is built
// at NewFrame, at the moment an unconditional build ran; a frame nobody read ends that, and the next first read builds
// it then, once, from the kept value.

#ifndef KT1_DRAWHOST_ONDEMAND_H
#define KT1_DRAWHOST_ONDEMAND_H

namespace KT1 {

template<class Pin> class OnDemand {
public:
	// a new frame's inputs. True: it was read since the last NewFrame, so the caller builds it now (Build)
	bool NewFrame(const Pin& now) {
		pin = now;
		ready = false;
		const bool eager = read;
		read = false;
		return eager;
	}

	// builds from the kept inputs, unless this frame's result is made; not a read
	template<class Fn> void Build(Fn&& build) {
		if (ready) return;
		build(pin);
		ready = true;
	}

	// a reader asks: the result is made now if it was not yet
	template<class Fn> void Read(Fn&& build) {
		read = true;
		Build(build);
	}

	bool Ready() const { return ready; }
	const Pin& Pinned() const { return pin; }
	void Reset() { pin = Pin{}; ready = false; read = false; }

private:
	Pin pin{};
	bool ready = false;
	bool read = false;
};

} // namespace KT1

#endif
