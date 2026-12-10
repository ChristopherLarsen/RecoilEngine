/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: long-range shells, tactical missiles and the shots at them (gfx_strategic.lua, gfx_tactical.lua).

#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Game/KT1/Draw/FxCommon/FxLog.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"
#include "Game/KT1/Host/DrawSight.h"

namespace KT1::FxFields {
namespace {

constexpr float MAP_UNIT = 8.0f;             // REQ OUT-0001: elmos per map unit
constexpr float SHELL_POLL_S = 0.1f;         // DESIGN
constexpr float SHELL_TRAIL_S = 1.5f;        // DESIGN: seconds a shell's trail point lasts
constexpr float TAC_TRAIL_S = 0.6f;          // DESIGN
constexpr float SHOT_TRAIL_S = 0.4f;         // DESIGN
constexpr float PEAK_FRACTION = 0.4f;        // DESIGN: peak height / path length (no tactical look in the data)
constexpr float PEAK_CAP = 80.0f * MAP_UNIT; // DESIGN
constexpr float ARC_POWER = 0.7f;            // DESIGN
constexpr float LAUNCH_HEIGHT = 2.0f * MAP_UNIT;    // DESIGN
constexpr float WEAVE = 1.0f * MAP_UNIT, WEAVE_LENGTH = 240.0f;   // DESIGN
constexpr float MID = 3500.0f, FAR = 6000.0f;       // DESIGN: the shot follower's bands
constexpr float PI_F = 3.14159265358979323846f;     // DESIGN
float Length(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

} // namespace

// ---------------------------------------------------------------- long-range shells

void StrategicRule::StepShells(int step) {
	if (shellWeapons.empty()) return;
	const ViewerView who = view->Viewer();
	DrawShots::Readable(who.fullView ? -1 : who.allyTeam, flying);
	const int every = std::max(1, static_cast<int>(std::floor(SHELL_POLL_S / Core::Rate::StepSeconds() + 0.5f)));   // DESIGN: rounded
	const bool poll = step % every == 0;
	for (auto& [id, s]: shells) s.live = false;
	for (const DrawShots::Flying& p: flying) {
		if (!shellWeapons.contains(p.weaponDefId)) continue;
		auto at = shells.find(p.id);
		if (at == shells.end()) {
			if (!poll) continue;
			at = shells.emplace(p.id, Shell{}).first;
			at->second.trailOn = May(StrategicEffect::Trail);
		}
		Shell& s = at->second;
		s.live = true;
		if (poll) {
			int n = 0;
			if (Landing(look, {p.pos.x, p.pos.y, p.pos.z}, {p.vel.x, p.vel.y, p.vel.z}, p.gravity, Core::Rate::StepSeconds(), Ground(), s.land, n)) {
				s.hasLand = true;
				s.landStep = step + n;
			}
		}
		s.last = {p.pos.x, p.pos.y, p.pos.z};
		s.hasLast = true;
		s.trail.push_back({s.last, Time(step)});
	}
	for (auto it = shells.begin(); it != shells.end();) {
		Shell& s = it->second;
		while (!s.trail.empty() && Time(step) - s.trail.front().time > SHELL_TRAIL_S) s.trail.pop_front();
		if (s.live || !poll) {
			++it;
			continue;
		}
		const Vec3 at = s.hasLand ? s.land : s.last;
		if ((s.hasLand || s.hasLast) && SeesPos(at.x, at.z, false)) {
			impacts.push_back({{at.x, view->GroundHeight(at.x, at.z), at.z}, now, May(StrategicEffect::Ring), May(StrategicEffect::Crater),
				May(StrategicEffect::Shake)});
		}
		it = shells.erase(it);
	}
}

// ---------------------------------------------------------------- tactical missiles

void StrategicRule::TacticalPlume(int id, float x, float z) {
	const float ground = view->GroundHeight(x, z);
	if (!SeesPos(x, z, false)) return;
	if (large.tactical.on) {
		Pool* pool = PoolOf("tactrail");
		if (pool == nullptr || SightDistance({x, ground, z}) > MID || Overview()) return;
		float seed = static_cast<float>(id * 7919 + 29);   // DESIGN: the widget's generator
		const auto unit = [&seed] {
			seed = seed * 16807.0f;                        // DESIGN
			seed -= std::floor(seed / 2147483647.0f) * 2147483647.0f;   // DESIGN
			return seed / 2147483647.0f;                   // DESIGN
		};
		const auto in = [&](const Range& r) { return r.lo + (r.hi - r.lo) * unit(); };
		if (KT1::FxDraw::LogOn())
			LOG("[FXLOG] sys=tactical stage=model length=%.3f width=%.3f exhaust=%.3f launch_layers=%d every=%.4f offset=%.3f",
				large.tactical.length, large.tactical.width, large.tactical.exhaust, int(large.tactical.launch.size()),
				large.tactical.every, large.tactical.offset);
		// the log's plume spread: particles alive 5 and 30 ticks after the start, and the farthest from the launcher (the shader's path)
		constexpr int PLUME_TICKS[2] = {5, 30};
		int plumeAlive[2] = {0, 0};
		float plumeExtent[2] = {0.0f, 0.0f};
		for (const NukeLayer& l: large.tactical.launch) {
			KT1::FxDraw::LogLayer log;
			const Vec3 from{x, ground, z};
			for (const float birth: l.births) {
				const float a = unit() * 2.0f * PI_F, speed = in(l.speed);   // DESIGN: a full turn
				KT1::FxDraw::ParticleAdd p;
				p.life = in(l.life);
				p.size0 = in(l.size0);
				p.size1 = in(l.size1);
				p.pos = {x, ground + 1.5f * MAP_UNIT, z};                    // DESIGN
				p.vel = {speed * std::cos(a), speed * 0.6f, speed * std::sin(a)};   // DESIGN
				p.birth = now + birth;
				p.drag = 0.15f;                                              // DESIGN
				p.color = {l.color[0], l.color[1], l.color[2], l.color[3]};
				KT1::FxDraw::AddParticle(pool->pool, p);
				if (KT1::FxDraw::LogOn()) {
					log.Add(p, from, now);
					for (int i = 0; i < 2; ++i) {
						const float t = PLUME_TICKS[i] * 0.1f - birth;          // PARITY: a tick is 0.1 s
						if (t < 0.0f || t >= p.life) continue;
						const float disp = p.drag > 0.0f ? (1.0f - std::exp(-p.drag * t)) / p.drag : t;
						const float dx = p.pos.x + p.vel.x * disp - from.x, dy = p.pos.y + p.vel.y * disp - from.y, dz = p.pos.z + p.vel.z * disp - from.z;
						++plumeAlive[i];
						plumeExtent[i] = std::max(plumeExtent[i], std::sqrt(dx * dx + dy * dy + dz * dz));
					}
				}
			}
			if (KT1::FxDraw::LogOn()) log.Write("tactical", "tactical", "launch", l.id.c_str(), l.pool, "-", -1.0f, from, now, l.blendCode);
		}
		if (KT1::FxDraw::LogOn()) {
			for (int i = 0; i < 2; ++i)
				LOG("[FXLOG] sys=tactical stage=plume tick=%d alive=%d extent=%.2f", PLUME_TICKS[i], plumeAlive[i], plumeExtent[i]);
		}
		return;
	}
	Pool* pool = PoolOf("tacplume");
	if (pool == nullptr) return;
	const float share = Looks::GuardLimits() ? large.puffReduced : 1.0f;
	for (const auto& p: Puffs(large.tacticalPuff, {x, ground, z}, now, static_cast<float>(id * 7919 + 29), share))   // DESIGN: seed
		KT1::FxDraw::AddParticle(pool->pool, p);
}

void StrategicRule::OnTacticalLaunch(const Core::Fx::TacticalLaunch& m, int) {
	if (!SeesPos(m.sx, m.sz, false) || !May(StrategicEffect::Launch)) return;
	lifts.push_back({m.sx, m.sz, now});
	TacticalPlume(m.id, m.sx, m.sz);
}

// the trail's smoke along this step's path
void StrategicRule::TacticalPuffs(Tactical& m) {
	const TacticalLook& k = large.tactical;
	Pool* pool = PoolOf("tactrail");
	if (!k.on || pool == nullptr || !m.trailOn || !m.hasBefore || SightDistance(m.vis) >= FAR) return;
	const Vec3 d{m.vis.x - m.before.x, m.vis.y - m.before.y, m.vis.z - m.before.z};
	const float n = std::max(1e-3f, Length(m.vis, m.before));   // DESIGN: no division by 0
	const float stepS = Core::Rate::StepSeconds(), t0 = Time(m.step);
	const auto unit = [this] {
		random = random * 1664525u + 1013904223u;               // DESIGN: the widget used math.random
		return static_cast<float>(random >> 8) / 16777216.0f;   // DESIGN
	};
	const auto in = [&](const Range& r) { return r.lo + (r.hi - r.lo) * unit(); };
	m.owed += stepS;
	while (m.owed >= k.every) {
		m.owed -= k.every;
		const float q = m.owed / stepS, o = k.offset / n, speed = in(k.speed);
		KT1::FxDraw::ParticleAdd p;
		p.pos = {m.vis.x - d.x * (q + o), m.vis.y - d.y * (q + o), m.vis.z - d.z * (q + o)};
		p.vel = {(unit() - 0.5f) * speed, (unit() - 0.5f) * speed, (unit() - 0.5f) * speed};   // DESIGN: centred
		p.birth = t0 - m.owed;
		p.life = in(k.life);
		p.size0 = in(k.size0);
		p.size1 = in(k.size1);
		p.drag = 0.3f;                                          // DESIGN
		p.color = {k.color[0], k.color[1], k.color[2], k.color[3]};
		KT1::FxDraw::AddParticle(pool->pool, p);
		if (KT1::FxDraw::LogOn()) {
			KT1::FxDraw::LogLayer log;
			log.Add(p, m.vis, now);
			log.Write("tactical", "tactical", "trail", "trail", k.pool.texture, k.pool.premul ? "premul" : "straight", -1.0f, m.vis, now, k.blendCode);
		}
	}
}

void StrategicRule::OnTacticalPos(const Core::Fx::TacticalPos& e, int step) {
	const bool seesMissile = SeesPos(e.gx, e.gz, false), seesShot = e.shot != 0 && SeesPos(e.shotX, e.shotZ, false);
	if (!seesMissile && !seesShot) return;
	const auto [at, fresh] = tacticals.try_emplace(e.id);
	Tactical& m = at->second;
	if (fresh) {
		m.ally = e.allyTeam;
		m.trailOn = May(StrategicEffect::Trail);
	} else if (m.known) {
		const float dx = e.gx - m.gx, dz = e.gz - m.gz, n = std::hypot(dx, dz);
		if (n > 1e-3f) {                                        // DESIGN: it moved
			m.hx = dx / n;
			m.hz = dz / n;
		}
	}
	float hx = m.hx, hz = m.hz;
	m.known = true;
	m.gx = e.gx;
	m.gz = e.gz;
	m.progress = e.progress;
	m.length = e.pathLength;
	m.step = step;
	if (seesMissile) m.seenStep = step;
	m.before = m.vis;
	m.hasBefore = m.hasVis;
	const float p = e.progress, D = e.pathLength;
	const float weave = WEAVE * std::sin(2.0f * PI_F * p * D / WEAVE_LENGTH) * std::min(1.0f, p * 10.0f) * std::pow(1.0f - p, 1.5f);   // DESIGN
	float height = 0.0f;
	if (large.tactical.on) {
		height = large.tactical.Height(p, D, LAUNCH_HEIGHT);
	} else {
		const float s = std::max(0.0f, std::sin(PI_F * std::clamp(p, 0.0f, 1.0f)));
		height = std::min(PEAK_FRACTION * D, PEAK_CAP) * std::pow(s, ARC_POWER) + LAUNCH_HEIGHT * (1.0f - p);
	}
	m.vis = {e.gx - hz * weave, view->GroundHeight(e.gx, e.gz) + height, e.gz + hx * weave};
	m.hasVis = true;
	if (seesMissile) {
		TacticalPuffs(m);
		if (m.trailOn) {
			m.trail.push_back({m.vis, Time(step)});
			while (Time(step) - m.trail.front().time > TAC_TRAIL_S) m.trail.pop_front();
		}
	}
	if (!seesShot) return;
	auto& s = m.shot;
	if (!s.on) {
		s.on = true;
		s.sx = e.shotFromX;
		s.sz = e.shotFromZ;
		s.sy = view->GroundHeight(s.sx, s.sz) + 2.0f * MAP_UNIT;   // DESIGN
	}
	const float done = std::hypot(e.shotX - e.shotFromX, e.shotZ - e.shotFromZ), left = std::hypot(e.gx - e.shotX, e.gz - e.shotZ);
	s.at = {e.shotX, s.sy + (m.vis.y - s.sy) * (done / std::max(1e-3f, done + left)), e.shotZ};   // DESIGN: no division by 0
	s.step = step;
	s.trail.push_back({s.at, Time(step)});
	while (Time(step) - s.trail.front().time > SHOT_TRAIL_S) s.trail.pop_front();
}

void StrategicRule::OnTacticalEnd(const Core::Fx::TacticalEnd& e, int step) {
	if (!SeesPos(e.x, e.z, false)) return;
	const auto at = tacticals.find(e.id);
	const bool known = at != tacticals.end();
	if (e.result != 1) {
		Vec3 p{e.x, view->GroundHeight(e.x, e.z) + PEAK_CAP * 0.5f, e.z};   // DESIGN: half the cap
		if (known && at->second.hasVis) p = at->second.vis;
		tacticalBursts.push_back({p, now, May(StrategicEffect::Burst)});
	}
	if (known) {
		at->second.ended = step;
		at->second.shot = {};
	}
}

void StrategicRule::OnRedirect(const Core::Fx::MissileRedirected& m, int) {
	if (!SeesPos(m.redirectorX, m.redirectorZ, false) && !SeesPos(m.x, m.z, false)) return;
	if (May(StrategicEffect::Missile)) turns.push_back({m, now});
}

} // namespace KT1::FxFields
