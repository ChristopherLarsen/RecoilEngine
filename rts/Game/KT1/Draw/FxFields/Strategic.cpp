/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxFields: the look rules of strategic missiles and interceptors (LUA-FREE D17; LuaUI/fx/strategic.lua).

#include "Game/KT1/Draw/FxFields/Strategic.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxFields {
namespace {

using Core::Fx::Vec3;
constexpr float QUARTER = 1.57079632679489661923f;   // DESIGN: a quarter turn

float Clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
float At(const GroundAt& g, float x, float z) { return g.height != nullptr ? g.height(g.ctx, x, z) : 0.0f; }
float Distance(float ax, float az, float bx, float bz) { return std::hypot(ax - bx, az - bz); }

void Ping(Warning& w, float x, float z, const char* label) { w.pings[w.pingCount++] = {x, z, label}; }

} // namespace

bool Allowed(StrategicEffect e, const EffectSwitches& s) {
	switch (e) {
		case StrategicEffect::Warning:
		case StrategicEffect::Marker:
		case StrategicEffect::Missile: return true;
		case StrategicEffect::Flash: return !s.reduceMotion && s.lights;
		case StrategicEffect::Crater: return s.decals;
		case StrategicEffect::Shake: return !s.reduceMotion && s.shake;
		default: return s.particles;
	}
}

Viewer ViewerOf(int32_t allyTeam, int32_t viewerAllyTeam, bool full) {
	if (full) return Viewer::Spectator;
	return allyTeam == viewerAllyTeam ? Viewer::Own : Viewer::Enemy;
}

Warning LaunchWarning(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, Viewer viewer, const char* teamName,
	float stepSeconds, bool enemyRow) {
	Warning w;
	w.on = true;
	w.relation = viewer;
	w.sound = c.alert_kind;
	w.at = static_cast<float>(e.launchStep) * stepSeconds;
	if (viewer == Viewer::Own) {
		w.text = c.warn_own;
		w.sound = c.alert_kind_own;
		Ping(w, e.x, e.z, "target");
	} else if (viewer == Viewer::Spectator) {
		w.text = c.warn_spectator;
		if (const size_t at = w.text.find("%s"); at != std::string::npos) w.text.replace(at, 2, teamName);   // DESIGN: "%s" is two characters
		Ping(w, e.sx, e.sz, "launch");
		Ping(w, e.x, e.z, "target");
	} else {
		w.text = c.warn_enemy;
		w.row = enemyRow;
	}
	w.edge = w.pingCount == 0 && w.row;
	return w;
}

Warning InterceptWarning(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, Viewer viewer, bool involvedAlly,
	bool seesIntercept, float x, float z, float stepSeconds) {
	Warning w;
	w.on = true;
	w.relation = viewer;
	w.text = c.warn_intercepted;
	w.sound = c.alert_kind_intercept;
	w.at = static_cast<float>(e.interceptStep) * stepSeconds;
	if (viewer != Viewer::Enemy || involvedAlly || seesIntercept) Ping(w, x, z, "intercept");
	return w;
}

bool MergePing(const StrategicLookConfig& c, std::vector<RecentPing>& recent, float x, float z, int32_t team, float now) {
	std::erase_if(recent, [&](const RecentPing& r) { return now < r.time || now - r.time > c.ping_merge_s; });
	for (RecentPing& r: recent) {
		if (r.team == team && Distance(r.x, r.z, x, z) <= c.ping_merge_dist) {
			r.time = now;
			return true;
		}
	}
	recent.push_back({x, z, now, team});
	return false;
}

bool PartDue(const FlightPlan& plan, LaunchPart part, float now) {
	return part == LaunchPart::Order ? now >= plan.order && now <= plan.liftoff : now >= plan.liftoff;
}

FlightPlan PlanFlight(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, float stepSeconds) {
	FlightPlan p;
	p.order = static_cast<float>(e.orderStep) * stepSeconds;
	p.liftoff = static_cast<float>(e.launchStep) * stepSeconds;
	p.hit = static_cast<float>(e.hitStep) * stepSeconds;
	p.ends = p.hit;
	if (e.interceptStep > 0) {
		p.intercepted = true;
		p.intercept = static_cast<float>(e.interceptStep) * stepSeconds;
		const float need = p.intercept - c.intercept_lead_s;
		if (need < p.liftoff) p.liftoff = std::max(p.order + c.min_liftoff_s, need);
		p.liftoff = std::min(p.liftoff, p.intercept - stepSeconds);
		p.interceptorStart = std::max(p.order, need);
		p.ends = p.intercept;
	}
	p.liftoff = std::max(p.order, p.liftoff);
	return p;
}

