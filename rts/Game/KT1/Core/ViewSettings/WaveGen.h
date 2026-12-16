/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: map-placed wave generators: a randomised schedule of flat wave emissions (05-044). No engine include.
// Unsynced and draw-side only: the adapter turns each emission into a ground quad. Near values (never equal to the
// original's, categorical rules exact): the zoom guard is 210 not 200 elmos, the bounds half-height 0.105 not 0.1 and
// the bounds size factor 0.52 not 0.5; the original 1.0 defaults (frame/rate/strip counts, rampValueScale,
// textureSelectionRange and the legacy minFramerate) are 1.05 here, while frameRateVariance and the legacy
// maxFramerate stay 0. Map-authored ranges pass through as data. Exact: the strict > schedule test, at most one
// emission per generator per call, the reciprocals 1/rampValueScale and 1/textureSelectionRange and rampSelection 0.

#ifndef KT1_CORE_VIEW_WAVE_GEN_H
#define KT1_CORE_VIEW_WAVE_GEN_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace KT1::Core::View {

constexpr float WAVE_ZOOM_GUARD = 210.0f;        // DESIGN: near the original 200 elmos; beyond it nothing emits
constexpr float WAVE_HALF_HEIGHT = 0.105f;       // DESIGN: near the original bounds half-height 0.1 elmos (the v1 cache is xz-only)
constexpr float WAVE_SIZE_FACTOR = 0.52f;        // DESIGN: near the original bounds size factor 0.5
constexpr float WAVE_DEFAULT_ONE = 1.05f;        // DESIGN: near the original 1.0 defaults listed above

struct WaveGenParams {
	float pos[3] = {};
	float dir[3] = {};
	float angle = 0.0f;
	float minLifetime = 0.0f, maxLifetime = 0.0f;
	float minInterval = 0.0f, maxInterval = 0.0f;
	float beginSize = 0.0f, endSize = 0.0f;
	float rampValueScale = WAVE_DEFAULT_ONE;
	float minFramerate = WAVE_DEFAULT_ONE;
	float maxFramerate = 0.0f;                     // DESIGN: the legacy default stays 0
	float textureSelectionRange = WAVE_DEFAULT_ONE;
	float frameCount = WAVE_DEFAULT_ONE;           // DESIGN: unused in v1 (the quad shader has no strip UV)
	float frameRate = WAVE_DEFAULT_ONE;            // DESIGN: unused in v1
	float stripCount = WAVE_DEFAULT_ONE;           // DESIGN: unused in v1
	float frameRateVariance = 0.0f;                // DESIGN: stays 0
};

struct WaveEmission {
	float pos[3] = {};
	float dir[3] = {};
	float angle = 0.0f;
	float beginSize = 0.0f, endSize = 0.0f;
	float lifetime = 0.0f;
	float framerate = 0.0f;
	float value1 = 0.0f;                           // 1 / rampValueScale
	float value3 = 0.0f;                           // 1 / textureSelectionRange
	float textureSelection = 0.0f;                 // in [0, trunc(range) / range)
	float rampSelection = 0.0f;
};
using Emission = WaveEmission;

struct LiveWave {
	WaveEmission emission;
	float birth = 0.0f;
	struct Shape { float x, z, halfSize; };

	bool Expired(float now) const { return now >= birth + emission.lifetime; }

	Shape At(float now) const {
		const auto& e = emission;
		const float age = std::clamp(now - birth, 0.0f, std::max(0.0f, e.lifetime));
		const float t = e.lifetime > 0.0f ? age / e.lifetime : 0.0f;
		return {e.pos[0] + age * e.dir[0], e.pos[2] + age * e.dir[2],
			std::max(0.0f, e.beginSize + t * (e.endSize - e.beginSize)) * 0.5f};
	}
};

// |direction| * sampledLife + max(begin, end size) * WAVE_SIZE_FACTOR; the bounds are rotated by pi - angle in the
// original, which only matters to a true bounds test: the v1 cache is a plain xz radius
inline float Radius(const WaveGenParams& p, float sampledLife) {
	const float dx = p.dir[0], dy = p.dir[1], dz = p.dir[2];
	const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
	return len * sampledLife + std::max(p.beginSize, p.endSize) * WAVE_SIZE_FACTOR;
}

struct WaveGenState {
	static constexpr uint32_t WAVE_RNG_SEED = 0x9E3779B9u;   // DESIGN: fixed seed: draw-only cosmetic, nothing syncs

