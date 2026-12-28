/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: the stream of matter from a reclaim target to the builder's nozzle (LUA-FREE D15;
// gfx_reclaim_particles.lua Spawn, Place, Update and the quads of its DrawWorld).

#include "Game/KT1/Draw/FxBuild/ReclaimLogic.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace KT1::FxBuild {
namespace {

using Core::Fx::Vec3;

struct Axis { float x = 0.0f, y = 0.0f, z = 0.0f; };

Vec3 Sum(const Vec3& p, const Axis& a, float k, const Axis& b, float j) {
	return {p.x + a.x * k + b.x * j, p.y + a.y * k + b.y * j, p.z + a.z * k + b.z * j};
}

const ReclaimVersion* VersionOf(const ReclaimConfig& c, int32_t version) {
	return (version >= 1 && version <= RECLAIM_VERSIONS) ? &c.versions[version - 1] : nullptr;
}

float Between(KT1::FxDraw::Random& r, const float (&range)[2], float factor) {   // DESIGN: least and most
	return (range[0] + r.Unit() * (range[1] - range[0])) * factor;
}

// dust: a mote on the cone's base, a disc across the path at the target; grey from deep black to light grey
void SpawnCone(ReclaimState& s, const ReclaimConfig& c, const ReclaimVersion& v, const ReclaimPair& w, ReclaimParticle& p) {
	KT1::FxDraw::Random& r = s.random;
	float dx = w.nozzle.x - w.target.x, dy = w.nozzle.y - w.target.y, dz = w.nozzle.z - w.target.z;
	const float len = std::sqrt(dx * dx + dy * dy + dz * dz) + Stream::TINY;
	dx /= len, dy /= len, dz /= len;
	float ax = -dz, az = dx;                                     // two normals of the path
	const float an = std::sqrt(ax * ax + az * az) + Stream::TINY;
	ax /= an, az /= an;
	const float ay = 0.0f;
	const float bx = dy * az - dz * ay, by = dz * ax - dx * az, bz = dx * ay - dy * ax;
	const float far = w.targetRadius * v.cloud * c.spread * std::sqrt(r.Unit());
	const float angle = r.Unit() * Stream::TURN;
	const float depth = (r.Unit() - 0.5f) * w.targetRadius * Stream::CONE_DEPTH * c.spread;   // DESIGN: either way
	const float ca = std::cos(angle) * far, sa = std::sin(angle) * far;
	p.from = {w.target.x + ax * ca + bx * sa + dx * depth,
		w.target.y + w.targetRadius * Stream::CONE_LIFT + ay * ca + by * sa + dy * depth,
		w.target.z + az * ca + bz * sa + dz * depth};
	p.life = Between(r, v.life, 1.0f / c.speed);
	p.size = Between(r, v.size, c.size);
	p.rot = r.Unit() * Stream::TURN;
	p.rotSpeed = (r.Unit() - 0.5f) * Stream::TUMBLE;   // DESIGN: either way
	const float grey = Stream::GREY_LOW + Stream::GREY_SPAN * std::pow(r.Unit(), Stream::GREY_BIAS);
	p.rgb[0] = p.rgb[1] = grey;
	p.rgb[2] = grey * Stream::GREY_BLUE;   // DESIGN: the blue channel
}

// debris and vortex: a point in a squashed ball on and around the target, never far below it
void SpawnBall(ReclaimState& s, const ReclaimConfig& c, const ReclaimVersion& v, const ReclaimPair& w, ReclaimParticle& p) {
	KT1::FxDraw::Random& r = s.random;
	const float far = w.targetRadius * v.cloud * c.spread * (Stream::BALL_INNER + Stream::BALL_OUTER * std::sqrt(r.Unit()));
	const float a = r.Unit() * Stream::TURN;
	const float b = (r.Unit() - Stream::BALL_TILT) * Stream::TURN * 0.25f;   // DESIGN: a quarter turn of elevation
	const float ox = std::cos(a) * std::cos(b) * far;
	const float oy = std::sin(b) * far * Stream::BALL_SQUASH + w.targetRadius * Stream::BALL_LIFT;
	const float oz = std::sin(a) * std::cos(b) * far;
	p.from = {w.target.x + ox, std::max(w.target.y - w.targetRadius * Stream::BALL_FLOOR, w.target.y + oy), w.target.z + oz};
	p.life = Between(r, v.life, 1.0f / c.speed);
	p.size = Between(r, v.size, c.size);
	p.rot = r.Unit() * Stream::TURN;
	p.rotSpeed = (r.Unit() - 0.5f) * Stream::TUMBLE;   // DESIGN: either way
	p.phase = r.Unit() * Stream::TURN;
	p.side = r.Signed() * 0.5f * 2.0f;   // DESIGN: -1 .. 1
	p.lift = r.Unit();
	const bool ember = r.Unit() < v.ember;
	const float* colour = c.ember_colour;
	if (!ember) {
		constexpr int32_t SHADES = static_cast<int32_t>(std::size(decltype(c.palette){}));
		colour = c.palette[std::min(static_cast<int32_t>(r.Unit() * static_cast<float>(SHADES)), SHADES - 1)];
	}
	const float shade = Stream::SHADE_LOW + r.Unit() * Stream::SHADE_SPAN;
	for (int i = 0; i < 3; i++) p.rgb[i] = colour[i] * shade;   // DESIGN: red, green, blue
	p.aspect = v.chunk ? Stream::ASPECT_LOW + r.Unit() * Stream::ASPECT_SPAN : 1.0f;
}

void Spawn(ReclaimState& s, const ReclaimConfig& c, const ReclaimVersion& v, const ReclaimPair& w) {
	if (static_cast<int32_t>(s.particles.size()) >= c.max_total) return;
	ReclaimParticle p;
	p.builder = w.builder;
	p.slot = w.slot;
	s.random.SeedFrom(static_cast<uint32_t>(w.builder), s.stats.spawned);
	if (v.cone) SpawnCone(s, c, v, w, p);
	else SpawnBall(s, c, v, w, p);
	s.particles.push_back(p);
	s.stats.spawned++;
}

bool SameNozzle(const auto& a, const auto& b) {
	return a.builder == b.builder && a.slot == b.slot;
}

const Nozzle* NozzleOf(const ReclaimMemory& memory, const ReclaimParticle& p) {
	for (const Nozzle& n : memory.nozzles)
		if (SameNozzle(n, p)) return &n;
	return nullptr;
}

void KeepNozzle(ReclaimMemory& memory, const ReclaimPair& w) {
	for (Nozzle& n : memory.nozzles)
		if (SameNozzle(n, w)) {
			n.pos = w.nozzle;
			return;
		}
	memory.nozzles.push_back({w.builder, w.nozzle, w.slot});
}

void Emit(ReclaimState& s, const ReclaimConfig& c, const ReclaimVersion& v, std::span<const ReclaimPair> live, float delta,
	ReclaimMemory& memory) {
	for (const ReclaimPair& w : live) {
		KeepNozzle(memory, w);
		auto e = std::find_if(s.emitters.begin(), s.emitters.end(),
			[&w](const ReclaimEmitter& x) { return SameNozzle(x, w); });
		if (e == s.emitters.end()) {
			s.emitters.push_back({w.builder, 0.0f, w.slot});
			e = s.emitters.end() - 1;
		}
		e->carry = w.moving ? 0.0f : e->carry + v.rate * delta;     // no reclaim, and no stream, while moving
		while (e->carry >= 1.0f) {
			e->carry -= 1.0f;
			Spawn(s, c, v, w);
		}
	}
	std::erase_if(s.emitters, [&live](const ReclaimEmitter& e) {
		return std::none_of(live.begin(), live.end(), [&e](const ReclaimPair& w) { return SameNozzle(w, e); });
	});
}

struct Quads {
	std::vector<ReclaimVertex>& out;
	float rgba[4];
	void Put(const Vec3& p) { out.push_back({{p.x, p.y, p.z}, {rgba[0], rgba[1], rgba[2], rgba[3]}}); }   // DESIGN: rgba
	// a quad's corners in order, as two triangles
	void Quad(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) { Put(a), Put(b), Put(c), Put(a), Put(c), Put(d); }
};

// the particle's quad axes: right and up turned by `c`, `s`, scaled to the half width and half height
void Axes(const Vec3& right, const Vec3& up, float c, float s, float width, float height, Axis& a, Axis& b) {
	a = {(right.x * c + up.x * s) * width, (right.y * c + up.y * s) * width, (right.z * c + up.z * s) * width};
	b = {(up.x * c - right.x * s) * height, (up.y * c - right.y * s) * height, (up.z * c - right.z * s) * height};
}

void Flake(Quads& q, const Vec3& at, const Axis& a, const Axis& b) {
	Vec3 corner[4];   // DESIGN: a quad
	for (size_t i = 0; i < std::size(corner); i++) corner[i] = Sum(at, a, Stream::CHUNK_A[i], b, Stream::CHUNK_B[i]);
	q.Quad(corner[0], corner[1], corner[2], corner[3]);   // DESIGN: its four corners
}

// a mote: an ellipse, as three quads
void Mote(Quads& q, const Vec3& at, const Axis& a, const Axis& b) {
	const float k = Stream::DIAGONAL;
	const Axis c1{(a.x + b.x) * k, (a.y + b.y) * k, (a.z + b.z) * k};
	const Axis c2{(a.x - b.x) * k, (a.y - b.y) * k, (a.z - b.z) * k};
	const Vec3 west = Sum(at, a, -1.0f, b, 0.0f), east = Sum(at, a, 1.0f, b, 0.0f);
	const Vec3 south = Sum(at, a, 0.0f, b, -1.0f), north = Sum(at, a, 0.0f, b, 1.0f);
	const Vec3 southWest = Sum(at, c1, -1.0f, b, 0.0f), northEast = Sum(at, c1, 1.0f, b, 0.0f);
	const Vec3 southEast = Sum(at, c2, 1.0f, b, 0.0f), northWest = Sum(at, c2, -1.0f, b, 0.0f);
	q.Quad(west, southWest, south, southEast);
	q.Quad(southEast, east, northEast, north);
	q.Quad(west, southEast, north, northWest);
}

void Draw(Quads& q, const ReclaimConfig& c, const ReclaimVersion& v, const ReclaimParticle& p, const Vec3& nozzle,
	const Vec3& right, const Vec3& up) {
	float share = 0.0f;
	const Vec3 at = PlaceParticle(v, p, nozzle, p.t, share);
	// fade in at the start, shrink to nothing at the end (absorbed at the nozzle)
	const float alpha = v.alpha * std::min(1.0f, share / Stream::FADE_IN);
	const float size = p.size * std::min(1.0f, (1.0f - share) / Stream::SHRINK);
	if (!(size > Stream::SIZE_FLOOR)) return;
	q.rgba[0] = p.rgb[0], q.rgba[1] = p.rgb[1];
	q.rgba[2] = p.rgb[2], q.rgba[3] = alpha;   // DESIGN: blue and alpha
	Axis a, b;
	if (v.chunk) {
		Axes(right, up, std::cos(p.rot), std::sin(p.rot), size, size * p.aspect, a, b);
		Flake(q, at, a, b);
		return;
	}
	float ahead = 0.0f;
	const Vec3 next = PlaceParticle(v, p, nozzle, std::min(p.t + Stream::AHEAD_S, p.life), ahead);
	const float mx = next.x - at.x, my = next.y - at.y, mz = next.z - at.z;
	const float across = mx * right.x + my * right.y + mz * right.z, rise = mx * up.x + my * up.y + mz * up.z;
	const float len = std::sqrt(across * across + rise * rise);     // the motion on screen
	const bool moves = len > Stream::TINY;
	Axes(right, up, moves ? across / len : 1.0f, moves ? rise / len : 0.0f, size * c.stretch, size, a, b);
	Mote(q, at, a, b);
}

} // namespace

