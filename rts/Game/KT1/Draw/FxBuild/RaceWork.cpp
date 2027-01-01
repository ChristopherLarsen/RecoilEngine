/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: RaceWork.h. The reclaim looks keep no state: a mote's place follows from its number and the time.

#include "Game/KT1/Draw/FxBuild/RaceWork.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/FxBuild/BuildBeamsLogic.h"

namespace KT1::FxBuild {
namespace {

using Core::Fx::Faction;
namespace Shape = BeamShape;

struct Ink { float r, g, b, a; };
constexpr float TURN = 6.2831853f;            // DESIGN: a full turn

Vec3 Mix(const Vec3& a, const Vec3& b, float k) { return {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k}; }
Vec3 Plus(const Vec3& a, const Vec3& d, float k) { return {a.x + d.x * k, a.y + d.y * k, a.z + d.z * k}; }
float Length(const Vec3& a, const Vec3& b) { return std::hypot(b.x - a.x, b.y - a.y, b.z - a.z); }

void Put(std::vector<ReclaimVertex>& out, const Vec3& p, const Ink& c) { out.push_back({{p.x, p.y, p.z}, {c.r, c.g, c.b, c.a}}); }

// a number in 0..1 of a mote, its round and which number
float Chance(int32_t builder, int32_t mote, int32_t round, int32_t salt) {
	uint32_t h = static_cast<uint32_t>(builder) * 1597334677u ^ static_cast<uint32_t>(mote) * 3812015801u ^ static_cast<uint32_t>(round) * 2798796415u ^ static_cast<uint32_t>(salt) * 1663821211u;   // DESIGN: odd multipliers
	h = (h ^ (h >> 15)) * 2246822519u;        // DESIGN
	h = (h ^ (h >> 13)) * 3266489917u;        // DESIGN
	return static_cast<float>((h ^ (h >> 16)) >> 8) / 16777216.0f;   // DESIGN: 24 bits
}

Vec3 Across(const Vec3& a, const Vec3& b, const Vec3& eye) {
	const Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z}, e{eye.x - a.x, eye.y - a.y, eye.z - a.z};
	const Vec3 s{d.y * e.z - d.z * e.y, d.z * e.x - d.x * e.z, d.x * e.y - d.y * e.x};
	const float n = std::hypot(s.x, s.y, s.z);
	return n > 1e-4f ? Vec3{s.x / n, s.y / n, s.z / n} : Vec3{};   // DESIGN: end on, no width
}

struct Cut { Vec3 at, side; float width; Ink ink; };

// a band that is brightest in its middle and gone at its edges
void Band(std::vector<ReclaimVertex>& out, const Cut& a, const Cut& b) {
	const Ink ea{a.ink.r, a.ink.g, a.ink.b, 0.0f}, eb{b.ink.r, b.ink.g, b.ink.b, 0.0f};
	for (const float way : {-1.0f, 1.0f}) {
		const Vec3 oa = Plus(a.at, a.side, way * a.width), ob = Plus(b.at, b.side, way * b.width);
		Put(out, a.at, a.ink), Put(out, oa, ea), Put(out, ob, eb);
		Put(out, a.at, a.ink), Put(out, ob, eb), Put(out, b.at, b.ink);
	}
}

void Straight(std::vector<ReclaimVertex>& out, const Vec3& a, const Vec3& b, const Vec3& eye, float w0, float w1, const Ink& ink) {
	const Vec3 side = Across(a, b, eye);
	Band(out, {a, side, w0, ink}, {b, side, w1, ink});
}

// a soft round spot facing the viewer
void Disc(std::vector<ReclaimVertex>& out, const Vec3& at, float radius, const WorkView& v, const Ink& ink) {
	constexpr int32_t SIDES = 8;              // DESIGN
	const Ink rim{ink.r, ink.g, ink.b, 0.0f};
	const auto point = [&](int32_t i) {
		const float a = TURN * static_cast<float>(i) / static_cast<float>(SIDES);
		return Plus(Plus(at, v.right, std::cos(a) * radius), v.up, std::sin(a) * radius);
	};
	for (int32_t i = 0; i < SIDES; ++i) Put(out, at, ink), Put(out, point(i), rim), Put(out, point(i + 1), rim);
}

void Glow(BeamsState& s, const Vec3& at, float half, const float (&rgb)[3], float alpha) {
	KT1::FxDraw::AddBeam(s.beams, at, at, half, {rgb[0], rgb[1], rgb[2], alpha}, 0.0f, Shape::SPRITE_GLOW, 0.0f, Shape::FORM_SPRITE);
}

Vec3 Bend(const Vec3& a, const Vec3& mid, const Vec3& b, float t) { return Mix(Mix(a, mid, t), Mix(mid, b, t), t); }

// three soft streams that leave the target wide and reach the nozzle thin, with lumps that run along them
void Melt(BeamsState& s, const RaceReclaim& c, const ReclaimPair& w, const float (&rgb)[3], float detail, const WorkView& v, RaceWorkDraw& out) {
	const int32_t streams = w.slot > 0 || detail < c.few_below ? 1 : std::max(1, c.streams);
	const int32_t parts = detail < c.few_below ? std::max(2, c.parts / 2) : std::max(2, c.parts);   // DESIGN
	const float way = Length(w.target, w.nozzle), top = w.height * std::clamp(w.left, 0.25f, 1.0f);   // DESIGN: never flat on the ground
	for (int32_t i = 0; i < streams; ++i) {
		const float k = streams > 1 ? static_cast<float>(i) / static_cast<float>(streams - 1) * 2.0f - 1.0f : 0.0f;   // DESIGN
		const float turn = TURN * Chance(w.builder, i, w.slot, 1) + v.now * 0.35f;            // DESIGN: the start wanders slowly
		const Vec3 from{w.target.x + std::cos(turn) * 0.45f * w.targetRadius, w.base + top * (0.55f + 0.15f * k), w.target.z + std::sin(turn) * 0.45f * w.targetRadius};   // DESIGN
		Vec3 mid = Mix(from, w.nozzle, 0.5f);   // DESIGN
		mid.x += -(w.nozzle.z - from.z) * 0.22f * k;                                         // DESIGN: the outer ones bow out
		mid.z += (w.nozzle.x - from.x) * 0.22f * k;   // DESIGN
		mid.y += way * (0.16f - 0.08f * std::abs(k));                                        // DESIGN: and all sag upward a little
		Cut last{};
		for (int32_t n = 0; n <= parts; ++n) {
			const float t = static_cast<float>(n) / static_cast<float>(parts);
			Cut cut;
			cut.at = Bend(from, mid, w.nozzle, t);
			cut.side = Across(cut.at, Bend(from, mid, w.nozzle, std::min(1.0f, t + 0.02f)), v.eye);   // DESIGN
			if (n == parts) cut.side = last.side;
			const float lump = std::sin(t * 17.0f - v.now * 11.0f + static_cast<float>(i) * 2.1f);      // DESIGN: runs to the nozzle
			cut.width = (c.width_far + (c.width_near - c.width_far) * std::sqrt(t)) * (1.0f + 0.28f * lump);   // DESIGN
			const float hot = 0.35f * t + 0.12f * (lump + 1.0f);                                        // DESIGN: whiter toward the nozzle
			cut.ink = {rgb[0] + (1.0f - rgb[0]) * hot, rgb[1] + (1.0f - rgb[1]) * hot, rgb[2] + (1.0f - rgb[2]) * hot, 0.80f * std::min(1.0f, 5.0f * t)};   // DESIGN
			if (n > 0) {
				Cut wideA = last, wideB = cut;                                                          // the colour lies over the ground, the heat adds
				wideA.width *= 1.9f, wideB.width *= 1.9f;   // DESIGN
				wideA.ink = {rgb[0], rgb[1], rgb[2], last.ink.a * 0.6f}, wideB.ink = {rgb[0], rgb[1], rgb[2], cut.ink.a * 0.6f};   // DESIGN
				Band(out.veil, wideA, wideB);
				Band(out.light, last, cut);
			}
			last = cut;
		}
		Glow(s, from, c.width_far * 2.6f, rgb, 0.5f);   // DESIGN
	}
	if (w.slot == 0) Glow(s, {w.target.x, w.base + top * 0.5f, w.target.z}, std::min(0.9f * w.targetRadius, c.glow_max), rgb, 0.30f + 0.08f * std::sin(v.now * 3.0f));   // DESIGN: the target glows as it melts
	Glow(s, w.nozzle, c.nozzle_glow, rgb, 0.9f);   // DESIGN
	++out.melts;
}

// fine light that leaves the edge where the target is eaten and arcs to the nozzle
void Dissolve(BeamsState& s, const RaceReclaim& c, const ReclaimPair& w, const float (&rgb)[3], float detail, const WorkView& v, RaceWorkDraw& out) {
	const float share = w.slot > 0 ? 0.35f : 1.0f;                                         // DESIGN: a builder's other nozzles
	const int32_t motes = std::max(c.motes_min, static_cast<int32_t>(static_cast<float>(c.motes) * detail * share));
	const float way = Length(w.target, w.nozzle), edge = w.base + w.height * std::clamp(w.left, c.left_min, 1.0f);
	for (int32_t i = 0; i < motes; ++i) {
		const float life = c.life[0] + (c.life[1] - c.life[0]) * Chance(w.builder, i, w.slot, 2);   // DESIGN
		const float at = v.now / life + Chance(w.builder, i, w.slot, 3);   // DESIGN
		const int32_t round = static_cast<int32_t>(std::floor(at));
		const float t = at - static_cast<float>(round), e = t * t * (3.0f - 2.0f * t);      // DESIGN: eases out and in
		const float a = TURN * Chance(w.builder, i, round, 4), r = 0.75f * w.targetRadius * std::sqrt(Chance(w.builder, i, round, 5));   // DESIGN
		const Vec3 from{w.target.x + std::cos(a) * r, edge, w.target.z + std::sin(a) * r};
		Vec3 mid = Mix(from, w.nozzle, 0.45f);   // DESIGN
		mid.y += way * (0.22f + 0.16f * Chance(w.builder, i, round, 6));                       // DESIGN: the arc's height
		mid.x += (Chance(w.builder, i, round, 7) - 0.5f) * 0.25f * way;   // DESIGN
		mid.z += (Chance(w.builder, i, round, 8) - 0.5f) * 0.25f * way;   // DESIGN
		const Vec3 here = Bend(from, mid, w.nozzle, e), was = Bend(from, mid, w.nozzle, std::max(0.0f, e - 0.022f));   // DESIGN: its tail
		const float pale = 0.05f + 0.45f * Chance(w.builder, i, round, 9), bright = std::min(1.0f, t * 8.0f);   // DESIGN
		KT1::FxDraw::AddBeam(s.beams, was, here, c.mote_size * (0.55f + 0.75f * Chance(w.builder, i, round, 10)),   // DESIGN
			{rgb[0] + (1.0f - rgb[0]) * pale, rgb[1] + (1.0f - rgb[1]) * pale, rgb[2] + (1.0f - rgb[2]) * pale, bright}, 0.0f, 0.0f,
			static_cast<float>(i % Shape::CELLS) / static_cast<float>(Shape::CELLS), Shape::FORM_TEX_SPARK);
	}
	// the light over the edge; on a wreck the model shader draws the edge itself
	if (w.slot == 0) Glow(s, {w.target.x, edge, w.target.z}, std::min(0.8f * w.targetRadius, c.glow_max), rgb, 0.34f + 0.06f * std::sin(v.now * 5.0f));   // DESIGN
	Glow(s, w.nozzle, c.nozzle_glow, rgb, 0.85f);   // DESIGN
	++out.dissolves;
}

} // namespace

