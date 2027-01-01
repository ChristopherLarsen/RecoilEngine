/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: SiteSkin.h.

#include "Game/KT1/Draw/FxBuild/SiteSkin.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace KT1::FxBuild {
namespace {

using Core::Fx::Vec3;

constexpr int32_t GRID = 48;              // DESIGN: cells a side of the height map that tells open faces from hidden ones
constexpr int32_t SAMPLES = 4000;         // DESIGN: points thrown on all faces
constexpr int32_t TRIES = 10;             // DESIGN: points looked at for one hit
constexpr float GROUND = 0.25f;           // DESIGN: elmos; lower faces lie in the ground
constexpr float NEAR_SHARE = 0.1f;         // DESIGN: of the target radius; this close to a surface point, in plan, is on the model
constexpr float NONE = std::numeric_limits<float>::lowest();

Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }

Vec3 Turned(const Skin& s, const Vec3& v) {
	return {v.x * s.x.x + v.y * s.y.x + v.z * s.z.x, v.x * s.x.y + v.y * s.y.y + v.z * s.z.y, v.x * s.x.z + v.y * s.y.z + v.z * s.z.z};
}
Vec3 Placed(const Skin& s, const Vec3& v) {
	const Vec3 t = Turned(s, v);
	return {s.origin.x + t.x, s.origin.y + t.y, s.origin.z + t.z};
}

} // namespace

Vec3 PlacedOn(const Skin& skin, const Vec3& inModel) { return Placed(skin, inModel); }

float Rim::At(float y, float bearing) const {
	if (reach.empty() || !(top > 0.0f)) return 0.0f;
	constexpr float TURN = 6.2831853f;        // DESIGN: a full turn
	const int32_t row = std::clamp(static_cast<int32_t>(y / top * static_cast<float>(HIGH)), 0, HIGH - 1);
	float around = bearing / TURN * static_cast<float>(ROUND);
	around -= std::floor(around / static_cast<float>(ROUND)) * static_cast<float>(ROUND);
	const int32_t i = static_cast<int32_t>(around) % ROUND;
	const float k = around - std::floor(around), a = reach[static_cast<size_t>(row) * ROUND + i], b = reach[static_cast<size_t>(row) * ROUND + (i + 1) % ROUND];
	return a + (b - a) * k;
}

Vec3 Rim::Point(float y, float bearing) const {
	const float r = At(y, bearing);
	return {std::sin(bearing) * r, y, std::cos(bearing) * r};
}

Rim MakeRim(std::span<const Vec3> corners) {
	Rim out;
	const size_t faces = corners.size() / 3;
	for (const Vec3& p : corners) {
		out.top = std::max(out.top, p.y);
		out.halfX = std::max(out.halfX, std::abs(p.x));
		out.halfZ = std::max(out.halfZ, std::abs(p.z));
	}
	if (faces == 0 || !(out.top > 0.0f)) return out;
	constexpr float TURN = 6.2831853f;        // DESIGN: a full turn
	constexpr size_t MOST = 48;               // DESIGN: points a side of one face
	constexpr int32_t ROUND = Rim::ROUND;
	out.reach.assign(static_cast<size_t>(Rim::HIGH) * ROUND, 0.0f);
	const float step = std::max(0.5f * out.top / static_cast<float>(Rim::HIGH), 0.25f);   // DESIGN: closer than the cells
	for (size_t i = 0; i < faces; ++i) {
		const Vec3* p = &corners[i * 3];
		const Vec3 a = Minus(p[1], p[0]), b = Minus(p[2], p[0]);
		const float side = std::max({Length(a), Length(b), Length(Minus(p[2], p[1]))});
		const size_t n = std::clamp<size_t>(static_cast<size_t>(side / step) + 1, 1, MOST);
		for (size_t u = 0; u <= n; ++u) {
			for (size_t v = 0; u + v <= n; ++v) {
				const float s = static_cast<float>(u) / static_cast<float>(n), t = static_cast<float>(v) / static_cast<float>(n);
				const Vec3 q{p[0].x + a.x * s + b.x * t, p[0].y + a.y * s + b.y * t, p[0].z + a.z * s + b.z * t};
				if (q.y < 0.0f) continue;
				const int32_t row = std::min(static_cast<int32_t>(q.y / out.top * static_cast<float>(Rim::HIGH)), Rim::HIGH - 1);
				const int32_t at = (static_cast<int32_t>(std::floor(std::atan2(q.x, q.z) / TURN * static_cast<float>(ROUND) + 0.5f)) + ROUND) % ROUND;
				float& r = out.reach[static_cast<size_t>(row) * ROUND + at];
				r = std::max(r, std::hypot(q.x, q.z));
			}
		}
	}
	// a bearing with nothing takes its nearest neighbour's reach, a row with nothing the row below
	for (int32_t row = 0; row < Rim::HIGH; ++row) {
		float* r = &out.reach[static_cast<size_t>(row) * ROUND];
		const std::vector<float> was(r, r + ROUND);
		for (int32_t i = 0; i < ROUND; ++i) {
			for (int32_t d = 1; d <= ROUND / 2 && r[i] <= 0.0f; ++d) r[i] = std::max(was[(i + d) % ROUND], was[(i + ROUND - d) % ROUND]);
			if (r[i] <= 0.0f && row > 0) r[i] = r[i - ROUND];
		}
	}
	return out;
}

