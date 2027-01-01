/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The crystal outcrop at a free mass deposit, engine-free: pointed six-sided crystals of unequal height standing out of a low
// rock. Owner 2026-12-31 (playtest bug 23): twice as tall as the three spikes before it (height 1), not wider (reach 0.77).
// Lengths are shares of the marker's radius; y is up. Lit once a heading, so the light comes from the map's sun at every turn.

#ifndef KT1_CORE_HUD_CRYSTAL_OUTCROP_H
#define KT1_CORE_HUD_CRYSTAL_OUTCROP_H

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace KT1::Core::HudMarks::Outcrop {

using Vec = std::array<float, 3>;
struct Vertex { Vec pos{}, colour{}; };
struct Crystal { float x, z, height, radius, leanX, leanZ, turn; };   // foot, size, how far the tip stands from the foot

constexpr float HEIGHT = 2.0f, REACH = 0.77f;      // REQ (owner 2026-12-31, bug 23): twice the old height, the old width
constexpr int SIDES = 6, TURNS = 16;               // DESIGN: a crystal's faces; headings with a lit model of their own
// DESIGN: one leading crystal, its companions leaning away from it, splinters at the foot
constexpr Crystal CRYSTALS[] = {
	{0.02f, -0.04f, 2.00f, 0.235f, 0.07f, -0.05f, 0.2f},
	{-0.25f, 0.13f, 1.45f, 0.180f, -0.17f, 0.08f, 0.7f},
	{0.27f, 0.12f, 1.18f, 0.165f, 0.17f, 0.10f, 0.1f},
	{0.05f, 0.33f, 0.82f, 0.145f, 0.05f, 0.20f, 0.5f},
	{-0.16f, -0.29f, 0.95f, 0.145f, -0.12f, -0.18f, 0.9f},
	{0.31f, -0.24f, 0.62f, 0.120f, 0.18f, -0.14f, 0.3f},
	{-0.46f, -0.07f, 0.50f, 0.105f, -0.16f, -0.04f, 0.6f},
};
constexpr float SHOULDER = 0.74f, TAPER = 0.84f;   // DESIGN: where the point begins, and the width there
constexpr Vec ROOT{0.05f, 0.27f, 0.14f}, BODY{0.20f, 0.78f, 0.37f}, TIP{0.56f, 1.0f, 0.66f};   // DESIGN: dark foot, pale point
constexpr Vec STONE{0.30f, 0.28f, 0.24f};          // DESIGN
constexpr float SHADE = 0.52f, LIT = 0.78f;        // DESIGN: light on a face turned away, and what the sun adds

inline Vec Sub(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec Cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec Unit(const Vec& a) {
	const float n = std::sqrt(std::max(Dot(a, a), 1e-12f));
	return {a[0] / n, a[1] / n, a[2] / n};
}

// which of the TURNS lit models a heading in degrees takes
inline int TurnOf(float degrees) {
	const int k = static_cast<int>(std::floor(degrees / 360.0f * TURNS + 0.5f)) % TURNS;
	return k < 0 ? k + TURNS : k;
}

// the triangles, three vertices each, counter-clockwise from outside; `sun` points to the sun
inline std::vector<Vertex> Build(int turn, const Vec& sun) {
	constexpr float TAU = 6.28318530717958647692f;
	const float a = TAU * static_cast<float>(turn) / TURNS, c = std::cos(a), s = std::sin(a);
	const auto placed = [&](const Vec& p) { return Vec{p[0] * c + p[2] * s, p[1], p[2] * c - p[0] * s}; };
	const Vec to = Unit(sun);
	std::vector<Vertex> out;
	const auto face = [&](const Vec (&p)[3], const Vec (&col)[3], const Vec& from) {
		const Vec q[3] = {placed(p[0]), placed(p[1]), placed(p[2])};
		Vec n = Unit(Cross(Sub(q[1], q[0]), Sub(q[2], q[0])));
		const bool flip = Dot(n, Sub(q[0], placed(from))) < 0.0f;
		if (flip) n = {-n[0], -n[1], -n[2]};
		const float light = SHADE + LIT * std::max(0.0f, Dot(n, to));
		for (const int k: {0, flip ? 2 : 1, flip ? 1 : 2}) {
			Vertex v;
			v.pos = q[k];
			for (int i = 0; i < 3; ++i) v.colour[i] = std::min(1.0f, col[k][i] * light);
			out.push_back(v);
		}
	};
	for (const Crystal& g: CRYSTALS) {
		const auto ring = [&](int k, float up, float wide) {
			const float t = g.turn + TAU * static_cast<float>(k % SIDES) / SIDES;
			return Vec{g.x + g.leanX * up + std::cos(t) * g.radius * wide, g.height * up, g.z + g.leanZ * up + std::sin(t) * g.radius * wide};
		};
		const Vec tip{g.x + g.leanX, g.height, g.z + g.leanZ}, inside{g.x + g.leanX * 0.5f, g.height * 0.5f, g.z + g.leanZ * 0.5f};
		for (int k = 0; k < SIDES; ++k) {
			const Vec lo0 = ring(k, 0.0f, 1.0f), lo1 = ring(k + 1, 0.0f, 1.0f), hi0 = ring(k, SHOULDER, TAPER), hi1 = ring(k + 1, SHOULDER, TAPER);
			face({lo0, lo1, hi1}, {ROOT, ROOT, BODY}, inside);
			face({lo0, hi1, hi0}, {ROOT, BODY, BODY}, inside);
			face({hi0, hi1, tip}, {BODY, BODY, TIP}, inside);
		}
	}
	constexpr int EDGES = 9;                       // DESIGN: the rock: an uneven low mound
	constexpr float ROCK_TOP = 0.20f, UNEVEN[EDGES] = {1.0f, 0.86f, 0.97f, 0.82f, 0.95f, 1.0f, 0.84f, 0.93f, 0.88f};
	const auto rim = [&](int k) {
		const float t = TAU * static_cast<float>(k % EDGES) / EDGES, r = REACH * UNEVEN[k % EDGES];
		return Vec{std::cos(t) * r, 0.0f, std::sin(t) * r};
	};
	for (int k = 0; k < EDGES; ++k) face({rim(k), rim(k + 1), {0.0f, ROCK_TOP, 0.0f}}, {STONE, STONE, STONE}, {0.0f, -1.0f, 0.0f});
	return out;
}

} // namespace KT1::Core::HudMarks::Outcrop

#endif