float WorkDetail(const CrowdLook& look, float distance, int32_t workers, bool limiting) {
	const float span = std::max(1.0f, look.far_out - look.near_by);
	float detail = 1.0f - (1.0f - look.least) * std::clamp((distance - look.near_by) / span, 0.0f, 1.0f);
	if (workers > look.workers) detail *= static_cast<float>(look.workers) / static_cast<float>(workers);
	if (limiting) detail *= look.limited;
	return std::max(detail, look.floor);
}

void Cutting(BeamsState& s, const BeamsConfig& c, const BuilderIn& b, Zap& zap, const Vec3& at, const CutCrowd& crowd, float now) {
	const CutLook& look = c.cut;
	const float detail = WorkDetail(c.crowd, std::sqrt(std::max(b.dist, 0.0f)), crowd.workers, crowd.limiting);
	bool first = true;
	ForEachSource(*b.work, [&](const Vec3& from) {
		s.cuts.push_back({from, at, b.builder, b.faction, first});
		s.stats.beams++;
		first = false;
	});
	const float(&rgb)[3] = look.rgb[static_cast<int>(b.faction)];
	if (now - zap.sparked >= look.every / detail) {
		zap.sparked = now;
		s.random.SeedFrom(static_cast<uint32_t>(b.builder), 0x6b747563u, static_cast<uint32_t>(now * 1000.0f));   // DESIGN: of its builder and millisecond
		const float red = look.red * s.random.Unit();
		const size_t before = s.sparks.size();
		ThrowSparks(s, c.weld, at, now, look.bits, look.bit_size, {rgb[0] + (1.0f - rgb[0]) * red, rgb[1] * (1.0f - red), rgb[2] * (1.0f - red)});
		for (size_t i = before; i < s.sparks.size(); ++i) {
			s.sparks[i].life = look.bit_life * (0.6f + 0.4f * s.random.Unit());   // DESIGN
			for (float* v : {&s.sparks[i].vel.x, &s.sparks[i].vel.z}) *v *= 0.45f;  // DESIGN: bits fall, sparks fly
		}
		if (s.random.Unit() < look.spark) ThrowSparks(s, c.weld, at, now, 1);
		s.stats.showers[static_cast<int>(b.faction)]++;
	}
	if (now - zap.smoked >= look.smoke_every / detail && static_cast<int32_t>(s.smokes.size()) < look.smoke_max) {
		zap.smoked = now;
		s.random.SeedFrom(static_cast<uint32_t>(b.builder), 0x656b6f6du, static_cast<uint32_t>(now * 1000.0f));   // DESIGN: as above
		const float x = s.random.Signed() * 4.0f, z = s.random.Signed() * 4.0f;   // DESIGN: drift, elmos
		s.smokes.push_back({at, {x, 0.0f, z}, now});
	}
}

