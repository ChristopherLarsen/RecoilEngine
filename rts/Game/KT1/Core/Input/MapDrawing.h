/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Native map lines are received in order. An erase may already have removed any one of them.
#ifndef KT1_CORE_INPUT_MAP_DRAWING_H
#define KT1_CORE_INPUT_MAP_DRAWING_H

#include <algorithm>
#include <deque>
#include <string_view>

namespace KT1::Core::Input {

inline bool DrawingAllowed(std::string_view mode, bool disabled, bool spectator) {
	return !disabled && mode != "off" && (spectator || (mode != "spectators" && mode != "observing"));
}

// Test the whole segment so a fast stroke can be picked between samples.
inline bool BrushHit(float x, float z, float ax, float az, float bx, float bz, float radius) {
	const float dx = bx - ax, dz = bz - az;
	const float length2 = dx * dx + dz * dz;
	const float t = length2 > 0.0f ? std::clamp(((x - ax) * dx + (z - az) * dz) / length2, 0.0f, 1.0f) : 0.0f;
	const float ex = x - (ax + t * dx), ez = z - (az + t * dz);
	return ex * ex + ez * ez <= radius * radius;
}

class LineLifetime {
public:
	void Set(float seconds) {
		life = seconds;
		if (life <= 0.0f) pending.clear();   // untimed lines stay until manually erased
	}
	bool Active() const { return life > 0.0f; }
	unsigned Track(int quad, float now) {
		if (!Active()) return 0;
		if (++serial == 0) ++serial;   // untracked
		pending.push_back({quad, serial, now});
		return serial;
	}
	template<class Remove>
	void Expire(float now, Remove remove) {
		while (!pending.empty() && now - pending.front().time >= life) {
			remove(pending.front().quad, pending.front().serial);
			pending.pop_front();
		}
	}
private:
	struct Line { int quad; unsigned serial; float time; };
	std::deque<Line> pending;
	unsigned serial = 0;
	float life = 0.0f;
};

} // namespace KT1::Core::Input
#endif
