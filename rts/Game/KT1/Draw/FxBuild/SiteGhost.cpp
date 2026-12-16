/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: how a building site is shown (LUA-FREE D15; the pure rules of LuaUI/lib/site_ghost.lua). The Lua keeps its
// copy for the placement widgets until they are ported.

#include "Game/KT1/Draw/FxBuild/SiteGhost.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace KT1::FxBuild {
namespace {

constexpr float SAME_CIRCLE = 1.0f;          // DESIGN: Near: circles closer than this in place and radius are one
constexpr float BRIGHT_WIDTH = 2.0f;         // DESIGN: QueuedStyle, a hovered queued site's outline
constexpr float NOW_BELOW_S = 0.5f;          // DESIGN: StartLabel
constexpr int SECONDS_A_MINUTE = 60;         // DESIGN: StartLabel
constexpr float TURN = 6.28318530717958647692f;  // DESIGN: a full turn

void Tint(float (&out)[3], const float (&rgb)[3]) { std::copy(std::begin(rgb), std::end(rgb), std::begin(out)); }   // DESIGN: rgb

SiteStyle Style(SiteState state, const float (&rgb)[3], float model, float fill, float line, float width) {   // DESIGN: rgb
	SiteStyle s;
	s.state = state;
	Tint(s.rgb, rgb);
	s.model = model;
	s.fill = fill;
	s.line = line;
	s.width = width;
	return s;
}

bool Same(const Reach& a, const Reach& b) {
	return std::fabs(a.x - b.x) < SAME_CIRCLE && std::fabs(a.z - b.z) < SAME_CIRCLE && std::fabs(a.radius - b.radius) < SAME_CIRCLE;
}

// the middle of a segment lies inside another circle
bool Covered(std::span<const Reach> circles, size_t own, float x, float z) {
	for (size_t j = 0; j < circles.size(); j++) {
		const Reach& o = circles[j];
		if (j == own || Same(o, circles[own])) continue;
		const float dx = x - o.x, dz = z - o.z;
		if (dx * dx + dz * dz < o.radius * o.radius) return true;
	}
	return false;
}

} // namespace

float GhostAlpha(const SiteGhostConfig& c, float progress) {
	const float p = std::clamp(progress, 0.0f, 1.0f);
	// A second pass is only a fallback for non-native materials. Keep the real surface visible at every stage.
	return 0.5f * c.ghost_from * (1.0f - p);
}

void Footprint(const SiteGhostConfig& c, int32_t xsize, int32_t zsize, int32_t facing, float& width, float& depth) {
	width = static_cast<float>(xsize) * c.square;
	depth = static_cast<float>(zsize) * c.square;
	if (facing % 2 != 0) std::swap(width, depth);     // DESIGN: a quarter turn swaps the sides
}

SiteStyle ActiveStyle(const SiteGhostConfig& c, bool refused) {
	return Style(refused ? SiteState::Refused : SiteState::Valid, refused ? c.tint_refused : c.tint_valid, c.model_alpha,
		c.fill_alpha, c.line_alpha, c.line_width);
}

SiteStyle QueuedStyle(const SiteGhostConfig& c, bool valid, bool bright) {
	return Style(valid ? SiteState::Queued : SiteState::QueuedInvalid, valid ? c.tint_queued : c.tint_refused,
		bright ? c.model_alpha : c.queued_model_alpha, 0.0f, bright ? 1.0f : c.line_alpha, bright ? BRIGHT_WIDTH : c.line_width);
}

SiteStyle ActiveSiteStyle(const SiteGhostConfig& c, float progress) {
	constexpr float steel[] = {0.32f, 0.57f, 0.72f};
	return Style(SiteState::Active, steel, GhostAlpha(c, progress), c.fill_alpha, c.line_alpha, c.line_width);
}

void StartTimes(float x, float z, float speed, float power, std::span<const QueuedWork> queue, std::vector<float>& out) {
	out.clear();
	float t = 0.0f;
	for (const QueuedWork& site : queue) {
		const float dx = site.x - x, dz = site.z - z;
		if (speed > 0.0f) t += std::sqrt(dx * dx + dz * dz) / speed;
		out.push_back(t);
		if (power > 0.0f) t += site.work / power;
		x = site.x;
		z = site.z;
	}
}

std::string StartLabel(float seconds) {
	if (seconds < NOW_BELOW_S) return "now";
	const int s = static_cast<int>(std::floor(seconds + NOW_BELOW_S));
	char text[32];   // DESIGN: minutes, a colon and two digits
	std::snprintf(text, sizeof(text), "%d:%02d", s / SECONDS_A_MINUTE, s % SECONDS_A_MINUTE);
	return text;
}

void Neighbours(const SiteGhostConfig& c, std::span<const SiteAt> sites, std::span<const Structure> structures,
	std::vector<int32_t>& out) {
	const float r2 = c.neighbour_radius * c.neighbour_radius;
	std::vector<std::pair<float, int32_t>> best;     // squared distance (a linked one: before all), unit
	for (const Structure& u : structures) {
		float nearest = -1.0f;
		for (const SiteAt& site : sites) {
			const float dx = u.x - site.x, dz = u.z - site.z;
			const float d2 = dx * dx + dz * dz;
			if (nearest < 0.0f || d2 < nearest) nearest = d2;
		}
		if (u.linked) best.emplace_back(-1.0f, u.unit);
		else if (nearest >= 0.0f && nearest <= r2) best.emplace_back(nearest, u.unit);
	}
	std::sort(best.begin(), best.end());
	const size_t n = std::min(best.size(), static_cast<size_t>(std::max(c.neighbour_max, 0)));
	out.clear();
	for (size_t i = 0; i < n; i++) out.push_back(best[i].second);
	std::sort(out.begin(), out.end());
}

bool InReachOfAny(float x, float z, float width, float depth, std::span<const Reach> builders) {
	if (builders.empty()) return true;
	for (const Reach& b : builders) {
		const float dx = std::max(std::fabs(b.x - x) - width * 0.5f, 0.0f);   // DESIGN: half the width
		const float dz = std::max(std::fabs(b.z - z) - depth * 0.5f, 0.0f);   // DESIGN: half the depth
		if (dx * dx + dz * dz <= b.radius * b.radius) return true;
	}
	return false;
}

void ReachArcs(const SiteGhostConfig& c, std::span<const Reach> circles, std::vector<Segment>& out) {
	out.clear();
	const int n = c.reach_segments;
	for (size_t i = 0; i < circles.size() && n > 0; i++) {
		const Reach& circle = circles[i];
		const auto before = circles.first(i);
		if (!(circle.radius > 0.0f) || std::any_of(before.begin(), before.end(), [&circle](const Reach& o) { return Same(o, circle); }))
			continue;
		const auto at = [&circle](float angle, float& x, float& z) {
			x = circle.x + circle.radius * std::cos(angle);
			z = circle.z + circle.radius * std::sin(angle);
		};
		for (int k = 0; k < n; k++) {
			const float a0 = TURN * static_cast<float>(k) / static_cast<float>(n);
			const float a1 = TURN * static_cast<float>(k + 1) / static_cast<float>(n);
			float mx = 0.0f, mz = 0.0f;
			at((a0 + a1) * 0.5f, mx, mz);   // DESIGN: the segment's middle
			if (Covered(circles, i, mx, mz)) continue;
			Segment s;
			at(a0, s.x0, s.z0);
			at(a1, s.x1, s.z1);
			out.push_back(s);
		}
	}
}

} // namespace KT1::FxBuild
