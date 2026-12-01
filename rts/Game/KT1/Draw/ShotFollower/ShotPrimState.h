/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The caller state temporarily changed by a prim upload or draw.

#ifndef KT1_SHOT_PRIM_STATE_H
#define KT1_SHOT_PRIM_STATE_H

namespace KT1::ShotFollower {

struct PrimBindings {
	int program, vao, buffer;
	bool operator==(const PrimBindings&) const = default;
};

struct PrimRaster {
	bool depth, depthWrite, blend, cull;
	int depthFunc, srcRgb, dstRgb, srcAlpha, dstAlpha;
	bool operator==(const PrimRaster&) const = default;
};

template<class Device>
class PreservePrimState {
public:
	PreservePrimState(Device& device, bool draw)
		: device(device), bindings(device.ReadBindings()), draw(draw) {
		if (draw) raster = device.ReadRaster();
	}

	PreservePrimState(const PreservePrimState&) = delete;
	PreservePrimState& operator=(const PreservePrimState&) = delete;

	~PreservePrimState() {
		if (draw) device.WriteRaster(raster);
		device.WriteBindings(bindings);
	}

private:
	Device& device;
	PrimBindings bindings;
	bool draw;
	PrimRaster raster{};
};

} // namespace KT1::ShotFollower

#endif
