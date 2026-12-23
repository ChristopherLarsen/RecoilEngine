/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxFields: the shield rules (LuaUI/fx/shield_fx.lua).

#include "Game/KT1/Draw/FxFields/Shields.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace KT1::FxFields {
namespace {

using Core::Fx::Faction;
using Core::Fx::ShieldKind;

constexpr int32_t SEED_STEPS = 97;       // DESIGN: fx_shields.lua: a shield's seed by its unit id
constexpr float TINY = 1e-3f;            // DESIGN: no division by a length under this
constexpr float NO_RADIUS = 16.0f;       // DESIGN: a unit without a radius

bool IsDome(ShieldKind k) { return k == ShieldKind::Bubble || k == ShieldKind::AntiArtillery; }

float Smooth(float e0, float e1, float v) {
	const float t = std::clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
	return t * t * (3.0f - (t + t));     // DESIGN: the smooth step
}

float Length(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

} // namespace

void InitShields(ShieldState& s, const ShieldConfig& c, int32_t maxUnits) {
	const bool hidden = s.hidden;
	s = {};
	s.hidden = hidden;
	s.units.Init(maxUnits);
	s.shields.Init(s.units);
	s.instances.max = c.max;
	s.instances.items.reserve(static_cast<size_t>(std::max(c.max, 0)));
}

ShieldChange OnShieldState(ShieldState& s, const ShieldConfig& c, const Core::Fx::ShieldState& e, float now) {
	if (e.up < 0) {
		s.shields.Apply(s.units.Remove(e.unit));
		return ShieldChange::None;
	}
	const bool fresh = !s.units.Has(e.unit);
	const Core::DenseIndex::Slot at = s.units.Add(e.unit);
	if (at == Core::DenseIndex::NONE) return ShieldChange::None;
	Shield& sh = s.shields[at];
	sh.kind = e.kind;
	if (e.radius > 0.0f || fresh) sh.radius = e.radius;
	sh.height = e.height;
	const float fraction = std::clamp(e.fraction, 0.0f, 1.0f);
	const bool up = e.up == 1, was = sh.up;
	sh.fraction = fraction;
	sh.up = up;
	if (fresh) {
		sh.faction = e.faction;
		sh.seed = static_cast<float>(e.unit % SEED_STEPS) / static_cast<float>(SEED_STEPS);
		if (up) sh.upSince = now;
		return ShieldChange::None;
	}
	if (up && !was) {
		sh.upSince = now;
		sh.down = ShieldDown::None;
		sh.ClearHits();
		return ShieldChange::Assemble;
	}
	if (up || !was) return ShieldChange::None;
	sh.downSince = now;
	const bool collapse = fraction <= c.collapse_below || now - sh.lastHit <= c.collapse_hit_window_s;
	sh.down = collapse ? ShieldDown::Collapse : ShieldDown::Power;
	++(collapse ? s.stats.collapses : s.stats.fades);
	return collapse ? ShieldChange::Collapse : ShieldChange::PowerDown;
}

namespace {
float RippleLife(const ShieldConfig& c, const Shield& sh) { return sh.kind == ShieldKind::Czar ? c.czar_ripple_life_s : c.ripple_life_s; }
} // namespace

int32_t OnShieldHit(ShieldState& s, const ShieldConfig& c, int32_t unit, const Vec3& point, const Vec3& centre, float now) {
	const Core::DenseIndex::Slot at = s.units.SlotOf(unit);
	if (at == Core::DenseIndex::NONE) return -1;
	Shield& sh = s.shields[at];
	Vec3 d{point.x - centre.x, point.y - centre.y, point.z - centre.z};
	float l = Length(d);
	if (l < TINY) {
		d = {0.0f, 1.0f, 0.0f};
		l = 1.0f;
	}
	d = {d.x / l, d.y / l, d.z / l};
	if (IsDome(sh.kind) && d.y < c.hemi_min_up) {
		d.y = c.hemi_min_up;
		l = Length(d);
		d = {d.x / l, d.y / l, d.z / l};
	}
	int32_t slot = 0;
	float oldest = std::numeric_limits<float>::max();
	for (int32_t i = 0; i < SHIELD_HITS; ++i) {
		const ShieldHitMark& h = sh.hits[i];
		if (h.used == 0 || now - h.time >= RippleLife(c, sh)) {
			slot = i;
			break;
		}
		if (h.time < oldest) {
			oldest = h.time;
			slot = i;
		}
	}
	sh.hits[slot] = {d, now, 1};
	sh.lastHit = now;
	++s.stats.ripples;
	return slot;
}

const ShieldStyle& StyleOf(const ShieldConfig& c, Faction faction) {
	switch (faction) {
		case Faction::Arachnid: return c.arachnid;
		case Faction::Grey: return c.grey;
		case Faction::Hadean: return c.hadean;
		default: return c.human;
	}
}

float ShieldOpacity(const ShieldConfig& c, float fraction) {
	return c.idle_opacity + (1.0f - c.idle_opacity) * (1.0f - std::clamp(fraction, 0.0f, 1.0f));
}

float ShownGlow(const ShieldConfig& c, const Shield& shield, float now) {
	if (!shield.up) return 0.0f;
	const float t = now - shield.upSince - c.shown_full_s;
	if (t <= 0.0f) return 1.0f;
	return c.shown_fade_s > 0.0f ? std::max(0.0f, 1.0f - t / c.shown_fade_s) : 0.0f;
}

float ShieldFlicker(const ShieldConfig& c, float fraction) {
	fraction = std::clamp(fraction, 0.0f, 1.0f);
	if (fraction >= c.flicker_from) return 0.0f;
	const float k = 1.0f - fraction / c.flicker_from;
	return c.flicker_max * k * k;
}

Rgb ShieldTint(const ShieldConfig& c, Faction faction, float fraction) {
	const float* col = StyleOf(c, faction).color;
	const float k = Smooth(c.warn_from, c.warn_to, fraction);
	const auto mix = [&](int i) { return col[i] + (c.warn[i] - col[i]) * k; };
	return {mix(0), mix(1), mix(2)};   // DESIGN: red, green, blue
}

Rgb ShieldRim(const ShieldConfig& c, const Rgb& fill, const Rgb& team) {
	const float t = c.team_tint;
	return {fill.r + (team.r - fill.r) * t, fill.g + (team.g - fill.g) * t, fill.b + (team.b - fill.b) * t};
}

float RippleAge(const ShieldConfig& c, const Shield& shield, int32_t slot, float now) {
	const ShieldHitMark& h = shield.hits[slot];
	if (h.used == 0) return -1.0f;
	const float a = (now - h.time) / RippleLife(c, shield);
	return (a < 0.0f || a >= 1.0f) ? -1.0f : a;
}

float Assemble(const ShieldConfig& c, const Shield& shield, float now) {
	return shield.up ? std::clamp((now - shield.upSince) / c.assemble_s, 0.0f, 1.0f) : 1.0f;
}

float Down(const ShieldConfig& c, const Shield& shield, float now) {
	if (shield.up || shield.down == ShieldDown::None) return -1.0f;
	const float t = (now - shield.downSince) / (shield.down == ShieldDown::Collapse ? c.collapse_life_s : c.power_down_life_s);
	return (t < 0.0f || t >= 1.0f) ? -1.0f : t;
}

bool Animating(const ShieldConfig& c, const Shield& shield, float now) {
	if ((shield.up && Assemble(c, shield, now) < 1.0f) || Down(c, shield, now) >= 0.0f) return true;
	if (ShownGlow(c, shield, now) > 0.0f) return true;
	for (int32_t i = 0; i < SHIELD_HITS; ++i)
		if (RippleAge(c, shield, i, now) >= 0.0f) return true;
	return false;
}

bool ShieldVisible(const ShieldConfig& c, const Shield& shield, float now, bool detail) {
	return shield.up || (detail && Down(c, shield, now) >= 0.0f) || IsDome(shield.kind);
}

float DrawRadius(const ShieldConfig& c, const Shield& shield, float unitRadius) {
	const float ur = unitRadius > 0.0f ? unitRadius : NO_RADIUS;
	float r = shield.radius;
	if (shield.kind == ShieldKind::PersonalBubble) return r;   // its own radius, never unit-sized
	if (shield.kind == ShieldKind::Personal || shield.kind == ShieldKind::Czar || r <= 0.0f) r = ur * c.personal_radius;
	if (shield.kind == ShieldKind::Transport) r = std::max(r, ur * c.transport_radius);
	return r;
}

float DomeCode(const Shield& shield, float radius) {
	if (!IsDome(shield.kind)) return 0.0f;
	return 1.0f + std::clamp(shield.height / std::max(radius, TINY), 0.0f, 1.0f);
}

Vec3 ShieldCentre(const Shield& sh, const Vec3& pos, const Vec3& mid) {
	return IsDome(sh.kind) || sh.kind == ShieldKind::PersonalBubble ? Vec3{pos.x, pos.y + sh.height, pos.z} : mid;
}

float PackDirection(const Vec3& d) {
	constexpr float STEPS = 4095.0f, ROW = 4096.0f;   // DESIGN: 12 bits each way
	const float sum = std::max(std::abs(d.x) + std::abs(d.y) + std::abs(d.z), TINY);
	float x = d.x / sum, z = d.z / sum;
	if (d.y < 0.0f) {                                 // the lower half folds outwards
		const float fx = (1.0f - std::abs(z)) * (x < 0.0f ? -1.0f : 1.0f);
		z = (1.0f - std::abs(x)) * (z < 0.0f ? -1.0f : 1.0f);
		x = fx;
	}
	const auto step = [&](float v) { return std::floor(std::clamp(v * 0.5f + 0.5f, 0.0f, 1.0f) * STEPS + 0.5f); };   // DESIGN: -1 .. 1 to 0 .. 1, rounded
	return step(x) * ROW + step(z);
}

ShieldInstance PackShield(const ShieldConfig& c, const Shield& sh, const ShieldPlace& place, float now, bool detail) {
	const float r = DrawRadius(c, sh, place.unitRadius);
	const Vec3 at = ShieldCentre(sh, place.pos, place.mid);
	const ShieldStyle& st = StyleOf(c, sh.faction);
	const Rgb fill = ShieldTint(c, sh.faction, sh.fraction), rim = ShieldRim(c, fill, place.teamColour);
	ShieldInstance o{{at.x, at.y, at.z, r}, {fill.r, fill.g, fill.b, st.alpha * std::max(ShieldOpacity(c, sh.fraction), detail ? ShownGlow(c, sh, now) : 0.0f)},
		{rim.r, rim.g, rim.b, static_cast<float>(st.look)},
		{detail ? Assemble(c, sh, now) : 1.0f, detail ? Down(c, sh, now) : -1.0f, detail ? ShieldFlicker(c, sh.fraction) : 0.0f,
			DomeCode(sh, r)},
		{static_cast<float>(sh.down), sh.up ? 1.0f : 0.0f, sh.fraction, sh.seed}, {}};
	for (int32_t i = 0; i < SHIELD_HITS; ++i) {
		const float a = detail ? RippleAge(c, sh, i, now) : -1.0f;
		o.hit[i][0] = a >= 0.0f ? PackDirection(sh.hits[i].dir) : 0.0f;
		o.hit[i][1] = a;
	}
	return o;
}

} // namespace KT1::FxFields