// between the spawn point and the nozzle: slow start, fast arrival, a bow to the side and up, and the vortex's turn
Vec3 PlaceParticle(const ReclaimVersion& v, const ReclaimParticle& p, const Vec3& nozzle, float t, float& share) {
	const float u = p.life > 0.0f ? t / p.life : 1.0f;
	share = u;
	const float s = std::pow(std::max(u, 0.0f), v.pull);
	const float dx = nozzle.x - p.from.x, dy = nozzle.y - p.from.y, dz = nozzle.z - p.from.z;
	const float len = std::sqrt(dx * dx + dy * dy + dz * dz) + Stream::TINY;
	const float px = -dz / len, pz = dx / len;                  // horizontal normal to the path
	const float bow = Stream::BOW * s * (1.0f - s) * len * v.bend;
	Vec3 out{p.from.x + dx * s + px * bow * p.side,
		p.from.y + dy * s + bow * (Stream::BOW_UP + Stream::BOW_UP_SPAN * p.lift), p.from.z + dz * s + pz * bow * p.side};
	if (v.spin > 0.0f) {                                         // a turning offset round the axis, closing in
		const float ux = dx / len, uy = dy / len, uz = dz / len;
		const float ax = px, ay = 0.0f, az = pz;
		const float bx = uy * az - uz * ay, by = uz * ax - ux * az, bz = ux * ay - uy * ax;
		const float angle = p.phase + v.spin * Stream::TURN * s * (1.0f + s);
		const float radius = (1.0f - s) * (Stream::VORTEX_RADIUS + Stream::VORTEX_RADIUS_SPAN * p.lift);
		const float c = std::cos(angle) * radius, n = std::sin(angle) * radius;
		out = {out.x + ax * c + bx * n, out.y + ay * c + by * n, out.z + az * c + bz * n};
	}
	return out;
}