FlightPoint MissileAt(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, const FlightPlan& plan, float now,
	const GroundAt& ground) {
	constexpr float EPS = 1e-4f;     // DESIGN: the step's own time counts as reached
	FlightPoint out;
	if (now < plan.liftoff - EPS || now > plan.ends + EPS) return out;
	const float g0 = At(ground, e.sx, e.sz), g1 = At(ground, e.x, e.z);
	const float total = std::max(EPS, plan.hit - plan.liftoff);
	const float tau = std::max(0.0f, std::min(total, now - plan.liftoff));
	const float dist = Distance(e.x, e.z, e.sx, e.sz);
	// horizontal room for the two turns; a short flight shares the distance out
	const float room = c.turn_radius + c.dive_radius;
	const float fit = room > dist && room > 0.0f ? dist / room : 1.0f;
	const float turnH = c.turn_radius * fit, diveH = c.dive_radius * fit;
	const float riseTop = std::max(g0, g1) + c.rise_height;
	const float top = riseTop + turnH;
	const float diveV = std::min(diveH, top - g1);
	const float dropS = std::max(0.0f, top - diveV - g1) / std::max(EPS, c.cruise_speed);
	// fixed times; a flight shorter than them all runs them faster, with no cruise
	const float fixed = c.rise_s + c.turn_s + c.dive_turn_s + dropS;
	const float k = total < fixed ? total / std::max(EPS, fixed) : 1.0f;
	const float riseS = c.rise_s * k, turnS = c.turn_s * k, diveS = c.dive_turn_s * k, drop = dropS * k;
	const float cruiseS = std::max(0.0f, total - riseS - turnS - diveS - drop);
	if (tau <= riseS) {
		const float t = riseS > 0.0f ? tau / riseS : 1.0f;
		const float from = e.hasHeight != 0 ? std::min(e.sy, riseTop) : g0;   // out of its tube
		return {FlightPhase::Climb, {e.sx, from + (riseTop - from) * t * t, e.sz}, t};
	}
	float h = 0.0f, y = top, t = tau - riseS;
	if (t <= turnS) {
		const float a = (turnS > 0.0f ? t / turnS : 1.0f) * QUARTER;
		h = turnH * (1.0f - std::cos(a));
		y = riseTop + turnH * std::sin(a);
	} else if ((t -= turnS) <= cruiseS) {
		h = turnH + (dist - turnH - diveH) * (cruiseS > 0.0f ? t / cruiseS : 1.0f);
	} else if ((t -= cruiseS) <= diveS) {
		const float a = (diveS > 0.0f ? t / diveS : 1.0f) * QUARTER;
		h = dist - diveH + diveH * std::sin(a);
		y = top - diveV * (1.0f - std::cos(a));
	} else {
		t -= diveS;
		h = dist;
		y = top - diveV + (g1 - (top - diveV)) * (drop > 0.0f ? Clamp01(t / drop) : 1.0f);
	}
	const float share = dist > 0.0f ? h / dist : 1.0f;
	out.phase = FlightPhase::Arc;
	out.pos = {e.sx + (e.x - e.sx) * share, y, e.sz + (e.z - e.sz) * share};
	out.share = (tau - riseS) / std::max(EPS, total - riseS);
	return out;
}

float LaunchHeight(float ground, bool known, float tube) { return known && ground < 0.0f ? std::max(ground, tube) : ground; }

float LaunchFloor(float ground, bool known, float tube) { return known ? std::max(ground, std::min(tube, 0.0f)) : ground; }

int32_t TrailStage(const StrategicLookConfig& c, const FlightPlan& plan, float now) {
	int32_t n = 0, i = 0;
	for (const float s: c.trail_stages) {
		++i;
		if (now - plan.liftoff >= s) n = i;
	}
	return n;
}

void SimMissileAt(const Core::Fx::StrategicLaunch& e, float now, float stepSeconds, float& x, float& z) {
	const float launch = static_cast<float>(e.launchStep) * stepSeconds;
	const float t = Clamp01((now - launch) / std::max(stepSeconds, static_cast<float>(e.hitStep - e.launchStep) * stepSeconds));
	x = e.sx + (e.x - e.sx) * t;
	z = e.sz + (e.z - e.sz) * t;
}

