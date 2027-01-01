/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 StrategicFx: CarrierFlames.h.

#include "Game/KT1/Draw/FxFields/CarrierFlames.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KT1::FxFields {

using Core::Fx::Vec3;

namespace {
CarrierLook RaceLook(Core::Fx::Faction faction) {
	switch (faction) {
		case Core::Fx::Faction::Arachnid: return {{1.0f, 0.62f, 0.16f}, 10.0f, 0.35f};
		case Core::Fx::Faction::Grey: return {{0.24f, 0.95f, 0.85f}, 12.0f, 0.2f};
		case Core::Fx::Faction::Hadean: return {{1.0f, 0.38f, 0.08f}, 10.0f, 1.0f};
		default: return {{0.42f, 0.70f, 1.0f}, 11.0f, 0.3f};
	}
}
} // namespace

CarrierLook CarrierLookOf(Core::Fx::Faction faction, const std::string& colour) {
	CarrierLook look = RaceLook(faction);
	float own[3];
	if (!colour.empty() && std::sscanf(colour.c_str(), "%f,%f,%f", &own[0], &own[1], &own[2]) == 3)
		for (int i = 0; i < 3; ++i) look.flame[i] = std::clamp(own[i], 0.0f, 1.0f);
	return look;
}

void SoftDisc(const Vec3& at, float radius, const float (&rgb)[3], float alpha, const Vec3& eye, PlumeMesh& hot) {
	constexpr int SIDES = 18;
	constexpr float TAU = 6.28318530717958647692f, INNER = 0.4f, FALL = 0.35f;
	const Vec3 d{eye.x - at.x, eye.y - at.y, eye.z - at.z};
	const float n = std::hypot(d.x, d.y, d.z);
	if (n < 1e-3f || alpha <= 0.0f || radius <= 0.0f) return;
	const Vec3 k{d.x / n, d.y / n, d.z / n};
	const float flat = std::hypot(k.x, k.z);
	const Vec3 a = flat > 1e-3f ? Vec3{k.z / flat, 0.0f, -k.x / flat} : Vec3{1.0f, 0.0f, 0.0f};
	const Vec3 b{k.y * a.z - k.z * a.y, k.z * a.x - k.x * a.z, k.x * a.y - k.y * a.x};
	const auto vertex = [&](float turn, float r, float strength) {
		const float u = std::cos(turn) * r * radius, v = std::sin(turn) * r * radius;
		return PlumeVertex{{at.x + a.x * u + b.x * v, at.y + a.y * u + b.y * v, at.z + a.z * u + b.z * v}, {rgb[0], rgb[1], rgb[2], alpha * strength}};
	};
	for (int i = 0; i < SIDES; ++i) {
		const float t0 = TAU * static_cast<float>(i) / SIDES, t1 = TAU * static_cast<float>(i + 1) / SIDES;
		const PlumeVertex p = vertex(t0, INNER, FALL), q = vertex(t1, INNER, FALL), r = vertex(t0, 1.0f, 0.0f), s = vertex(t1, 1.0f, 0.0f);
		for (const PlumeVertex& v: {vertex(t0, 0.0f, 1.0f), p, q, p, r, q, q, r, s}) hot.push_back(v);
	}
}

void CarrierFlame(const Nozzle& nozzle, float width, float thrust, float groundY, float now, const Vec3& eye, const CarrierLook& look, PlumeMesh& hot) {
	if (thrust <= 0.01f || width <= 0.0f) return;
	const float full = width * look.length * (0.3f + 0.7f * thrust);
	// along its way to the ground; a level flame never meets it
	const float room = nozzle.way.y < -0.05f ? std::max(0.0f, (nozzle.at.y - groundY) / -nozzle.way.y) : full;
	const float length = std::min(full, room + width);
	const Vec3 fly{-nozzle.way.x, -nozzle.way.y, -nozzle.way.z};
	PlumeLook p;
	for (int i = 0; i < 3; ++i) p.flame[i] = look.flame[i];
	p.flameLength = length;
	p.flameWidth = width * (0.75f + 0.25f * thrust);
	const float place = now + 0.013f * (nozzle.at.x + nozzle.at.z);   // each engine flickers by itself
	PlumeFlame(nozzle.at, fly, place, eye, p, hot);
	// the soft light round it: the same flame, wider, longer and dim
	for (int i = 0; i < 3; ++i) p.flame[i] = look.flame[i] * 0.28f * thrust;
	p.flameLength = std::min(full * 1.25f, room + width);
	p.flameWidth = width * 2.3f;
	const size_t from = hot.size();
	PlumeFlame(nozzle.at, fly, place, eye, p, hot);
	for (size_t i = from; i < hot.size(); ++i) hot[i].rgba[3] *= 0.45f;
	SoftDisc(nozzle.at, width * 2.6f, look.flame, 0.55f * thrust, eye, hot);
	const float cut = std::clamp(1.0f - room / full, 0.0f, 1.0f);     // the share of the flame that the ground turns aside
	if (cut > 0.0f) {
		const Vec3 foot{nozzle.at.x + nozzle.way.x * room, groundY + 2.0f, nozzle.at.z + nozzle.way.z * room};
		SoftDisc(foot, width * (2.0f + 4.0f * cut), look.flame, 0.5f * thrust * cut, eye, hot);
	}
}

} // namespace KT1::FxFields