void InitReclaim(ReclaimState& s, const ReclaimConfig& c) {
	const size_t most = static_cast<size_t>(std::max(c.max_total, 0));
	s.particles.clear();
	s.particles.reserve(most);
	s.emitters.clear();
	s.vertices.clear();
	s.vertices.reserve(most * Stream::MOTE_VERTICES);
	s.random.Seed(1);
	s.stats = {};
}

void StepReclaim(ReclaimState& s, const ReclaimConfig& c, int32_t version, std::span<const ReclaimPair> pairs, float delta,
	ReclaimMemory& memory) {
	const ReclaimVersion* v = VersionOf(c, version);
	if (v == nullptr) {
		s.particles.clear();
		s.emitters.clear();
		s.vertices.clear();
		memory.nozzles.clear();
		s.stats.parts = s.stats.emitters = 0;
		return;
	}
	const float dt = std::clamp(delta, 0.0f, c.step_max);
	const size_t emitting = std::min(pairs.size(), static_cast<size_t>(std::max(c.max_emitters, 0)));
	Emit(s, c, *v, pairs.first(emitting), dt, memory);
	// age; a particle whose builder stopped keeps flying to the last known nozzle
	std::erase_if(s.particles, [&](ReclaimParticle& p) {
		p.t += dt;
		p.rot += p.rotSpeed * dt;
		return !(p.t < p.life && NozzleOf(memory, p) != nullptr);
	});
	std::erase_if(memory.nozzles, [&](const Nozzle& n) {     // a nozzle nothing flies to and nothing emits from
		const auto mine = [&n](const auto& x) { return SameNozzle(x, n); };
		return std::none_of(s.particles.begin(), s.particles.end(), mine) && std::none_of(s.emitters.begin(), s.emitters.end(), mine);
	});
	s.stats.parts = static_cast<uint32_t>(s.particles.size());
	s.stats.emitters = static_cast<uint32_t>(pairs.size());
}

