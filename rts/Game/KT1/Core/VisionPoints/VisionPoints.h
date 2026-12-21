/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionPoints core (port leaves 12-060, 12-061; the point of 12-049..051): timed vision at a map point. No engine include.
//
// A point is an army's sight (and optionally omni) of one radius at x, z, gone at its end frame (no end: until removed).
// A unit whose def gives death vision leaves one where it dies.

#ifndef KT1_CORE_VISION_POINTS_H
#define KT1_CORE_VISION_POINTS_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::VisionPoints {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what State::Save writes changes
constexpr int32_t FOREVER = -1;        // DESIGN: an end frame that never comes

struct Config {
	float elmos_per_mu = 8.0f;   // DESIGN: as IntelCoverage (1 map unit = 1 map square)
	template<class S> void Describe(S& s) { s.Field("elmos_per_mu", elmos_per_mu); }
};

struct Point {
	int32_t unit = -1;      // the marker unit that carries the sight
	int32_t end = FOREVER;  // frame it goes
};

// a remote viewer (12-049..051): a structure that pays a charge, then upkeep, to hold a point at its target
enum class Phase : uint8_t { Idle, Charging, Up };
struct Viewer {
	Phase phase = Phase::Idle;
	float x = 0, z = 0;       // its target
	int32_t point = -1;       // its point's marker while Up
	int32_t readyAt = 0;      // frame from which it may charge again
};

struct State {
	std::map<int32_t, Point> points;    // by marker unit id; ordered: determinism
	std::map<int32_t, Viewer> viewers;  // by viewer unit id

	void Add(int32_t unit, int32_t frame, float seconds, int32_t fps) {
		points[unit] = {unit, seconds > 0 ? frame + std::max<int32_t>(1, static_cast<int32_t>(seconds * fps + 0.5f)) : FOREVER};
	}
	// the markers whose time is up at frame, ascending; they leave the state
	std::vector<int32_t> Expire(int32_t frame) {
		std::vector<int32_t> out;
		for (auto it = points.begin(); it != points.end();) {
			if (it->second.end != FOREVER && frame >= it->second.end) { out.push_back(it->first); it = points.erase(it); }
			else ++it;
		}
		return out;
	}
	// every point's marker unit, ascending
	std::vector<int32_t> Markers() const {
		std::vector<int32_t> out;
		for (const auto& [id, p] : points) out.push_back(id);
		return out;
	}
	bool Remove(int32_t unit) { return points.erase(unit) != 0; }
	// External removals detach the viewer before the unit id can be reused. Its next step starts cooldown.
	bool Destroyed(int32_t unit) {
		if (!Remove(unit)) return false;
		for (auto& [id, v] : viewers)
			if (v.phase == Phase::Up && v.point == unit) v.point = -1;
		return true;
	}

	void Save(Registry::Writer& w) const {
		w.U32(static_cast<uint32_t>(points.size()));
		for (const auto& [id, p] : points) { w.I32(id); w.I32(p.end); }
		w.U32(static_cast<uint32_t>(viewers.size()));
		for (const auto& [id, v] : viewers) { w.I32(id); w.U8(static_cast<uint8_t>(v.phase)); w.F32(v.x); w.F32(v.z); w.I32(v.point); w.I32(v.readyAt); }
	}
	bool Load(Registry::Reader& r) {
		points.clear();
		const uint32_t n = r.U32();
		if (!r.Ok() || !r.Fits(n, 8)) return false;   // DESIGN: one point is 8 bytes
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t id = r.I32(), end = r.I32();
			if (!r.Ok() || points.count(id) != 0) return false;
			points[id] = {id, end};
		}
		viewers.clear();
		const uint32_t m = r.U32();
		if (!r.Ok() || !r.Fits(m, 21)) return false;   // DESIGN: one viewer is 21 bytes
		for (uint32_t i = 0; i < m; ++i) {
			const int32_t id = r.I32();
			Viewer v;
			const uint8_t ph = r.U8();
			v.x = r.F32(); v.z = r.F32(); v.point = r.I32(); v.readyAt = r.I32();
			if (!r.Ok() || ph > static_cast<uint8_t>(Phase::Up) || viewers.count(id) != 0) return false;
			v.phase = static_cast<Phase>(ph);
			viewers[id] = v;
		}
		return r.Ok();
	}
};

} // namespace KT1::Core::VisionPoints

#endif
