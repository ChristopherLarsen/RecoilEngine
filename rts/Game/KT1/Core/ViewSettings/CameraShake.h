/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: camera shake from any explosion (port leaf 19-024): a blast has a centre, a reach and a strength; the view
// shakes by the sum of the blasts near its focus, scaled by the player's option, and an orthographic view never shakes.
// No engine include. The strategic blasts in Draw/FxFields feed the same set (they call Add with their own values).

#ifndef KT1_CORE_VIEW_CAMERA_SHAKE_H
#define KT1_CORE_VIEW_CAMERA_SHAKE_H

#include <algorithm>
#include <cmath>
#include <vector>

namespace KT1::Core::ViewSettings {

struct ShakeConfig {
	int most = 16;                 // DESIGN: blasts held at once; the oldest goes first
	float cap = 24.0f;             // DESIGN: the largest offset, elmos
	float frequency = 38.0f;       // DESIGN: radians a second of the main oscillation
};

struct ShakeBlast {
	float x = 0.0f, y = 0.0f, z = 0.0f;
	float range = 0.0f;            // elmos: no shake from the edge of it outwards
	float strength = 0.0f;         // elmos of offset at the centre, at the start
	float seconds = 0.0f;          // how long it lasts
	float age = 0.0f;
};

struct ShakeSet {
	std::vector<ShakeBlast> blasts;

	void Add(const ShakeBlast& blast, const ShakeConfig& cfg) {
		if (blast.range <= 0.0f || blast.strength <= 0.0f || blast.seconds <= 0.0f) return;
		if (static_cast<int>(blasts.size()) >= cfg.most) blasts.erase(blasts.begin());
		blasts.push_back(blast);
	}
	void Step(float dt) {
		for (auto& b: blasts) b.age += dt;
		std::erase_if(blasts, [](const ShakeBlast& b) { return b.age >= b.seconds; });
	}
};

// One blast's offset at a point: linear in the distance to its reach and in its remaining time.
inline float BlastAmplitude(const ShakeBlast& b, float fx, float fy, float fz) {
	const float dx = fx - b.x, dy = fy - b.y, dz = fz - b.z;
	const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (d >= b.range || b.age >= b.seconds) return 0.0f;
	return b.strength * (1.0f - d / b.range) * (1.0f - b.age / b.seconds);
}

// The summed offset size at the view's focus. mult: the option (0 off, 1 normal); ortho: no shake in an orthographic view.
inline float ShakeAmplitude(const ShakeSet& set, const ShakeConfig& cfg, float fx, float fy, float fz, float mult, bool ortho) {
	if (ortho || mult <= 0.0f) return 0.0f;
	float sum = 0.0f;
	for (const auto& b: set.blasts) sum += BlastAmplitude(b, fx, fy, fz);
	return std::min(sum * mult, cfg.cap);
}

struct ShakeOffset { float right = 0.0f, up = 0.0f; };
// the view's offset at a draw time: two out-of-step oscillations, so it does not move along one line
inline ShakeOffset ShakeAt(float amplitude, float seconds, const ShakeConfig& cfg) {
	return {amplitude * std::sin(seconds * cfg.frequency), amplitude * std::sin(seconds * cfg.frequency * 1.31f + 1.7f)};
}

} // namespace KT1::Core::ViewSettings

#endif
