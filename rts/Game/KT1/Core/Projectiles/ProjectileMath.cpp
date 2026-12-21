/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core (LUA-FREE S22): see ProjectileMath.h. The operation order is the Lua's.

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"

namespace KT1::Core::Projectiles {

Arc LowArc(const Trig& trig, float v, float g, const V3& p, const V3& a) {
	Arc r;
	const float dx = a.x - p.x, dz = a.z - p.z;
	const float R = std::sqrt(dx * dx + dz * dz);
	const float disc = trig.pow(v, 4) - g * (g * R * R + 2 * (a.y - p.y) * v * v);   // DESIGN: the Lua formula's constants (v ^ 4)
	if (R < 1 || disc < 0) return r;
	r.ok = true;
	r.theta = trig.atan((v * v - std::sqrt(disc)) / (g * R));
	r.R = R;
	r.hx = dx / R;
	r.hz = dz / R;
	return r;
}

std::optional<float> ArcPitch(const Trig& trig, float v, float g, float d, float dy, bool high) {
	if (!(v > 0)) return std::nullopt;
	if (!(g > 0) || !(d > 1e-4f)) return trig.atan(dy / std::max(d, 1e-4f));   // DESIGN: no gravity or no distance: straight at it
	const float k = d * d * g / (2 * v * v);
	const float disc = d * d - 4 * k * (dy + k);   // DESIGN: of k tan^2 - d tan + (dy + k) = 0
	if (disc < 0) return std::nullopt;
	const float root = std::sqrt(disc);
	return trig.atan((high ? d + root : d - root) / (2 * k));
}

ShellAim AimHighShell(const Trig& trig, const V3& from, const V3& target, const V3& tvel, float v, float reduceDist, float g,
		float tolSteps) {
	constexpr int32_t ROUNDS = 10;   // PARITY:BAL-LEAD
	const auto away = [&from](const V3& p) { return std::sqrt((p.x - from.x) * (p.x - from.x) + (p.z - from.z) * (p.z - from.z)); };
	const float speed = ShortShotSpeed(v, away(target), reduceDist);
	const bool moving = tvel.x != 0 || tvel.y != 0 || tvel.z != 0;
	ShellAim a;
	a.point = target;
	float steps = 0;
	for (int32_t round = 0; ; ++round) {
		const float d = away(a.point);
		const std::optional<float> pitch = ArcPitch(trig, speed, g, d, a.point.y - from.y, true);
		if (!pitch) return a;
		a.pitch = *pitch;
		if (d > 1e-6f) { a.hx = (a.point.x - from.x) / d; a.hz = (a.point.z - from.z) / d; }   // DESIGN: straight overhead keeps the last
		const float flight = d / std::max(speed * trig.cos(a.pitch), 1e-6f);
		if (!moving || round == ROUNDS || (round > 0 && std::fabs(flight - steps) <= tolSteps)) break;
		steps = flight;
		a.point = V3{target.x + tvel.x * steps, target.y + tvel.y * steps, target.z + tvel.z * steps};
	}
	a.ok = true;
	return a;
}

V3 JitterLaunch(const Trig& trig, const V3& v, float pitch, float heading) {
	const float flat = std::sqrt(v.x * v.x + v.z * v.z);
	const float speed = std::sqrt(flat * flat + v.y * v.y);
	if (!(speed > 0)) return v;
	const float hx = flat > 0 ? v.x / flat : 0, hz = flat > 0 ? v.z / flat : 1;   // straight up: any heading will do
	const float c = flat / speed, s = v.y / speed;
	const float forward = trig.cos(heading) * trig.cos(pitch), up = trig.sin(pitch), side = trig.sin(heading) * trig.cos(pitch);
	const float level = forward * c - up * s;   // along the horizontal line of fire
	return V3{speed * (hx * level + hz * side), speed * (forward * s + up * c), speed * (hz * level - hx * side)};
}

V3 Rotate(const Trig& trig, const V3& v, const V3& t, float maxA) {
	const float dot = std::max(-1.0f, std::min(1.0f, v.x * t.x + v.y * t.y + v.z * t.z));
	const float a = trig.acos(dot);
	if (a <= maxA || a < 1e-6f) return t;   // DESIGN: the Lua formula's constant
	V3 side{t.x - v.x * dot, t.y - v.y * dot, t.z - v.z * dot};   // the part of t square to v: the turn stays in their plane
	float n = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
	if (n < 1e-4f) {   // PARITY:BAL-TRACK t straight behind: no plane, so it turns about the vertical
		side = V3{v.z, 0, -v.x};
		n = std::sqrt(side.x * side.x + side.z * side.z);
		if (n < 1e-4f) { side = V3{1, 0, 0}; n = 1; }   // DESIGN: pointing straight up or down, any side will do
	}
	const float c = trig.cos(maxA), s = trig.sin(maxA) / n;
	const V3 r{v.x * c + side.x * s, v.y * c + side.y * s, v.z * c + side.z * s};
	n = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
	return V3{r.x / n, r.y / n, r.z / n};
}

float TurnKeep(const Trig& trig, const V3& a, const V3& b, int32_t stepsPerTick) {
	const float dot = std::max(-1.0f, std::min(1.0f, a.x * b.x + a.y * b.y + a.z * b.z));
	const float ticks = static_cast<float>(std::max(stepsPerTick, 1));
	const float tickAngle = trig.acos(dot) * ticks;
	if (tickAngle < 1e-3f) return 1;   // DESIGN: below what acos of a float can tell from straight on
	if (tickAngle >= trig.pi / 2) return 0;   // DESIGN: a quarter turn, as cos stays above 0
	return trig.pow(trig.cos(tickAngle), 1 / ticks);
}

V3 LevelIfBehind(const V3& dir, const V3& u) {
	if (dir.x * u.x + dir.y * u.y + dir.z * u.z >= 0) return u;
	const float h = std::sqrt(u.x * u.x + u.z * u.z);
	return h > 1e-4f ? V3{u.x / h, 0, u.z / h} : dir;   // DESIGN: straight above or below and behind: it holds its course
}

V3 FlattenUnderSurface(const V3& dir, float y, float mu) {
	if (!(dir.y > 0) || !(y < 0) || !(mu > 0)) return dir;
	const float t = -y / mu / dir.y;   // map units along dir to the surface
	if (t >= 1) return dir;
	const V3 r{dir.x, dir.y * t, dir.z};
	const float n = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
	return n > 1e-4f ? V3{r.x / n, r.y / n, r.z / n} : dir;   // DESIGN: too short to have a direction
}

float TorpSpeed(float ticks, float airSpeed, float stop, const std::vector<std::pair<float, float>>& r, float mu,
		int32_t sps, float topSpeed) {
	if (ticks < stop) return airSpeed * (1 - ticks / stop);
	float v = 0;
	if (!r.empty() && ticks >= r.back().first) {
		v = r.back().second;
	} else {
		for (size_t i = 0; i + 1 < r.size(); ++i) {
			if (ticks >= r[i].first && ticks < r[i + 1].first) {
				v = r[i].second + (r[i + 1].second - r[i].second) * (ticks - r[i].first) / (r[i + 1].first - r[i].first);
				break;
			}
		}
	}
	return std::min(v * mu / static_cast<float>(sps), topSpeed);
}

float ZigScale(float zig, float dist) { return (zig > 0 && dist < zig) ? dist / zig : 1; }

bool OnCorridor(float ox, float oz, float tx, float tz, float x, float z, float radius) {
	const float dx = tx - ox, dz = tz - oz;
	const float len = std::sqrt(dx * dx + dz * dz);
	if (len < 1) return false;
	const float t = std::max(0.0f, std::min(1.0f, ((x - ox) * dx + (z - oz) * dz) / (len * len)));
	const float px = ox + dx * t, pz = oz + dz * t;
	const float r = radius + 4;   // DESIGN: the Lua's 4-elmo pad
	return (x - px) * (x - px) + (z - pz) * (z - pz) <= r * r;
}

bool WantCollide(int32_t passes, int32_t pins) { return passes == 0 || pins > 0; }

} // namespace KT1::Core::Projectiles
