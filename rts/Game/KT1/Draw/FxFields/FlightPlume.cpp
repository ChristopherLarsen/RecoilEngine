/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 StrategicFx: FlightPlume.h.

#include "Game/KT1/Draw/FxFields/FlightPlume.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/FxFields/LargeLook.h"

namespace KT1::FxFields {

using Core::Fx::Vec3;

namespace {

constexpr int ACROSS = 5;                                             // vertices across the band (DESIGN)
constexpr float PLACE[ACROSS] = {-1.0f, -0.55f, 0.0f, 0.55f, 1.0f};   // DESIGN
constexpr float THICK[ACROSS] = {0.0f, 0.72f, 1.0f, 0.72f, 0.0f};     // opacity across it: no hard edge (DESIGN)
constexpr float SHADE[ACROSS] = {0.80f, 0.86f, 0.95f, 1.0f, 1.0f};    // lit from one side, so it reads as round (DESIGN)

// the same value for the same moment of the flight, however old it is: the lumps stay where they are
float Lump(float time, float salt) {
	const float v = std::sin(time * 91.7f + salt) * 4375.85f;   // DESIGN
	return v - std::floor(v);
}

Vec3 Side(const Vec3& way, const Vec3& at, const Vec3& eye) {
	const Vec3 e{at.x - eye.x, at.y - eye.y, at.z - eye.z};
	const Vec3 s{way.y * e.z - way.z * e.y, way.z * e.x - way.x * e.z, way.x * e.y - way.y * e.x};
	const float n = std::hypot(s.x, s.y, s.z);
	return n > 1e-4f ? Vec3{s.x / n, s.y / n, s.z / n} : Vec3{};      // seen end on: no width (DESIGN)
}

struct Row { Vec3 at, side; float width = 0.0f, rgba[4] = {0, 0, 0, 0}; };

void Strip(const Row& a, const Row& b, bool shaded, PlumeMesh& out) {
	const auto vertex = [&](const Row& r, int i) {
		const float k = PLACE[i] * r.width, s = shaded ? SHADE[i] : 1.0f;
		return PlumeVertex{{r.at.x + r.side.x * k, r.at.y + r.side.y * k, r.at.z + r.side.z * k}, {r.rgba[0] * s, r.rgba[1] * s, r.rgba[2] * s, r.rgba[3] * THICK[i]}};
	};
	for (int i = 0; i + 1 < ACROSS; ++i) {
		const PlumeVertex p = vertex(a, i), q = vertex(a, i + 1), u = vertex(b, i), v = vertex(b, i + 1);
		for (const PlumeVertex& k: {p, q, u, q, v, u}) out.push_back(k);
	}
}

} // namespace

PlumeLook PlumeOf(const FlightClass& c, float life, float scale) {
	PlumeLook p;
	const float top = std::max({c.rgb[0], c.rgb[1], c.rgb[2]}), low = std::min({c.rgb[0], c.rgb[1], c.rgb[2]});
	if (top > 0.0f && low < 0.6f * top) {   // DESIGN
		for (int i = 0; i < 3; ++i) p.flame[i] = c.rgb[i] / top;   // DESIGN
	} else if (!c.beam) {
		p.flame[0] = 0.56f, p.flame[1] = 0.60f, p.flame[2] = 1.0f;   // DESIGN
	}
	for (int i = 0; i < 3; ++i) p.smoke[i] = p.smoke[i] * 0.94f + p.flame[i] * 0.06f;   // a breath of its colour (DESIGN)
	p.life = life;
	const float s = std::clamp(scale, 0.45f, 1.0f);                   // a submarine's small missile: a thinner trail, never a thread (DESIGN)
	for (float* v: {&p.width0, &p.width1, &p.flameLength, &p.flameWidth}) *v *= s;
	return p;
}

void PlumeBand(std::span<const PlumePoint> points, const Vec3& tail, bool flies, float now, const Vec3& eye, const PlumeLook& look, PlumeMesh& smoke, PlumeMesh& hot) {
	Row before, glow;
	bool have = false;
	const size_t n = points.size() + (flies ? 1 : 0);
	const auto at = [&](size_t i) { return i < points.size() ? points[i].at : tail; };
	for (size_t i = 0; i < n; ++i) {
		const Vec3 p = at(i), a = at(i > 0 ? i - 1 : i), b = at(i + 1 < n ? i + 1 : i);
		Vec3 way{b.x - a.x, b.y - a.y, b.z - a.z};
		const float length = std::hypot(way.x, way.y, way.z);
		if (length < 1e-3f) continue;   // DESIGN
		way = {way.x / length, way.y / length, way.z / length};
		const float time = i < points.size() ? points[i].time : now;
		const float age = std::max(0.0f, now - time), k = age / look.life;
		if (k >= 1.0f) continue;
		const float lump = Lump(time, 0.0f);
		Row r;
		r.at = p;
		r.side = Side(way, p, eye);
		r.width = (look.width0 + (look.width1 - look.width0) * std::sqrt(k)) * (1.0f + (lump - 0.5f) * 0.5f * std::min(1.0f, k * 6.0f));   // DESIGN
		const float fade = (1.0f - k) * (1.0f - k);
		for (int c = 0; c < 3; ++c) r.rgba[c] = look.smoke[c] * (0.86f + 0.14f * Lump(time, 2.0f));   // DESIGN
		r.rgba[3] = look.alpha * fade * (0.72f + 0.28f * Lump(time, 5.0f));   // DESIGN
		Row h = r;
		const float heat = std::max(0.0f, 1.0f - age / look.hotLife);
		h.width = r.width * 0.7f;   // DESIGN
		for (int c = 0; c < 3; ++c) h.rgba[c] = look.flame[c] + (1.0f - look.flame[c]) * 0.5f * heat * heat;   // DESIGN
		h.rgba[3] = 0.85f * heat * heat;   // DESIGN
		if (have) {
			Strip(before, r, true, smoke);
			if (glow.rgba[3] > 0.0f || h.rgba[3] > 0.0f) Strip(glow, h, false, hot);
		}
		before = r;
		glow = h;
		have = true;
	}
}

void PlumeFlame(const Vec3& tail, const Vec3& way, float now, const Vec3& eye, const PlumeLook& look, PlumeMesh& hot) {
	const float flicker = 0.88f + 0.08f * std::sin(now * 61.0f) + 0.04f * std::sin(now * 97.0f);   // DESIGN
	const Vec3 side = Side(way, tail, eye);
	constexpr float ALONG[] = {0.0f, 0.18f, 0.5f, 1.0f}, WIDE[] = {0.55f, 1.0f, 0.62f, 0.05f}, BRIGHT[] = {1.0f, 0.95f, 0.5f, 0.0f};   // DESIGN
	for (const bool heart: {false, true}) {
		const float length = look.flameLength * flicker * (heart ? 0.5f : 1.0f), width = look.flameWidth * (heart ? 0.42f : 1.0f);   // DESIGN
		Row before;
		for (int i = 0; i < 4; ++i) {   // DESIGN
			Row r;
			const float back = length * ALONG[i];
			r.at = {tail.x - way.x * back, tail.y - way.y * back, tail.z - way.z * back};
			r.side = side;
			r.width = width * WIDE[i];
			for (int c = 0; c < 3; ++c) r.rgba[c] = heart ? 0.35f + 0.65f * (look.flame[c] * 0.35f + 0.65f) : look.flame[c];   // DESIGN
			r.rgba[3] = BRIGHT[i] * 0.9f;   // DESIGN
			if (i > 0) Strip(before, r, false, hot);
			before = r;
		}
	}
}

} // namespace KT1::FxFields
