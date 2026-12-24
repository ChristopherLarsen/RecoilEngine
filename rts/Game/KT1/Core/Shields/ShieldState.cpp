/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core (LUA-FREE S22): see ShieldState.h. Each function names the cmb_shields.lua function it ports.

#include "Game/KT1/Core/Shields/ShieldState.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Shields {

namespace {

float Dist3(const float (&a)[3], float x, float y, float z) {
	const float dx = a[0] - x, dy = a[1] - y, dz = a[2] - z;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

ByAttacker* FindBy(std::vector<ByAttacker>& list, int32_t attacker) {
	for (ByAttacker& b : list) if (b.attacker == attacker) return &b;
	return nullptr;
}
// only this step's entries are ever read: older ones are dropped here
ByAttacker& SetBy(std::vector<ByAttacker>& list, int32_t attacker, int32_t step) {
	std::erase_if(list, [step](const ByAttacker& b) { return b.step != step; });
	auto at = std::lower_bound(list.begin(), list.end(), attacker,
		[](const ByAttacker& b, int32_t a) { return b.attacker < a; });
	if (at != list.end() && at->attacker == attacker) return *at;
	return *list.insert(at, ByAttacker{attacker, NONE, 0});
}
void EraseBy(std::vector<ByAttacker>& list, int32_t attacker) {
	list.erase(std::remove_if(list.begin(), list.end(), [attacker](const ByAttacker& b) { return b.attacker == attacker; }),
		list.end());
}

// Lua Enemy(ally, u): ally ~= nil and ally ~= Spring.GetUnitAllyTeam(u)
// EVERY_ARMY is the Lua's -1: not nil and equal to no ally team, so every bubble meets it (DS-000012)
bool Enemy(int32_t ally, int32_t unit, ShieldWorld& world) {
	return ally == EVERY_ARMY || (ally != NONE && ally != world.AllyTeam(unit));
}

// GetUnitPosition(u, true): the mid point when given, else the base
bool MidOrBase(ShieldWorld& world, int32_t unit, float (&p)[3]) {
	if (world.MidPosition(unit, p)) return true;
	return world.Position(unit, p);
}

const float* GotOf(const Blast& b, int32_t unit) {
	for (const auto& g : b.got) if (g.first == unit) return &g.second;
	return nullptr;
}

} // namespace

Kind KindOf(const std::string& name) {
	if (name == "bubble") return Kind::Bubble;
	if (name == "personal") return Kind::Personal;
	if (name == "personal_bubble") return Kind::PersonalBubble;
	if (name == "transport") return Kind::Transport;
	if (name == "anti_artillery") return Kind::AntiArtillery;
	if (name == "air_hull" || name == "czar") return Kind::Czar; // accept the previous roster key too
	return Kind::Other;
}

bool ShieldDef::HasAbsorb(const std::string& dtype, float& mult) const {
	bool found = false;
	for (const auto& a : absorb)   // a repeated type: the last, as the Lua table's assignment
		if (a.first == dtype) { mult = a.second; found = true; }
	return found;
}

bool Blast::Got(int32_t unit, float* value) const {
	const float* g = GotOf(*this, unit);
	if (g != nullptr && value != nullptr) *value = *g;
	return g != nullptr;
}
void Blast::SetGot(int32_t unit, float value) {
	auto at = std::lower_bound(got.begin(), got.end(), unit,
		[](const std::pair<int32_t, float>& g, int32_t u) { return g.first < u; });
	if (at != got.end() && at->first == unit) at->second = value;
	else got.insert(at, {unit, value});
}

Shield* ShieldState::Find(int32_t unit) {
	auto at = std::lower_bound(shields.begin(), shields.end(), unit, [](const Shield& s, int32_t u) { return s.unit < u; });
	return (at != shields.end() && at->unit == unit) ? &*at : nullptr;
}
const Shield* ShieldState::Find(int32_t unit) const { return const_cast<ShieldState*>(this)->Find(unit); }

void ShieldState::UnitCreated(int32_t unit, int32_t unitDef, bool building) {
	if (unitDef < 0 || static_cast<size_t>(unitDef) >= hasDef.size() || !hasDef[unitDef]) return;
	Shield s;
	s.unit = unit;
	s.def = unitDef;
	s.health = defs[unitDef].max;
	if (building || defs[unitDef].byUpgrade) {
		s.up = false;
		s.reason = Reason::Building;
		s.wantOn = true;
	}
	auto at = std::lower_bound(shields.begin(), shields.end(), unit, [](const Shield& a, int32_t u) { return a.unit < u; });
	if (at != shields.end() && at->unit == unit) *at = s;   // Lua: shields[u] = {...} replaces
	else shields.insert(at, s);
}

bool SetTier(ShieldState& state, Shield& s, bool tierOn) {
	if (s.def < 0 || static_cast<size_t>(s.def) >= state.defs.size()) return false;
	const int32_t base = state.defs[s.def].base != NONE ? state.defs[s.def].base : s.def;
	const int32_t tier = state.defs[base].tier;
	const int32_t want = tierOn && tier != NONE ? tier : base;
	if (want == s.def) return false;
	s.def = want;
	s.health = std::min(s.health, state.defs[want].max);
	return true;
}

int32_t AddTier(ShieldState& state, int32_t baseId, const std::string& gate, float max, float regen, float regenDelay,
	float recharge, float drainRecharge, float upkeep, float radius) {
	ShieldDef t = state.defs[baseId];
	t.max = max; t.regen = regen; t.regenDelay = regenDelay; t.recharge = recharge; t.drainRecharge = drainRecharge;
	t.upkeep = upkeep; t.radius = radius;
	t.tier = NONE; t.base = baseId; t.tierGate.clear();
	const int32_t id = static_cast<int32_t>(state.defs.size());
	state.defs.push_back(t);
	state.hasDef.push_back(true);
	state.defs[baseId].tier = id;
	state.defs[baseId].tierGate = gate;
	return id;
}

int32_t AddTier(ShieldState& state, int32_t baseId, const std::string& gate, float max, float regen, float regenDelay,
	float recharge, float drainRecharge, float upkeep, float radius, Kind kind, float height) {
	const int32_t id = AddTier(state, baseId, gate, max, regen, regenDelay, recharge, drainRecharge, upkeep, radius);
	state.defs[id].kind = kind;
	state.defs[id].height = height;
	return id;
}

void ShieldState::Log(NoteKind kind, const Shield& s, int32_t step) {
	Note n;
	n.kind = kind;
	n.unit = s.unit;
	n.step = step;
	n.health = s.health;
	n.reason = s.reason;
	n.def = s.def;
	notes.push_back(n);
}

// Notify's cap (MSG_CAP messages a step)
bool ShieldState::MaySend(int32_t step) {
	if (step != msgStep) { msgStep = step; msgCount = 0; }
	if (msgCount >= 60) return false;   // DESIGN: the Lua's MSG_CAP
	++msgCount;
	return true;
}

void ShieldState::UnitDestroyed(int32_t unit, int32_t step) {
	const Shield* s = Find(unit);
	if (s != nullptr && MaySend(step)) Log(NoteKind::MsgGone, *s, step);
	shields.erase(std::remove_if(shields.begin(), shields.end(), [unit](const Shield& s) { return s.unit == unit; }),
		shields.end());
}

// math.floor(seconds * FPS + 0.5), in the Lua number type
int32_t ShieldState::Steps(float seconds) const {
	return static_cast<int32_t>(std::floor(seconds * static_cast<float>(stepsPerSecond) + 0.5f));   // DESIGN: the Lua's rounding
}

// DecayTime(d): decayOverride or d.decay or DECAY_TIME
float ShieldState::DecayTime(const ShieldDef& d) const {
	if (values.decayOverride >= 0) return values.decayOverride;
	if (d.decay >= 0) return d.decay;
	return values.decayDefault;
}

bool Centre(const ShieldState& state, const Shield& s, ShieldWorld& world, float (&c)[3]) {
	if (!world.Position(s.unit, c)) return false;
	c[1] += state.defs[s.def].height;
	return true;
}

// GG.Shields.Inside
bool Inside(const ShieldState& state, int32_t unit, float x, float y, float z, ShieldWorld& world) {
	const Shield* s = state.Find(unit);
	if (s == nullptr || state.defs[s->def].radius <= 0) return false;
	float c[3];
	return Centre(state, *s, world, c) && Dist3(c, x, y, z) < state.defs[s->def].radius;
}

int32_t CrashCrossing(const ShieldState& state, int32_t unit, const float (&prev)[3], const float (&pos)[3], ShieldWorld& world,
	float (&surface)[3], float (&normal)[3]) {
	float dir[3];
	for (int i = 0; i < 3; ++i) dir[i] = pos[i] - prev[i];
	const float a = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
	if (!(a > 0)) return NONE;
	int32_t best = NONE;
	float bestT = 2.0f;
	for (const Shield& s : state.shields) {
		const ShieldDef& d = state.defs[s.def];
		if (s.unit == unit || !s.up || d.kind != Kind::Bubble || !(d.radius > 0)) continue;
		float c[3];
		if (!Centre(state, s, world, c)) continue;
		float f[3];
		for (int i = 0; i < 3; ++i) f[i] = prev[i] - c[i];
		const float cc = f[0] * f[0] + f[1] * f[1] + f[2] * f[2] - d.radius * d.radius;
		const float b = 2.0f * (f[0] * dir[0] + f[1] * dir[1] + f[2] * dir[2]);
		const float disc = b * b - 4.0f * a * cc;
		if (disc < 0) continue;
		// where |prev + t dir - centre| = radius: the way in, or for a step that starts inside the way out
		const float t = (-b + (cc > 0 ? -1.0f : 1.0f) * std::sqrt(disc)) / (2.0f * a);
		if (!(t >= 0 && t <= 1) || t >= bestT) continue;
		best = s.unit;
		bestT = t;
		for (int i = 0; i < 3; ++i) {
			surface[i] = prev[i] + t * dir[i];
			normal[i] = (surface[i] - c[i]) / d.radius;
		}
	}
	return best;
}

// GG.Shields.Overlap
bool Overlap(const ShieldState& state, int32_t a, int32_t b, ShieldWorld& world) {
	const Shield* sa = state.Find(a);
	const Shield* sb = state.Find(b);
	if (sa == nullptr || sb == nullptr) return false;
	float ca[3], cb[3];
	if (!Centre(state, *sa, world, ca) || !Centre(state, *sb, world, cb)) return false;
	return Dist3(ca, cb[0], cb[1], cb[2]) < state.defs[sa->def].radius + state.defs[sb->def].radius;
}

// Mult(s, def, dtype): the shield's absorb multiplier for the type, else its owner's armour multiplier
float Mult(const ShieldDef& def, const std::string& dtype, ShieldWorld& world) {
	float m = 1;
	if (def.HasAbsorb(dtype, m)) return m;
	if (dtype == "overcharge") return 1;   // PARITY (PORT08-2026-12-11, 034): every shield takes it in full
	return world.ArmourMult(def.armour, dtype);
}

void Down(ShieldState& state, Shield& s, int32_t step, Reason reason) {
	s.up = false;
	s.reason = reason;
	s.decaying = NONE;
	s.upAt = NONE;
	state.Log(NoteKind::Down, s, step);
}

namespace {
void LogHit(ShieldState& state, const Shield& s, int32_t step, float amount, const float* p) {
	state.Log(NoteKind::Hit, s, step);
	Note& n = state.notes.back();
	n.amount = amount;
	n.health = std::max(0.0f, s.health);
	if (p != nullptr) { n.hasPoint = true; std::copy(p, p + 3, n.p); }   // DESIGN: x, y, z
}
void SendHit(ShieldState& state, const Shield& s, int32_t step, float amount, const float* p, int32_t weapon) {
	if (p == nullptr || !state.MaySend(step)) return;
	LogHit(state, s, step, amount, p);
	state.notes.back().kind = NoteKind::MsgHit;
	state.notes.back().weapon = weapon;
}
} // namespace

void Collapse(ShieldState& state, Shield& s, int32_t step) {   // CMB-009 R3, R4
	s.health = 0;
	Down(state, s, step, Reason::Collapsed);
	const ShieldDef& d = state.defs[s.def];
	const float rech = d.recharge >= 0 ? d.recharge : state.values.rechargeDefault;
	s.upAt = step + state.Steps(std::max(rech, d.drainRecharge));
	s.collapsed = true;
}

namespace {
// CMB-010 R6: a spill from this attacker taken earlier in this step is given back when the attacker's own hit comes
void GiveBackSpill(ShieldState& state, Shield& s, int32_t attacker, int32_t step) {
	const ByAttacker* sp = FindBy(s.spillBy, attacker);
	if (sp == nullptr || sp->step != step) return;
	s.health = std::min(state.defs[s.def].max, s.health + sp->take);
	EraseBy(s.spillBy, attacker);
}
} // namespace

AbsorbResult Absorb(ShieldState& state, Shield& s, float amount, const std::string& dtype, int32_t step, bool direct,
		int32_t attacker, ShieldWorld& world, const float* point, int32_t weapon) {
	AbsorbResult r;
	if (!s.up) { r.passed = amount; return r; }
	const ShieldDef& d = state.defs[s.def];
	if (direct) GiveBackSpill(state, s, attacker, step);
	const float m = Mult(d, dtype, world);
	r.take = amount * m;
	r.lost = std::min(s.health, r.take);
	s.health = s.health - r.take;
	if (s.health <= 0) Collapse(state, s, step);
	else s.regenAt = step + state.Steps(d.regenDelay);   // R3, R5
	float at[3];
	if (point == nullptr && world.Position(s.unit, at)) point = at;
	LogHit(state, s, step, r.take, point);
	state.notes.back().hasDirect = true;
	state.notes.back().direct = direct;
	SendHit(state, s, step, r.take, point, weapon);
	if (direct) SetBy(s.directBy, attacker, step).step = step;
	r.passed = direct ? 0 : amount;
	r.absorbed = true;
	return r;
}

void Spill(ShieldState& state, Shield& b, float amount, const std::string& dtype, int32_t step, int32_t attacker,
		ShieldWorld& world) {
	const ShieldDef& bd = state.defs[b.def];
	const float frac = bd.spill >= 0 ? bd.spill : state.values.spillDefault;
	if (frac <= 0) return;
	float bc[3];
	if (!Centre(state, b, world, bc)) return;
	const int32_t bUnit = b.unit;
	for (Shield& o : state.shields) {   // ascending unit (SortedPairs)
		if (o.unit == bUnit || !o.up || state.defs[o.def].kind != Kind::Bubble) continue;
		if (!world.TeamsAllied(o.unit, bUnit) || !Overlap(state, bUnit, o.unit, world)) continue;
		const ByAttacker* db = FindBy(o.directBy, attacker);
		if (db != nullptr && db->step == step) continue;   // R6
		const ShieldDef& od = state.defs[o.def];
		const float take = frac * amount * Mult(od, SPILL_DTYPE, world);   // DS-000040
		o.health = o.health - take;
		ByAttacker& sp = SetBy(o.spillBy, attacker, step);
		sp.take = take + (sp.step == step ? sp.take : 0);
		sp.step = step;
		state.Log(NoteKind::Spill, o, step);
		state.notes.back().amount = take;
		state.notes.back().health = std::max(0.0f, o.health);
		if (o.health <= 0) Collapse(state, o, step);
		else o.regenAt = step + state.Steps(od.regenDelay);
	}
}

float Hit(ShieldState& state, int32_t unit, float amount, const std::string& dtype, bool direct, int32_t attacker,
		int32_t step, ShieldWorld& world, const float* point, int32_t weapon) {
	Shield* s = state.Find(unit);
	if (s == nullptr) return amount;
	const AbsorbResult r = Absorb(state, *s, amount, dtype, step, direct, attacker, world, point, weapon);
	s = state.Find(unit);
	if (direct && r.absorbed && state.defs[s->def].kind == Kind::Bubble) Spill(state, *s, amount, dtype, step, attacker, world);
	return r.passed;
}

namespace {
// PARITY: how an area damage meets a bubble its sphere touches (moho/sim/CDamage.cpp:663-676): one that holds its centre stops none of it
// (:654-661). A commander's death blast meets structure bubbles only, every army's (PORT08-2026-12-11, 062)
enum class Meets { No, Outside, Holds };
constexpr float HOLD_MARGIN = 0.1f * 8.0f;   // PARITY: moho/sim/CDamage.cpp:654-661: held only from 0.1 map units (of 8 elmos) inside its surface
Meets MeetsBlast(const ShieldState& state, const Shield& s, const Blast& b, ShieldWorld& world, float& dist) {
	const ShieldDef& d = state.defs[s.def];
	const bool met = b.dtype == "death_blast" ? d.structure : Enemy(b.ally, s.unit, world);
	if (d.kind != Kind::Bubble || !s.up || b.Got(s.unit) || !met) return Meets::No;
	float c[3];
	if (!Centre(state, s, world, c)) return Meets::No;
	dist = Dist3(c, b.x, b.y, b.z);
	if (dist < d.radius - HOLD_MARGIN) return Meets::Holds;
	return dist < d.radius + b.r ? Meets::Outside : Meets::No;
}

// the bubble covers what is under it from this blast by `absorbed`
void Covers(Blast& b, int32_t unit, float absorbed) {
	b.SetGot(unit, absorbed);
	b.hasOutside = true;
	auto at = std::lower_bound(b.outside.begin(), b.outside.end(), unit,
		[](const std::pair<int32_t, bool>& o, int32_t u) { return o.first < u; });
	if (at != b.outside.end() && at->first == unit) at->second = true;
	else b.outside.insert(at, {unit, true});
}

// PARITY: each bubble hit by an area damage passes its share on (lua/shield.lua:511-521, 637-663), by the amount before its armour, but not to
// one the same attacker hits in this tick (:566-575): so all of them take their hits first, and the shares go out after
struct AreaHits {
	std::vector<std::pair<int32_t, float>> spills;
	AbsorbResult Take(ShieldState& state, Shield& s, const Blast& b, float amount, int32_t step, ShieldWorld& world) {
		const bool byUnit = b.attacker != NONE;                                      // :642, only what an entity did (its launcher gone, the projectile itself: lua/sim/Projectile.lua:341-347)
		if (byUnit) GiveBackSpill(state, s, b.attacker, step);
		const float burst[3] = {b.x, b.y, b.z};
		const AbsorbResult r = Absorb(state, s, amount, b.dtype, step, false, b.attacker, world, burst, b.weapon);
		constexpr float LEAST = 1;                                                   // :644
		if (byUnit) {
			SetBy(s.directBy, b.attacker, step).step = step;
			if (amount > LEAST) spills.push_back({s.unit, amount});
		}
		return r;
	}
	void Spread(ShieldState& state, const Blast& b, int32_t step, ShieldWorld& world) {
		for (const auto& [unit, amount] : spills)
			if (Shield* s = state.Find(unit); s != nullptr) Spill(state, *s, amount, b.dtype, step, b.attacker, world);
	}
};
} // namespace

void BlastAbsorb(ShieldState& state, Blast& b, int32_t step, ShieldWorld& world) {
	AreaHits hits;
	float dist = 0;
	for (Shield& s : state.shields) {
		const Meets meets = MeetsBlast(state, s, b, world, dist);
		if (meets == Meets::No) continue;
		const AbsorbResult r = hits.Take(state, s, b, b.AmountOn(state.defs[s.def]), step, world);
		// PARITY: one that holds the centre is hurt in full as one more thing in the sphere, and spares nothing under it (CDamage.cpp:859-901)
		if (meets == Meets::Outside) Covers(b, s.unit, r.lost);
		else b.SetGot(s.unit, 0);
	}
	hits.Spread(state, b, step, world);
}

void RingAbsorb(ShieldState& state, Blast& b, float inner, int32_t step, ShieldWorld& world) {
	AreaHits hits;
	std::vector<int32_t> struck;
	float dist = 0;
	for (Shield& s : state.shields) {
		if (MeetsBlast(state, s, b, world, dist) != Meets::Outside) continue;   // one that holds the centre is in the ring's inner sphere: left out (:765-770)
		const ShieldDef& d = state.defs[s.def];
		Covers(b, s.unit, std::min(s.health, b.amount * Mult(d, b.dtype, world)));   // lua/shield.lua:473-491
		if (dist >= d.radius + inner) struck.push_back(s.unit);
	}
	// the ring strikes the bubble itself only as it first reaches it, and then, like a unit, by what the bubbles over its centre, itself
	// among them, cannot stop (moho/sim/CDamage.cpp:702-718, 764-776, 822)
	for (const int32_t unit : struck) {
		Shield* s = state.Find(unit);
		float c[3];
		if (s == nullptr || !Centre(state, *s, world, c)) continue;
		float left = b.amount;
		for (const auto& [over, outside] : b.outside) {
			const Shield* o = state.Find(over);
			float oc[3], got = 0;
			if (!outside || o == nullptr || !Centre(state, *o, world, oc) || !(Dist3(oc, c[0], c[1], c[2]) < state.defs[o->def].radius)) continue;
			b.Got(over, &got);
			left -= got;
		}
		if (left > 0) hits.Take(state, *s, b, left, step, world);
	}
	hits.Spread(state, b, step, world);
}

// Cover(b, u)
float Shelter(const ShieldState& state, const Blast& b, int32_t unit, float damage, ShieldWorld& world) {
	float p[3];
	return b.hasOutside && MidOrBase(world, unit, p) ? ShelterAt(state, b, p, damage, world) : damage;
}

float ShelterAt(const ShieldState& state, const Blast& b, const float (&p)[3], float damage, ShieldWorld& world) {
	if (b.amount <= 0 || !b.hasOutside) return damage;
	float a = 0;
	for (const auto& o : b.outside) {
		const Shield* s = state.Find(o.first);
		if (!o.second || s == nullptr) continue;
		float c[3];
		if (Centre(state, *s, world, c) && Dist3(c, p[0], p[1], p[2]) < state.defs[s->def].radius) {
			float g = 0;
			b.Got(o.first, &g);
			a = a + g;
		}
	}
	if (a <= 0) return damage;
	return damage * std::max(0.0f, b.amount - a) / b.amount;
}

bool Room(const ShieldState& state, int32_t unit, float& room, float& max) {
	const Shield* s = state.Find(unit);
	if (s == nullptr || !s->up) return false;
	const float m = state.defs[s->def].max;
	if (!(s->health < m)) return false;
	room = m - s->health;
	max = m;
	return true;
}

float TopUp(ShieldState& state, int32_t unit, float amount, int32_t step) {
	Shield* s = state.Find(unit);
	if (s == nullptr || !s->up || !(amount > 0)) return 0;
	const float add = std::min(amount, state.defs[s->def].max - s->health);
	if (add <= 0) return 0;
	s->health = s->health + add;
	if (s->health >= state.defs[s->def].max) state.Log(NoteKind::TopUpFull, *s, step);
	return add;
}

float PersonalHit(ShieldState& state, Shield& s, float amount, const std::string& dtype, int32_t step, int32_t attacker,
		ShieldWorld& world, const float* mid) {
	if (attacker == s.unit) return 0;   // CMB-011: a hit from the owner itself does nothing at all
	const ShieldDef& d = state.defs[s.def];
	const float before = s.health;
	const float took = std::min(before, amount * Mult(d, dtype, world));
	const float overkill = dtype == "FAF_AntiShield" ? 0.0f
		: std::max(0.0f, amount * world.ArmourMult(d.armour, dtype) - before);
	s.health = s.health - took;
	if (s.health <= 0) Collapse(state, s, step);
	else s.regenAt = step + state.Steps(d.regenDelay);
	LogHit(state, s, step, took, mid);
	SendHit(state, s, step, took, mid, NONE);
	return overkill;
}

CzarImpact CzarImpactOf(float dirY) {
	if (dirY > 1.0f) return CzarImpact::Top;
	if (dirY < -1.0f) return CzarImpact::Bottom;
	return CzarImpact::Side;
}

bool MeetHull(const HullDome& dome, const UnitFrame& unit, const float (&from)[3], const float (&to)[3], float (&point)[3]) {
	if (!dome.Is()) return false;
	float a = 0, b = 0, k = -1;   // |m + t d| = 1 where the dome is the unit sphere
	for (int i = 0; i < 3; ++i) {
		float m = -dome.centre[i], d = 0;
		for (int j = 0; j < 3; ++j) {
			m += (from[j] - unit.pos[j]) * unit.axis[i][j];
			d += (to[j] - from[j]) * unit.axis[i][j];
		}
		m /= dome.half[i];
		d /= dome.half[i];
		a += d * d;
		b += m * d;
		k += m * m;
	}
	const float disc = b * b - a * k;
	if (k < 0 || !(a > 0) || disc < 0) return false;
	const float t = (-b - std::sqrt(disc)) / a;
	if (t < 0 || t > 1) return false;
	for (int j = 0; j < 3; ++j) point[j] = from[j] + (to[j] - from[j]) * t;
	return true;
}

std::vector<int32_t> SphereWearers(const ShieldState& state) {
	std::vector<int32_t> out;
	for (const Shield& s : state.shields) {
		const ShieldDef& d = state.defs[s.def];
		if (s.up && (d.hull.Is() || (d.kind == Kind::PersonalBubble && d.radius > 0))) out.push_back(s.unit);
	}
	return out;
}

void Reannounce(ShieldState& state) {
	for (Shield& s : state.shields) {
		s.sentUp = s.sentStep = NONE;
		s.sentAt = 0;
	}
}

bool OffWhenCarried(Kind k) { return k != Kind::Personal; }

bool FinishesAboard(const Shield& s, int32_t f, const StepInputs& in) {
	return in.active && in.carried && !s.up && (s.shortage || (s.upAt != NONE && f < s.upAt));
}

bool NeedsReturnLevel(const Shield& s, const StepInputs& in) {
	return in.active && (!in.carried || (s.shortage && !s.up)) && in.upkeepRequested && in.powerFraction > 0 && (s.shortage || s.wantOn);
}

// GameFrame's state walk, for one shield
uint8_t StepShield(ShieldState& state, Shield& s, int32_t f, const StepInputs& in) {
	uint8_t ev = 0;
	const ShieldDef& d = state.defs[s.def];
	const bool aboard = FinishesAboard(s, f, in);
	if (!aboard && (!in.active || in.carried) && (s.up || s.upAt != NONE)) {
		if (s.up) { Down(state, s, f, in.carried ? Reason::Carried : Reason::Off); ev |= static_cast<uint8_t>(StepEvent::Down); }   // R7, R8
		// A switch or transport cannot bypass a longer collapse cooldown.
		if (!s.collapsed) s.upAt = NONE;
		s.wantOn = true;
	}
	if (!in.active || (in.carried && !aboard)) return ev;
	if (in.upkeepRequested) {
		const float frac = in.powerFraction;
		s.frac = frac;
		s.hasFrac = true;
		// eco-shield-stall: as in the original, an empty store starves the shield even while some power still comes in
		if (frac > 0 && !in.depleted) {
			if (s.decaying != NONE) { s.decaying = NONE; state.Log(NoteKind::DecayEnd, s, f); ev |= static_cast<uint8_t>(StepEvent::DecayEnd); }   // R10
			if (s.shortage || s.wantOn) {
				s.shortage = !in.returnLevel;
				if (!s.shortage) s.wantOn = true;
			}
		} else if (s.up) {   // R10: zero power, decay
			if (s.decaying == NONE) {
				s.decaying = f + state.Steps(state.DecayTime(d));
				state.Log(NoteKind::Decay, s, f);
				ev |= static_cast<uint8_t>(StepEvent::DecayStart);
			}
			const int32_t left = s.decaying - f;
			if (left <= 0) s.health = 0;
			else if (!(ev & static_cast<uint8_t>(StepEvent::DecayStart)))
				s.health = std::max(0.0f, s.health - s.health / static_cast<float>(left + 1));
			if (s.health <= 0) {
				s.decaying = NONE;
				Down(state, s, f, Reason::Drained);
				ev |= static_cast<uint8_t>(StepEvent::Down);
				s.upAt = NONE;
				s.shortage = true;
			}
		} else {
			s.shortage = true;
		}
	}
	if (!s.up && s.wantOn && !s.shortage && !in.carried) {   // aboard, power back: it goes off, no recharge (shield.lua:358-365, 884)
		s.wantOn = false;
		s.upAt = std::max(s.upAt, f + (FirstRaise(s.reason) ? 0 : state.Steps(d.drainRecharge)));   // R2, R4, R7; DS-000053
	}
	if (!s.up && s.upAt != NONE && f >= s.upAt && !s.shortage && !in.carried) {
		s.up = true;
		s.opened.clear();   // V19: the cargo is protected again
		s.reason = Reason::None;
		if (s.collapsed) { s.health = d.max; s.collapsed = false; }   // R4
		s.upAt = NONE;
		s.regenAt = f + state.Steps(d.regenDelay);   // PARITY (DS-000132): every raise waits the regeneration delay first
		state.Log(NoteKind::Up, s, f);
		ev |= static_cast<uint8_t>(StepEvent::Up);
	}
	if (s.up && !(ev & static_cast<uint8_t>(StepEvent::Up)) && s.decaying == NONE && s.health < d.max && f >= s.regenAt && d.regen > 0) {   // R6, scaled by the power fraction
		s.health = std::min(d.max, s.health + d.regen * (s.hasFrac ? s.frac : 1.0f) / static_cast<float>(state.stepsPerSecond));
		if (s.health >= d.max) { state.Log(NoteKind::Full, s, f); ev |= static_cast<uint8_t>(StepEvent::Full); }
	}
	return ev;
}

void PruneOpened(Shield& s, ShieldWorld& world) {
	if (s.opened.empty()) return;
	std::vector<int32_t> aboard;
	world.Cargo(s.unit, aboard);
	std::erase_if(s.opened, [&aboard](int32_t u) { return std::find(aboard.begin(), aboard.end(), u) == aboard.end(); });
}

void SendState(ShieldState& state, Shield& s, int32_t f) {
	const float max = state.defs[s.def].max;
	const int32_t step = max > 0 ? static_cast<int32_t>(std::floor(s.health / max * 20 + 0.5f)) : 0;   // DESIGN: the Lua's 5 % steps
	const int32_t up = s.up ? 1 : 0;
	if ((s.sentUp == up && s.sentStep == step) || f < s.sentAt + 5) return;   // DESIGN: the Lua's 5 steps
	if (!state.MaySend(f)) return;   // over the cap: still unsent, so the next step tries again
	s.sentUp = up;
	s.sentStep = step;
	s.sentAt = f;
	state.Log(NoteKind::MsgState, s, f);
	state.notes.back().amount = static_cast<float>(step) / 20;   // DESIGN: the Lua's 5 % steps
	state.notes.back().direct = s.up;
}

} // namespace KT1::Core::Shields