std::vector<SkinPoint> MakeSkin(std::span<const Vec3> corners, int32_t most) {
	std::vector<SkinPoint> out;
	const size_t faces = corners.size() / 3;
	std::vector<float> area(faces);
	float total = 0.0f, half = 0.0f;
	for (size_t i = 0; i < faces; ++i) {
		const Vec3* p = &corners[i * 3];
		area[i] = Length(Cross(Minus(p[1], p[0]), Minus(p[2], p[0])));
		total += area[i];
		for (int k = 0; k < 3; ++k) half = std::max({half, std::abs(p[k].x), std::abs(p[k].z)});
	}
	if (most <= 0 || !(total > 0.0f) || !(half > 0.0f)) return out;

	// even steps along the summed area: every face gets its share, a small one by chance
	KT1::FxDraw::Random random(1);
	std::vector<SkinPoint> all;
	all.reserve(SAMPLES);
	std::vector<float> highest(static_cast<size_t>(GRID) * GRID, NONE);
	const float cell = 2.0f * half / static_cast<float>(GRID);
	const auto at = [&](float x, float z) -> float* {
		const int32_t i = static_cast<int32_t>(std::floor((x + half) / cell)), j = static_cast<int32_t>(std::floor((z + half) / cell));
		return i < 0 || j < 0 || i >= GRID || j >= GRID ? nullptr : &highest[static_cast<size_t>(j) * GRID + i];
	};
	// each face over the cells whose middles it covers
	for (size_t i = 0; i < faces; ++i) {
		const Vec3* p = &corners[i * 3];
		const float turn = (p[1].x - p[0].x) * (p[2].z - p[0].z) - (p[2].x - p[0].x) * (p[1].z - p[0].z);
		if (std::abs(turn) < 1e-6f) continue;   // DESIGN: upright
		const auto cellOf = [&](float v) { return std::clamp(static_cast<int32_t>(std::floor((v + half) / cell)), 0, GRID - 1); };
		const auto [x0, x1] = std::minmax({p[0].x, p[1].x, p[2].x});
		const auto [z0, z1] = std::minmax({p[0].z, p[1].z, p[2].z});
		for (int32_t gz = cellOf(z0); gz <= cellOf(z1); ++gz) {
			for (int32_t gx = cellOf(x0); gx <= cellOf(x1); ++gx) {
				const float x = (static_cast<float>(gx) + 0.5f) * cell - half - p[0].x, z = (static_cast<float>(gz) + 0.5f) * cell - half - p[0].z;
				const float u = (x * (p[2].z - p[0].z) - (p[2].x - p[0].x) * z) / turn, v = ((p[1].x - p[0].x) * z - x * (p[1].z - p[0].z)) / turn;
				if (u < 0.0f || v < 0.0f || u + v > 1.0f) continue;
				float& h = highest[static_cast<size_t>(gz) * GRID + gx];
				h = std::max(h, p[0].y + u * (p[1].y - p[0].y) + v * (p[2].y - p[0].y));
			}
		}
	}
	const float step = total / static_cast<float>(SAMPLES);
	float next = step * random.Unit(), sum = 0.0f;
	for (size_t i = 0; i < faces; ++i) {
		sum += area[i];
		if (next >= sum) continue;
		const Vec3* p = &corners[i * 3];
		const Vec3 a = Minus(p[1], p[0]), b = Minus(p[2], p[0]), n = Cross(a, b);
		for (; next < sum; next += step) {
			float u = random.Unit(), v = random.Unit();
			if (u + v > 1.0f) u = 1.0f - u, v = 1.0f - v;
			const Vec3 q{p[0].x + a.x * u + b.x * v, p[0].y + a.y * u + b.y * v, p[0].z + a.z * u + b.z * v};
			all.push_back({q, {n.x / area[i], n.y / area[i], n.z / area[i]}});
			if (float* h = at(q.x, q.z)) *h = std::max(*h, q.y);
		}
	}
	// open: a little way out of the face there is nothing higher
	std::erase_if(all, [&](const SkinPoint& s) {
		if (s.at.y < GROUND || s.out.y < -0.3f) return true;   // DESIGN: no undersides
		const float* h = at(s.at.x + s.out.x * 1.5f * cell, s.at.z + s.out.z * 1.5f * cell);
		return h != nullptr && *h > s.at.y + std::max(0.0f, s.out.y) * cell + 0.3f * cell;   // DESIGN
	});
	const int32_t n = std::min<int32_t>(most, static_cast<int32_t>(all.size()));
	for (int32_t i = 0; i < n; ++i) {
		std::swap(all[i], all[random.Int(i, static_cast<int32_t>(all.size()) - 1)]);
		out.push_back(all[i]);
	}
	return out;
}