void StepReclaim(ReclaimState& s, const ReclaimConfig& c, int32_t version, std::span<const ReclaimPair> pairs, float delta) {
	ReclaimMemory memory;
	StepReclaim(s, c, version, pairs, delta, memory);
}

void BuildVertices(ReclaimState& s, const ReclaimConfig& c, int32_t version, const ReclaimMemory& memory, const Vec3& right,
	const Vec3& up) {
	s.vertices.clear();
	const ReclaimVersion* v = VersionOf(c, version);
	if (v == nullptr) return;
	Quads q{s.vertices, {}};
	for (const ReclaimParticle& p : s.particles)
		if (const Nozzle* n = NozzleOf(memory, p)) Draw(q, c, *v, p, n->pos, right, up);
}

void BuildVertices(ReclaimState& s, const ReclaimConfig& c, int32_t version, std::span<const ReclaimPair> pairs,
	const Vec3& cameraRight, const Vec3& cameraUp) {
	ReclaimMemory memory;
	for (const ReclaimPair& w : pairs) KeepNozzle(memory, w);
	BuildVertices(s, c, version, memory, cameraRight, cameraUp);
}

void VortexLines(const ReclaimConfig& c, int32_t version, std::span<const ReclaimPair> pairs,
	std::vector<ReclaimVertex>& lines) {
	lines.clear();
	const ReclaimVersion* v = VersionOf(c, version);
	if (v == nullptr || !(v->spin > 0.0f)) return;
	const size_t n = std::min(pairs.size(), static_cast<size_t>(std::max(c.max_emitters, 0)));
	const float* rgb = Stream::RIBBON_RGB;
	for (const ReclaimPair& w : pairs.first(n)) {
		if (w.moving) continue;   // Same capped pairs and movement gate as Emit. Existing particles still fly.
		lines.push_back({{w.target.x, w.target.y + w.targetRadius * Stream::CONE_LIFT, w.target.z},
			{rgb[0], rgb[1], rgb[2], Stream::RIBBON_ALPHA_FAR}});   // DESIGN: rgb
		lines.push_back({{w.nozzle.x, w.nozzle.y, w.nozzle.z},
			{rgb[0], rgb[1], rgb[2], Stream::RIBBON_ALPHA_NEAR}});   // DESIGN: rgb
	}
}

} // namespace KT1::FxBuild