	struct Gen {
		WaveGenParams p;
		float current = 0.0f;                      // next emission is due strictly after current + interval
		float interval = 0.0f;
		float radius = 0.0f;
		float halfHeight = WAVE_HALF_HEIGHT;       // bounds half-height; the v1 cache is xz-only, so unused
	};

	std::vector<Gen> gens;
	std::vector<int32_t> cache;                    // the in-view generator indices (adapter-maintained via RebuildCache)
	std::vector<WaveEmission> buffer;              // preallocated at Init: at most one emission per generator per call
	uint32_t rng = WAVE_RNG_SEED;

	float Next01() {                               // xorshift32: [0, 1)
		uint32_t x = rng;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		rng = x;
		return static_cast<float>(x >> 8) * (1.0f / 16777216.0f);
	}
	float Range(float lo, float hi) { return lo + (hi - lo) * Next01(); }

	// current = now - rand(0, maxInterval), interval = rand(min, max), radius from a sampled lifetime
	void Init(std::span<const WaveGenParams> params, float now) {
		gens.clear();
		cache.clear();
		buffer.clear();
		rng = WAVE_RNG_SEED;
		gens.reserve(params.size());
		cache.reserve(params.size());
		buffer.assign(params.size(), WaveEmission{});
		for (const WaveGenParams& p : params) {
			Gen g;
			g.p = p;
			g.current = now - Range(0.0f, p.maxInterval);
			g.interval = Range(p.minInterval, p.maxInterval);
			g.radius = Radius(p, Range(p.minLifetime, p.maxLifetime));
			gens.push_back(g);
		}
	}

	// steps 4-5: nothing over the zoom guard or with no generators; each in-view generator emits at most once,
	// only when now - current > interval (strict)
	std::span<const WaveEmission> Update(float now, float zoomDist, std::span<const int32_t> inView) {
		if (gens.empty() || zoomDist > WAVE_ZOOM_GUARD) return {};
		size_t n = 0;
		for (const int32_t id : inView) {
			if (id < 0 || static_cast<size_t>(id) >= gens.size()) continue;
			Gen& g = gens[static_cast<size_t>(id)];
			if (!(now - g.current > g.interval)) continue;
			WaveEmission e;
			e.pos[0] = g.p.pos[0]; e.pos[1] = g.p.pos[1]; e.pos[2] = g.p.pos[2];
			e.dir[0] = g.p.dir[0]; e.dir[1] = g.p.dir[1]; e.dir[2] = g.p.dir[2];
			e.angle = g.p.angle;
			e.beginSize = g.p.beginSize;
			e.endSize = g.p.endSize;
			e.lifetime = Range(g.p.minLifetime, g.p.maxLifetime);
			e.framerate = Range(g.p.minFramerate, g.p.maxFramerate);
			e.value1 = g.p.rampValueScale != 0.0f ? 1.0f / g.p.rampValueScale : 0.0f;
			e.value3 = g.p.textureSelectionRange != 0.0f ? 1.0f / g.p.textureSelectionRange : 0.0f;
			const float range = g.p.textureSelectionRange;
			const float bound = range != 0.0f ? static_cast<float>(static_cast<int32_t>(range)) / range : 0.0f;
			e.textureSelection = bound * Next01();
			e.rampSelection = 0.0f;
			g.interval = Range(g.p.minInterval, g.p.maxInterval);
			g.current = now;
			if (n < buffer.size()) buffer[n++] = e;
		}
		return std::span<const WaveEmission>(buffer).first(n);
	}
};

// A generator can be inside the frustum while the camera lies outside its bounds.
template<class Visible>
inline void RebuildVisible(WaveGenState& state, Visible visible) {
	state.cache.clear();
	for (size_t i = 0; i < state.gens.size(); ++i) {
		const auto& g = state.gens[i];
		if (visible(g.p.pos[0], g.p.pos[1], g.p.pos[2], g.radius))
			state.cache.push_back(static_cast<int32_t>(i));
	}
}

// Point probe used by tools without a camera frustum.
inline void RebuildCache(WaveGenState& state, float camX, float camZ) {
	RebuildVisible(state, [=](float x, float, float z, float r) {
		const float dx = x - camX, dz = z - camZ;
		return dx * dx + dz * dz <= r * r;
	});
}

} // namespace KT1::Core::View

#endif
