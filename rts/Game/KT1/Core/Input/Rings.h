/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Range rings (LuaUI/config/ring_palette.lua, LuaUI/lib/range_filters.lua; UI-SPEC 6.9.1, UI-GAP-017): a weapon's role, the filter
// a ring belongs to, the dashes, the ring under a point and the outline of merged rings. Colours and styles are handed over. No
// engine include.

#ifndef KT1_CORE_INPUT_RINGS_H
#define KT1_CORE_INPUT_RINGS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace KT1::Core::Input {

struct RangeWeapon {
	float range = 0, least = 0;           // elmos; least 0: no inner ring
	std::string role;
	bool interceptor = false;
};
inline std::string WeaponRole(const std::string& targets, const std::string& arc, const std::string& artillery, bool high) {
	const auto has = [&](const char* k) { return ("," + targets + ",").find("," + std::string(k) + ",") != std::string::npos; };
	const bool ground = has("land");
	if (!ground && (has("air") || has("missile"))) return "antiair";
	if (!ground && !has("air") && (has("under water") || has("water surface") || has("sea floor"))) return "antinaval";
	return arc == "high" || artillery == "1" || high ? "indirect" : "direct";
}
inline std::string FilterOf(const std::string& role, bool interceptor) {
	if (interceptor) return "defence";
	return role == "stealth_radar" || role == "stealth_sonar" || role == "cloak_field" || role == "jam" ? "counter" : role;
}
inline bool Intel(const std::string& filter) { return filter == "radar" || filter == "sonar" || filter == "omni" || filter == "counter"; }
inline const char* SectionOf(const std::string& filter) { return Intel(filter) ? "intel" : "mil"; }

// the filters as one text, " antiair direct +mil -hovered ": shown filters, combined sections, conditions that are off
struct Filters {
	std::string text;                     // empty: no filters, everything shows
	bool Has(const std::string& word) const { return text.find(" " + word + " ") != std::string::npos; }
	bool Shown(const std::string& filter) const { return text.empty() || Has(filter); }
	bool Merged(const std::string& filter) const { return !text.empty() && Has(std::string("+") + SectionOf(filter)); }
	bool When(const char* condition) const { return !Has(std::string("-") + condition); }
	bool Any() const {
		if (text.empty()) return true;
		for (const char* f: {"antiair", "antinaval", "defence", "direct", "indirect", "build", "radar", "sonar", "omni", "counter"}) if (Has(f)) return true;
		return false;
	}
};

using Rgb = std::array<float, 3>;
struct RingLook { Rgb colour{}; float width = 1; int on = 0, period = 0; };       // period 0: solid
inline bool Dashed(const RingLook& look, int segment) { return look.period == 0 || segment % look.period < look.on; }   // segment from 0
inline Rgb Mixed(const Rgb& c, const Rgb& tint) {
	constexpr float MIX = 0.45f;          // DESIGN (2026-10-30)
	Rgb out;
	for (size_t i = 0; i < out.size(); ++i) out[i] = c[i] + (tint[i] - c[i]) * MIX;
	return out;
}

struct RangeRing {
	float x = 0, z = 0, r = 0, alpha = 0;
	std::string role, name, filter;
};
inline const RangeRing* RingAt(const std::vector<RangeRing>& rings, float x, float z) {
	constexpr float NEAR = 14.0f;         // DESIGN: elmos from the line that count as on it
	const RangeRing* best = nullptr;
	float least = NEAR;
	for (const auto& g: rings) {
		const float d = std::abs(std::hypot(x - g.x, z - g.z) - g.r);
		if (d > least) continue;
		best = &g;
		least = d;
	}
	return best;
}

struct Arc { float x = 0, z = 0, r = 0, from = 0, to = 0; };
// the outer outline of circles: each circle's arcs outside every other circle
inline std::vector<Arc> Outline(const std::vector<const RangeRing*>& circles) {
	constexpr float TURN = 2.0f * std::numbers::pi_v<float>;
	std::vector<Arc> out;
	for (size_t i = 0; i < circles.size(); ++i) {
		const auto& c = *circles[i];
		std::vector<std::pair<float, float>> cover;
		bool whole = false;
		for (size_t j = 0; j < circles.size(); ++j) {
			if (i == j) continue;
			const auto& o = *circles[j];
			const float dx = o.x - c.x, dz = o.z - c.z, d = std::hypot(dx, dz);
			if (d + c.r <= o.r) whole = whole || !(d == 0.0f && c.r == o.r && i < j);        // of two equal circles the first stays
			else if (d > 0.0f && d < c.r + o.r && d + o.r > c.r) {
				const float mid = std::atan2(dz, dx), half = std::acos(std::clamp((c.r * c.r + d * d - o.r * o.r) / (2.0f * c.r * d), -1.0f, 1.0f));
				const auto wrap = [](float a) { return a - TURN * std::floor(a / TURN); };
				const float a = wrap(mid - half), b = wrap(mid + half);
				if (a <= b) cover.emplace_back(a, b);
				else {
					cover.emplace_back(a, TURN);
					cover.emplace_back(0.0f, b);
				}
			}
		}
		if (whole) continue;
		std::sort(cover.begin(), cover.end());
		float at = 0.0f;
		for (const auto& [a, b]: cover) {
			if (a > at) out.push_back({c.x, c.z, c.r, at, a});
			at = std::max(at, b);
		}
		if (at < TURN) out.push_back({c.x, c.z, c.r, at, TURN});
	}
	return out;
}

} // namespace KT1::Core::Input

#endif