Vec3 InterceptorDrawn(const StrategicLookConfig& c, const Core::Fx::StrategicLaunch& e, const FlightPlan& plan, float ix,
	float iz, float startDistance, float age, float now, float stepSeconds, const GroundAt& ground, const float* simMissile,
	const Vec3* tube, const Vec3* way) {
	float sx = 0.0f, sz = 0.0f;
	if (simMissile != nullptr) {
		sx = simMissile[0];
		sz = simMissile[1];
	} else SimMissileAt(e, now, stepSeconds, sx, sz);
	const FlightPoint m = MissileAt(c, e, plan, std::min(now, plan.ends), ground);
	const Vec3 to = m.phase != FlightPhase::None ? m.pos : Vec3{sx, At(ground, sx, sz) + c.climb_height, sz};
	float k = Clamp01(1.0f - Distance(ix, iz, sx, sz) / std::max(startDistance, 1.0f));
	k = k * k * (3.0f - 2.0f * k);     // DESIGN: smooth step
	const float rise = At(ground, ix, iz) + c.interceptor_climb * std::min(1.0f, age / c.interceptor_climb_s);
	const float off = tube != nullptr ? (1.0f - k) * (1.0f - Clamp01(age / c.interceptor_climb_s)) : 0.0f;
	const Vec3 by = tube != nullptr ? *tube : Vec3{};
	constexpr float LEVEL = 0.35f;     // DESIGN: a tube that lies flatter is no launch tube: straight up
	float lean = 0.0f;                 // along a tilted tube: as steep as the tube at the mouth, nothing when it has climbed
	if (way != nullptr && way->y > LEVEL) {
		const float s = Clamp01(age / c.interceptor_climb_s);
		lean = (1.0f - k) * c.interceptor_climb / way->y * s * (1.0f - s) * (1.0f - s);
	}
	return {ix + (to.x - ix) * k + by.x * off + (lean != 0.0f ? way->x * lean : 0.0f), rise + (to.y - rise) * k + by.y * off,
		iz + (to.z - iz) * k + by.z * off + (lean != 0.0f ? way->z * lean : 0.0f)};
}

Vec3 TubeOff(const std::vector<float>& more, int shot, float frontX, float frontZ) {
	const int tubes = 1 + static_cast<int>(more.size() / 2);   // DESIGN: pairs
	const int k = shot % tubes;
	if (k <= 0) return {};
	const float side = more[2 * k - 2], ahead = more[2 * k - 1];   // DESIGN: pairs
	return {frontX * ahead - frontZ * side, 0.0f, frontZ * ahead + frontX * side};
}

FlightPoint InterceptorAt(const FlightPlan& plan, const Vec3& from, const Vec3& meet, float now) {
	FlightPoint out;
	if (!plan.intercepted || now < plan.interceptorStart || now > plan.intercept) return out;
	float t = (now - plan.interceptorStart) / std::max(1e-3f, plan.intercept - plan.interceptorStart);   // DESIGN: no division by 0
	t = 1.0f - (1.0f - t) * (1.0f - t);
	out.phase = FlightPhase::Arc;
	out.pos = {from.x + (meet.x - from.x) * t, from.y + (meet.y - from.y) * t, from.z + (meet.z - from.z) * t};
	out.share = t;
	return out;
}

float ShakeAt(float distance, float age, float amplitude, float reach, float time, bool linear) {
	if (age < 0.0f || age >= time || distance >= reach) return 0.0f;
	const float near = 1.0f - distance / reach;
	return amplitude * (linear ? near : near * near) * (1.0f - age / time);
}

// Strategic look tables already use world distances. Like ordinary camera
// shakes, use horizontal range and the simulation clock, never wall time.
bool StrategicOffset(const Core::ViewSettings::Shake& event, const Vec3& eye, float now, bool ortho, float strength, Vec3& offset) {
	offset = {};
	if (ortho || !(strength > 0)) return false;
	const float dx = event.pos.x - eye.x, dz = event.pos.z - eye.z;
	const float distance = std::hypot(dx, dz), age = now - event.born;
	const float amp = ShakeAt(distance, age, event.strength, event.reach, event.time, event.stack);  // stacked phases fall off linearly, like the original
	if (!(amp > 0.05f)) return false;  // DESIGN: less is not seen
	const float w = age * 37.0f, gain = amp * std::min(strength, 2.0f);  // DESIGN: wobble rate and option bound
	offset = Core::ViewSettings::ShakeOffset(dx, dz, distance,
		gain * std::sin(w * 1.7f), gain * std::sin(w * 1.3f + 2.0f));
	return true;
}

} // namespace KT1::FxFields