void DrawCuts(const BeamsState& s, const BeamsConfig& c, const WorkView& v, RaceWorkDraw& out) {
	const CutLook& look = c.cut;
	for (const Smoke& m : s.smokes) {
		const float t = (v.now - m.born) / std::max(look.smoke_life, 0.01f);   // DESIGN
		if (t < 0.0f || t >= 1.0f) continue;
		const Vec3 at{m.pos.x + m.drift.x * t, m.pos.y + look.smoke_rise * t, m.pos.z + m.drift.z * t};
		Disc(out.veil, at, look.smoke_size[0] + (look.smoke_size[1] - look.smoke_size[0]) * std::sqrt(t), v,
			{look.smoke_rgb[0], look.smoke_rgb[1], look.smoke_rgb[2], look.smoke_alpha * std::min(1.0f, 6.0f * t) * (1.0f - t)});   // DESIGN
	}
	for (const CutNow& cut : s.cuts) {
		const float(&rgb)[3] = look.rgb[static_cast<int>(cut.faction)];
		const float beat = 0.93f + 0.07f * std::sin(v.now * 47.0f + static_cast<float>(cut.builder));     // DESIGN: a slight flicker
		const Ink halo{rgb[0], rgb[1], rgb[2], look.halo_alpha * beat}, core{rgb[0] * 0.65f + 0.35f, rgb[1] * 0.65f + 0.35f, rgb[2] * 0.65f + 0.35f, beat};   // DESIGN
		// wider where it cuts; both bands lie over the ground, so a red beam stays red on green grass
		Straight(out.veil, cut.from, cut.at, v.eye, look.width * 0.7f, look.width, halo);   // DESIGN
		Straight(out.veil, cut.from, cut.at, v.eye, look.core * 0.7f, look.core, core);   // DESIGN
		Straight(out.light, cut.from, cut.at, v.eye, look.width * 1.5f, look.width * 2.1f, {rgb[0], rgb[1], rgb[2], 0.28f * beat});   // DESIGN
		if (cut.first) Disc(out.light, cut.at, look.contact, v, {rgb[0] * 0.85f + 0.15f, rgb[1] * 0.85f + 0.15f, rgb[2] * 0.85f + 0.15f, 0.8f * beat});   // DESIGN
		if (cut.first) Disc(out.light, cut.at, look.contact * 0.35f, v, {1.0f, 1.0f, 1.0f, 0.8f * beat});   // DESIGN: white hot in the middle
		++out.cuts;
	}
}

bool Melts(Faction f) { return f == Faction::Grey || f == Faction::Hadean; }

void DrawReclaims(BeamsState& s, const RaceReclaim& c, const CrowdLook& crowd, std::span<const ReclaimPair> pairs, const WorkView& v, RaceWorkDraw& out) {
	const int32_t workers = static_cast<int32_t>(std::count_if(pairs.begin(), pairs.end(), [](const ReclaimPair& w) { return w.slot == 0 && !w.moving; }));
	for (const ReclaimPair& w : pairs) {
		if (w.moving) continue;
		const float(&rgb)[3] = c.rgb[static_cast<int>(w.faction)];
		const float detail = WorkDetail(crowd, Length(v.eye, w.nozzle), workers, v.limiting);
		if (Melts(w.faction)) Melt(s, c, w, rgb, detail, v, out);
		else Dissolve(s, c, w, rgb, detail, v, out);
	}
}

float EatenLayer(const RaceReclaim& c, Faction f, float left) {
	if (Melts(f) || !(left < 1.0f)) return 0.0f;
	return -((f == Faction::Arachnid ? 3.0f : 1.0f) + std::clamp(left, c.left_min, 1.0f));   // DESIGN: the shader's code
}

} // namespace KT1::FxBuild
