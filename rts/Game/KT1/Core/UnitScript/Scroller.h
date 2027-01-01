/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: the texture scrollers (ANM-001 v4; the original's CTextureScroller, one per entity, ticked once
// per sim tick before motion). The UV offset is two lanes, start (beat start) and end (beat end); the draw shader mixes
// them by the draw frame's offset into the beat (20-015, TreadScroll.h). No engine
// include; the caller gives the position and heading (radians, engine convention) and dtTicks, the elapsed sim frames
// times SCROLL_RATE over the game speed, as the original stepped once a tick.

#ifndef KT1_CORE_UNITSCRIPT_SCROLLER_H
#define KT1_CORE_UNITSCRIPT_SCROLLER_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/SyncMath.h"

namespace KT1::Core::UnitScript {

constexpr float SCROLL_RATE = 10.5f;   // DESIGN: near the original's 10 ticks a second (ANM-001 v4)

enum class ScrollMode : uint8_t { None = 0, PingPong = 1, Manual = 2, Thread = 3 };   // Thread: the motion-derived tread scroll

struct ScrollerDef {
	ScrollMode mode = ScrollMode::None;
	float ping[2] = {}, pong[2] = {}, pingDur[2] = {}, pongDur[2] = {}, manual[2] = {};   // seconds for the durations
	float side = 1.05f;   // DESIGN: near the original's 1.0 elmo either side of the centre
	float mult = 0.21f;   // DESIGN: near the original's 0.2 fallback scroll multiplier
	uint32_t treadMask = 0;   // 20-015: thread mode, the tread pieces (TreadScroll.h); 0: the whole model
	float pitch = 0;          // a belt painted on its own strip of the model's texture: the length of one link in u. 0: an endless texture
	uint32_t leftMask = 0;    // with a pitch: the belts on the +x side. treadMask then has those on the -x side
};

// what a unit keeps between steps; `sent` is the draw lane already written (Host/DrawWrites), not saved
struct ScrollerTrack {
	float start[2] = {}, end[2] = {};
	float count[2] = {};          // ping-pong countdown per axis, in scroller ticks
	bool dir[2] = {};             // per axis: true at ping, false at pong (installed cleared: tick one flips both)
	float prevX = 0, prevZ = 0, prevHeading = 0;
	int32_t lastFrame = 0;
	bool seeded = false, sent = false;
};

struct ScrollerIn { float x = 0, z = 0, heading = 0; bool carried = false; };   // heading in radians (forward is sin/cos of it in XZ)

inline void Step(const ScrollerDef& def, ScrollerTrack& t, const ScrollerIn& in, float dtTicks) {
	if (!t.seeded) { t.prevX = in.x; t.prevZ = in.z; t.prevHeading = in.heading; t.seeded = true; }
	const float dt = std::max(0.0f, dtTicks);
	switch (def.mode) {
	case ScrollMode::None:
		t.end[0] = t.start[0]; t.end[1] = t.start[1];   // installing None freezes the offset
		break;
	case ScrollMode::Manual:
		t.start[0] = t.end[0]; t.start[1] = t.end[1];
		t.end[0] += def.manual[0] * dt; t.end[1] += def.manual[1] * dt;
		break;
	case ScrollMode::PingPong: {
		bool flipped = false;
		for (int a = 0; a < 2; ++a) {
			// The first tick installs ping. Carry fractional overshoot across phase boundaries,
			// even if a delayed update spans several complete cycles.
			t.count[a] -= t.count[a] <= 0 ? std::max(0.0f, dt - 1.0f) : dt;
			if (t.count[a] > 0) continue;
			const float ping = std::max(1.0f, std::floor(def.pingDur[a] * SCROLL_RATE));
			const float pong = std::max(1.0f, std::floor(def.pongDur[a] * SCROLL_RATE));
			const float rest = std::fmod(-t.count[a], ping + pong);
			const float next = t.dir[a] ? pong : ping;
			if (rest < next) t.dir[a] = !t.dir[a];
			t.count[a] = (rest < next ? next : ping + pong) - rest;
			flipped = true;
		}
		if (flipped) for (int a = 0; a < 2; ++a) { const float v = t.dir[a] ? def.ping[a] : def.pong[a]; t.start[a] = v; t.end[a] = v; }
		break;
	}
	case ScrollMode::Thread: {
		if (in.carried) {
			// 22-005: settle both lanes and restart ground travel at the drop point.
			t.start[0] = t.end[0]; t.start[1] = t.end[1];
			t.seeded = false;
			return;
		}
		// no motion: no scroll, heading kept; the lanes settle (20-015: no drawn drift). Painted belts run against each other in a turn on the spot
		const bool turns = def.pitch > 0 && in.heading != t.prevHeading;
		if (in.x == t.prevX && in.z == t.prevZ && !turns) {
			t.start[0] = t.end[0]; t.start[1] = t.end[1]; t.prevHeading = in.heading; return;
		}
		t.start[0] = t.end[0]; t.start[1] = t.end[1];
		const float fx = SyncMath::Sin(in.heading), fz = SyncMath::Cos(in.heading);
		const float px = SyncMath::Sin(t.prevHeading), pz = SyncMath::Cos(t.prevHeading);
		const float rx = -fz, rz = fx, qx = -pz, qz = px;   // the local X (right) axes, now and last
		// Project on the mean of both forward axes. Normalizing it overstates travel through a turn.
		const float ax = (fx + px) * 0.5f, az = (fz + pz) * 0.5f;
		const float leadX = (in.x + rx * def.side) - (t.prevX + qx * def.side);
		const float leadZ = (in.z + rz * def.side) - (t.prevZ + qz * def.side);
		const float trailX = (in.x - rx * def.side) - (t.prevX - qx * def.side);
		const float trailZ = (in.z - rz * def.side) - (t.prevZ - qz * def.side);
		t.end[0] += (leadX * ax + leadZ * az) * def.mult;
		t.end[1] += (trailX * ax + trailZ * az) * def.mult;
		// one link looks as the next: both ends of the beat go back together by whole links, so the offset never leaves the strip
		if (def.pitch > 0) for (int lane = 0; lane < 2; ++lane) {
			const float whole = std::floor(t.start[lane] / def.pitch) * def.pitch;
			t.start[lane] -= whole; t.end[lane] -= whole;
		}
		break;
	}
	}
	t.prevX = in.x; t.prevZ = in.z; t.prevHeading = in.heading;
}

} // namespace KT1::Core::UnitScript

#endif
