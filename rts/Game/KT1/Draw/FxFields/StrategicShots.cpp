/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: tactical missiles and the shots at them (gfx_strategic.lua, gfx_tactical.lua).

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
constexpr float TAC_TRAIL_S = 0.6f;          // DESIGN
constexpr float SHOT_TRAIL_S = 0.4f;         // DESIGN
constexpr float PEAK_FRACTION = 0.4f;        // DESIGN: peak height / path length (no tactical look in the data)
constexpr float PEAK_CAP = 80.0f * MAP_UNIT; // DESIGN
constexpr float ARC_POWER = 0.7f;            // DESIGN
constexpr float LAUNCH_HEIGHT = 2.0f * MAP_UNIT;    // DESIGN
constexpr float PI_F = 3.14159265358979323846f;     // DESIGN
float Length(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

} // namespace

// ---------------------------------------------------------------- tactical missiles

void StrategicRule::TacticalPlume(int id, const Vec3& at) {
	const float x = at.x, ground = at.y, z = at.z;
	if (!SeesPos(x, z, false)) return;
	if (large.tactical.on) {
		Pool* pool = PoolOf("tactrail");
		if (pool == nullptr) return;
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
				p.lead = birth;
				p.drag = 0.15f;                                              // DESIGN
				p.color = {l.color[0], l.color[1], l.color[2], l.color[3]};
				births.Add(pool->pool, p, from, l.cutoff, now + l.t0 + l.dur);
				if (KT1::FxDraw::LogOn()) log.Add(p, from, now);
			}
			if (KT1::FxDraw::LogOn()) log.Write("tactical", "tactical", "launch", l.id.c_str(), l.pool, "-", -1.0f, from, now, l.blendCode);
		}
		return;
	}
	Pool* pool = PoolOf("tacplume");
	if (pool == nullptr) return;
	const float share = Looks::GuardLimits() ? large.puffReduced : 1.0f;
	for (const auto& p: Puffs(large.tacticalPuff, {x, ground, z}, now, static_cast<float>(id * 7919 + 29), share))   // DESIGN: seed
		KT1::FxDraw::AddParticle(pool->pool, p);
}

const MissileLook* StrategicRule::InterceptorNear(int missile, const Vec3& at) const {
	const MissileLook* found = nullptr;
	float best = 0.0f;
	for (const auto& [id, i]: interceptors) {
		if (i.ev.missile != missile) continue;
		const float d = std::hypot(i.pos.x - at.x, i.pos.z - at.z);
		if (found != nullptr && d >= best) continue;
		found = i.look;
		best = d;
	}
	return found;
}

void StrategicRule::OnTacticalLaunch(const Core::Fx::TacticalLaunch& m, int) {
	tacticalFrom[m.id] = m;
	if (m.resumed != 0) return;
	if (!SeesPos(m.sx, m.sz, false) || !May(StrategicEffect::Launch)) return;
	const Vec3 at = LaunchPlace(m);
	if (const MissileLook* own = large.MissileOf(MissileKind::Tactical, DefName(m.ownerDef)); own != nullptr && !own->launch.empty())
		return PlayEffect(own->launch, {at.x, at.y + LAUNCH_HEIGHT, at.z});
	if (!large.tactical.on) lifts.push_back({at.x, at.z, now, at.y});   // PARITY: UEB2108 leaves with white smoke only (terran_cruise_missile_launch_03 to _05), no flash
	TacticalPlume(m.id, at);
}

// the trail's smoke along this step's path
void StrategicRule::TacticalPuffs(Tactical& m) {
	const TacticalLook& k = large.tactical;
	Pool* pool = PoolOf("tactrail");
	if (!k.on || pool == nullptr || !m.trailOn || !m.hasBefore || !Within(m.vis, k.cutoff)) return;   // PARITY: its emitter's own cut-off (faf-re CEfxEmitter.cpp:91-99)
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
		p.color = {k.color[0] * m.tint[0], k.color[1] * m.tint[1], k.color[2] * m.tint[2], k.color[3]};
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
		if (const auto from = tacticalFrom.find(e.id); from != tacticalFrom.end()) {
			m.team = from->second.team;
			const std::string launcher = DefName(from->second.ownerDef);
			m.model = ModelOf(MissileKind::Tactical, launcher);
			if (const MissileLook* own = large.MissileOf(MissileKind::Tactical, launcher); own != nullptr) std::copy_n(own->trail, 3, m.tint);
		}
		m.trailOn = May(StrategicEffect::Trail);
	}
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
	float height = 0.0f;
	if (large.tactical.on) {
		height = large.tactical.Height(p, D, LAUNCH_HEIGHT);
	} else {
		const float s = std::max(0.0f, std::sin(PI_F * std::clamp(p, 0.0f, 1.0f)));
		height = std::min(PEAK_FRACTION * D, PEAK_CAP) * std::pow(s, ARC_POWER) + LAUNCH_HEIGHT * (1.0f - p);
	}
	const float ground = view->GroundHeight(e.gx, e.gz);
	// its own path: the simulation's height, from the muzzle's down to the target's
	const float high = e.hasHeight != 0 ? std::max(ground, e.height + LAUNCH_HEIGHT * (1.0f - std::clamp(p, 0.0f, 1.0f))) : ground + height;
	m.vis = {e.gx, high, e.gz};   // 07-018: the weave is in the sim position now (Silo PositionAt)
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
	if (!s.on || s.sx != e.shotFromX || s.sz != e.shotFromZ) {   // the first, or another defence's
		s.on = true;
		s.trail.clear();
		UnitDefView def;
		s.look = view->UnitDefInfo(e.shotDef, def) ? large.ShotOf(def.ident) : DefenceShotLook{};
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
	if (e.result != 1) tacticalFrom.erase(e.id);   // a hit: OnTacticalHit, which comes after this, still asks whose it was
	if (!SeesPos(e.x, e.z, false)) return;
	const auto at = tacticals.find(e.id);
	const bool known = at != tacticals.end();
	if (e.result != 1) {
		Vec3 p{e.x, view->GroundHeight(e.x, e.z) + PEAK_CAP * 0.5f, e.z};   // DESIGN: half the cap
		if (known && at->second.hasVis) p = at->second.vis;
		tacticalBursts.push_back({p, now, May(StrategicEffect::Burst)});
		if (known && at->second.shot.on && !at->second.shot.look.hit.empty() && May(StrategicEffect::Burst))   // the defence's own hit besides
			PlayEffect(at->second.shot.look.hit, p, {0.0f, 1.0f, 0.0f}, true);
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