Vec3 PickSkin(const Skin& skin, const SkinAsk& ask, KT1::FxDraw::Random& random) {
	const float radius = std::max(ask.radius, 0.1f), high = std::max(ask.top - ask.base, 0.1f);
	const auto plan = [](const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z); };
	const bool over = plan(ask.nozzle, ask.middle) < 0.6f * radius;   // DESIGN: a factory's arm
	Vec3 best = ask.middle;
	float most = NONE;
	for (int32_t i = 0; i < TRIES; ++i) {
		const SkinPoint& s = skin.points[random.Int(0, static_cast<int32_t>(skin.points.size()) - 1)];
		const Vec3 p = Placed(skin, s.at);
		float score = 0.6f * random.Unit();   // DESIGN: all the weights here
		if (p.y > ask.top) score -= 10.0f + (p.y - ask.top) / high;
		else if (p.y < ask.base) score -= 10.0f + (ask.base - p.y) / high;   // under the ground
		else score += 0.8f * (p.y - ask.base) / high;
		const Vec3 way = Minus(ask.nozzle, p);
		if (Dot(Turned(skin, s.out), way) > 0.1f * Length(way)) score += 2.0f;
		if (over) score += 1.5f * std::min(1.0f, plan(ask.nozzle, p) / (0.6f * radius));
		if (ask.last != nullptr) score -= 0.5f * plan(*ask.last, p) / radius + (plan(*ask.last, p) < 0.15f * radius ? 0.6f : 0.0f);
		if (score > most) most = score, best = p;
	}
	best.y = std::min(best.y, std::max(ask.top, ask.base));   // none of them is built yet: where it will stand
	return best;
}

Vec3 OntoSkin(const Skin& skin, const Vec3& raw, float top, float radius) {
	Vec3 best = raw;
	float least = std::numeric_limits<float>::max(), bar = least;
	for (const SkinPoint& s : skin.points) {
		const Vec3 p = Placed(skin, s.at);
		const float plan = std::hypot(p.x - raw.x, p.z - raw.z);
		least = std::min(least, plan);
		const float cost = plan + 0.3f * std::abs(raw.y - p.y) + (p.y > top ? 1000.0f : 0.0f);   // DESIGN
		if (cost < bar) bar = cost, best = p;
	}
	if (least <= NEAR_SHARE * radius) return raw;
	best.y = std::min(best.y, top);
	return best;
}

} // namespace KT1::FxBuild
