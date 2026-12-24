/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core (step S21): death_blast.lua (with gamedata/spc_death.lua ForDef) as the Lua has it. No engine include.
// Correction notes: docs/engine/families/COMBAT.md section 9 (C-BLAST-*).
//
// A zone's damage type NO_TYPE stands for the Lua's nil: the armour reads it as the default type (Mult's "kinetic"), the
// shields as "ordinary" (the adapter names it). Every other value is ArmourTable::TypeIndex.

#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/Damage/AreaHit.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace KT1::Core::Damage {

constexpr int32_t NO_TYPE = -2;              // DESIGN: the Lua's nil damage type (see above)

namespace {

constexpr float ROUND = 0.5f;               // DESIGN: seconds to steps rounds half up (death_blast Beat)
constexpr float DROP_TICK_S = 0.1f;         // PARITY: the original's tick
constexpr int AXES = 3;                     // DESIGN: x, y, z
constexpr size_t TWO_FIELDS = 4, ONE_FIELDS = 2;   // DESIGN: spc_death's patterns: spc_death_blast2, spc_death_blast

// Lua tonumber on a trimmed field: false when it is not a number
bool ToNumber(std::string s, float& out) {
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
	size_t a = 0;
	while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) ++a;
	if (a == s.size()) return false;
	char* end = nullptr;
	const float v = std::strtof(s.c_str() + a, &end);
	if (end != s.c_str() + s.size()) return false;
	out = v;
	return true;
}

// splits "a,b,...,rest": `n` fields before the rest (the patterns of spc_death.lua); false when a comma is missing
bool Fields(const std::string& s, size_t n, std::vector<std::string>& out, std::string& rest) {
	out.clear();
	size_t at = 0;
	for (size_t i = 0; i < n; ++i) {
		const size_t c = s.find(',', at);
		if (c == std::string::npos) {
			if (i + 1 != n) return false;                 // the last field may end the string (",?")
			out.push_back(s.substr(at));
			rest.clear();
			return true;
		}
		out.push_back(s.substr(at, c - at));
		at = c + 1;
	}
	while (at < s.size() && (s[at] == ' ' || s[at] == '\t')) ++at;
	rest = s.substr(at);
	return true;
}

int32_t TypeOf(const std::string& t, const ArmourTable& armour) { return t.empty() ? NO_TYPE : armour.TypeIndex(t); }

// spc_death Kind; false: none (a giant that does not move and is not a crash)
bool Kind(bool giant, bool air, bool mobile, bool crashFlag, BlastKind& out) {
	if (!giant) { out = BlastKind::Death; return true; }
	if (crashFlag || air) { out = BlastKind::Crash; return true; }
	if (mobile) { out = BlastKind::Ground; return true; }
	return false;
}

DenseIndex::Slot Enter(BlastState& s, int32_t unit) {
	if (!s.marked.InRange(unit)) return DenseIndex::NONE;
	const DenseIndex::Slot slot = s.marked.SlotOf(unit);
	return slot != DenseIndex::NONE ? slot : s.marked.Add(unit);
}

bool InFlight(const BlastContext& cx, int32_t u, BlastWorld& world) {
	if (world.Air(u) == AirState::NotAircraft) return false;
	float p[3];
	if (!world.Position(u, p)) return false;
	return p[1] - std::max(world.GroundHeight(p[0], p[2]), 0.0f) > cx.params.inFlightHeight;
}

// bubbles: false for a nuclear death. PARITY: lua/sim/weapons/DeathNukeWeapon.lua:57-58 and lua/sim/NukeDamage.lua:30-31 deal it unit by unit
// (lua/sim/DamageArea.lua), "to bypass the bubble damage absorption of shields"; only the engine's own area damage asks the bubbles
void Zone(BlastRecord& entry, const BlastContext& cx, int32_t u, int32_t team, const BlastZone& z, const float (&pos)[3], float spent, bool bubbles, BlastWorld& world) {
	const int32_t shelter = !bubbles ? NONE : world.ShieldBlast(pos, z.radius, std::max(0.0f, z.damage - spent), z.damageType, u);
	const int32_t armourType = z.damageType == NO_TYPE ? cx.armour.TypeIndex("") : z.damageType;
	std::vector<int32_t> list;
	// PARITY:CDamage.cpp:850-864, COGrid.cpp:1476-1507 every unit whose collision shape the sphere touches, not only those with
	// their centre inside: a building or a giant beside the crash is hit (parity row MO8d)
	world.UnitsInBlast(pos, z.radius, list);
	for (int32_t v : list) {
		if (v == u || world.DeadUnit(v)) continue;   // cargo aboard too: the carry rule spares what is stowed
		if (!z.friendly && world.Allied(team, world.UnitTeam(v))) continue;           // DS-000259: DamageFriendly=false
		float vp[3];
		if (!world.Position(v, vp)) continue;                                       // gone in this frame
		const float dx = vp[0] - pos[0], dy = vp[1] - pos[1], dz = vp[2] - pos[2];
		const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!bubbles && d > z.radius) continue;   // PARITY: a nuclear death goes by the unit's position, not its body (lua/sim/DamageArea.lua:18)
		const UnitRules* r = cx.damage.Unit(world.UnitDef(v));
		float amount = std::max(0.0f, z.damage - spent) * cx.armour.Mult(r != nullptr ? r->armourClass : NONE, armourType);
		if (shelter != NONE) amount = world.Shelter(shelter, v, amount);             // CMB-010 R8
		auto h = std::find_if(entry.hits.begin(), entry.hits.end(), [v](const BlastVictim& x) { return x.unit == v; });
		if (h != entry.hits.end()) h->amount += amount;
		else entry.hits.push_back({v, world.UnitTeam(v), d, amount});
		if (amount > 0) {                                                              // REQ SPC-014 R5: every army
			const AreaHit area(v);
			world.AddDamage(v, amount, NONE, cx.params.weaponDef);
		}
	}
	// PARITY: wrecks and props take it too, with no armour or side asked (lua/sim/Unit.lua:1892-1896, lua/sim/DamageArea.lua:34-39,
	// lua/sim/Prop.lua:152, lua/wreckage.lua:23; moho/sim/CDamage.cpp:871-882: no army). The bubbles that shelter units shelter them too, by
	// what they took of this one blast (:888, 702-718, 903-915)
	const float whole = std::max(0.0f, z.damage - spent);
	if (whole > 0) world.DamageFeaturesInBlast(pos, z.radius, whole, cx.params.weaponDef, !bubbles, shelter);
}

void Blast(BlastState& s, const BlastContext& cx, int32_t u, int32_t def, int32_t team, const float (&pos)[3], BlastKind kind,
	int32_t step, BlastWorld& world, float spent = 0) {
	const BlastDef* e = cx.blasts.Unit(def);
	if (e == nullptr || !e->present) return;
	BlastRecord entry;
	entry.step = step; entry.unit = u; entry.unitDef = def; entry.team = team; entry.kind = kind;
	for (int i = 0; i < AXES; ++i) entry.pos[i] = pos[i];
	entry.radius = e->hasAlso ? std::max(e->zone.radius, e->also.radius) : e->zone.radius;
	entry.damage = std::max(0.0f, e->zone.damage - spent) + (e->hasAlso ? std::max(0.0f, e->also.damage - spent) : 0.0f);
	Zone(entry, cx, u, team, e->zone, pos, spent, !e->passesBubbles, world);
	if (e->hasAlso) Zone(entry, cx, u, team, e->also, pos, spent, !e->passesBubbles, world);                        // REQ SPC-014 v4 R6: the second zone adds
	if (kind != BlastKind::Death && kind != BlastKind::FallImpact) world.LogBlast(entry);   // giant units only
	if (s.keepLog) s.log.push_back(entry);
	s.lastBlast = std::move(entry);
}

void Credit(BlastState& s, const BlastContext& cx, int32_t u, int32_t def, int32_t team, int32_t attacker, int32_t attackerTeam,
	int32_t step, BlastWorld& world) {
	const bool enemy = attacker != NONE && attacker != u && attackerTeam != NONE && !world.Allied(team, attackerTeam);
	const DenseIndex::Slot slot = Enter(s, u);
	if (enemy && slot != DenseIndex::NONE) s.crashKill[slot] = {true, attacker, attackerTeam, step};
	const BlastDef* d = cx.blasts.Unit(def);
	const float mass = d != nullptr ? d->mass : 0.0f;
	if (mass > 0) world.CreditKill(u, team, enemy ? attacker : NONE, mass);   // DS-000180: any killer; its recorded damagers are paid
}

void Contact(BlastState& s, const BlastContext& cx, int32_t u, int32_t def, int32_t team, const float (&pos)[3], int32_t step,
	BlastWorld& world) {
	const DenseIndex::Slot slot = s.marked.SlotOf(u);
	if (slot == DenseIndex::NONE || !s.falling.Contains(u)) return;
	AirFallState& a = s.airFall[slot];
	if (a.contact != NONE) return;
	a.contact = step;
	CrashContact& c = s.crashContact[slot];
	c.set = true; c.step = step; c.from = a.from; c.shielded = a.shielded;
	for (int i = 0; i < AXES; ++i) c.pos[i] = pos[i];
	const BlastDef* e = cx.blasts.Unit(def);
	if (e != nullptr && e->present) Blast(s, cx, u, def, team, pos, BlastKind::FallImpact, step, world, a.shielded);
	world.CrashBurst(pos);                                                           // look (the adapter lifts it)
	if (pos[1] >= 0 && world.GroundHeight(pos[0], pos[2]) >= 0) world.Scorch(pos);
}

void QueueBlast(BlastState& s, const BlastContext& cx, int32_t u, int32_t def, int32_t team, const float (&pos)[3], BlastKind kind,
	int32_t step, int32_t n, BlastWorld& world) {
	if (n <= 0) { Blast(s, cx, u, def, team, pos, kind, step, world); return; }
	QueuedBlast q;
	q.atStep = step + n; q.unit = u; q.unitDef = def; q.team = team; q.kind = kind;
	for (int i = 0; i < AXES; ++i) q.pos[i] = pos[i];
	s.beats.push_back(q);
}

// death_blast Landing: the fall worked out step by step from the unit's place and velocity
int32_t Landing(const BlastContext& cx, int32_t u, float (&out)[3], BlastWorld& world) {
	float p[3] = {}, v[3] = {};
	world.Position(u, p);
	world.Velocity(u, v);
	const float g = cx.params.fallGravity;
	float x = p[0], y = p[1], z = p[2], vy = v[1];
	for (int32_t n = 1; n <= cx.params.landingBoundSteps; ++n) {
		const float sy = vy - ROUND * g;
		vy -= g;
		const float gy = world.GroundHeight(x + v[0], z + v[2]);
		if (y + sy <= gy) { out[0] = x + v[0]; out[1] = gy; out[2] = z + v[2]; return n; }
		x += v[0]; y += sy; z += v[2];
	}
	out[0] = x; out[1] = world.GroundHeight(x, z); out[2] = z;
	return cx.params.landingBoundSteps;
}

bool Falls(const BlastContext& cx, int32_t u, bool killed, BlastWorld& world) {   // the checks both fall starts share
	float hp = 0, mx = 0;
	if (!world.Health(u, hp, mx) || (hp > 0 && !killed)) return false;
	if (world.BeingBuilt(u) || world.Transported(u)) return false;
	// PARITY: unit/core/Unit.cpp:16295-16301, unit/CUnitMotion.cpp:1634-1680: a kill lets go of an aircraft on a pad first, and it is in the air
	// however low the pad is: it falls and blasts where it lands
	if (world.LeavePad(u)) return true;
	if (!InFlight(cx, u, world)) return false;
	return world.Air(u) != AirState::Crashing;
}

void AirFall(BlastState& s, const BlastContext& cx, const UnitDamage& d, int32_t step, BlastWorld& world) {
	const int32_t u = d.unit;
	if (!Falls(cx, u, d.killed, world)) return;
	world.CargoFall(u, d.team, d.attacker, d.attackerTeam);                          // ORD-014 R2: before the crash drops the cargo
	if (!world.StartCrash(u)) return;                                                // MOV-014 R1; not taken: it dies here (R5)
	const DenseIndex::Slot slot = Enter(s, u);
	if (slot == DenseIndex::NONE) return;
	s.crashingSince[slot] = step;
	s.airFall[slot] = {step, d.team, NONE};                                         // R6: no time limit
	world.Position(u, s.airFall[slot].prevPos);                                   // the bounce test's segment starts here
	s.falling.Insert(u);
	Credit(s, cx, u, d.unitDef, d.team, d.attacker, d.attackerTeam, step, world);
	world.SetNeutral(u);
	world.ClearBlocking(u);                                                          // R7
	world.StopOrder(u);
	world.SensorsOff(u);                                                             // R7
	const BlastDef* e = cx.blasts.Unit(d.unitDef);
	if (e != nullptr && e->shield) world.ShieldOff(u);                               // R7
	world.CrashTrail(u);                                                             // look
}

int32_t CrashingSince(const BlastState& s, int32_t u) {
	const DenseIndex::Slot slot = s.marked.SlotOf(u);
	return slot != DenseIndex::NONE ? s.crashingSince[slot] : NONE;
}

} // namespace

const char* BlastKindName(BlastKind kind) {
	switch (kind) {
		case BlastKind::Death: return "death";
		case BlastKind::Ground: return "ground";
		case BlastKind::Crash: return "crash";
		case BlastKind::Structure: return "structure";
		case BlastKind::FallImpact: return "fall-impact";
		case BlastKind::CrashWorkedOut: return "crash-worked-out";
		case BlastKind::Landed: return "landed";
	}
	return "";
}

BlastDef MakeBlastDef(const BlastDefSource& src, const DamageConfig& c, const ArmourTable& armour) {
	BlastDef d;
	d.air = (src.canFly || src.aircraft);
	d.transport = src.transport;
	d.fall = src.fallGravity > 0;
	d.shield = src.shield;
	d.mass = src.mass;
	d.beatS = src.deathBeat;
	d.delayS = src.deathDelay;
	d.forward = src.deathForward;
	d.drop = src.deathDrop * c.elmos_per_mu;
	d.builtFrom = src.deathBuiltFrom;
	// PARITY: ShieldCollider_script.lua:103: EXPERIMENTAL + TRANSPORTATION - uea0203, the gunship that can carry (a giant's fall is GiantStep's)
	d.bounces = !src.transport || src.code == "T2-AIR-GUN-A";
	const float mu = c.elmos_per_mu;
	if (src.command) { d.air = d.air && !d.crash; return d; }
	const bool giant = src.tier == c.giant_tier;
	// PARITY: a flying builder (a station's drone, a commander's pod) is a ConstructionUnit, no AirUnit (XEA3204_script.lua:14, TConstructionPodUnit.lua:10,
	// lua/sim/units/ConstructionUnit.lua:26): it dies where it is, and the crash with its DeathImpact is AirUnit.lua:104-119, 174 alone.
	// The giant that builds aircraft is an AirUnit
	if (src.canFly && src.builds && !giant) { d.air = false; return d; }
	std::vector<std::string> f;
	std::string rest;
	float n[4];
	bool two = false;
	std::string twoType;
	if (!src.deathBlast2.empty() && Fields(src.deathBlast2, TWO_FIELDS, f, rest)                                   // spc_death Two
		&& ToNumber(f[0], n[0]) && ToNumber(f[1], n[1]) && ToNumber(f[2], n[2]) && ToNumber(f[3], n[3])) {
		two = true;
		twoType = rest;
	} else if (!src.code.empty()) {
		for (const StructureBlast& s : c.structure_blasts) {
			if (s.code != src.code) continue;
			n[0] = s.inner_damage; n[1] = s.inner_radius_mu; n[2] = s.outer_damage; n[3] = s.outer_radius_mu;
			twoType = s.damage_type;
			two = true;
			break;
		}
	}
	if (two) {
		d.present = true;
		d.kind = BlastKind::Structure;
		d.zone = {n[0], n[1] * mu, TypeOf(twoType, armour)};
		d.also = {n[2], n[3] * mu, TypeOf(twoType, armour)};
		d.hasAlso = true;
		d.passesBubbles = true;   // the two-zone deaths are the original's DeathNukeWeapons, both of them
	} else if (!src.deathBlast.empty()) {
		float dmg = 0, r = 0;
		if (Fields(src.deathBlast, ONE_FIELDS, f, rest) && ToNumber(f[0], dmg) && ToNumber(f[1], r)) {
			BlastKind k;
			if (Kind(giant, false, src.mobile, src.deathCrash, k)) {
				d.present = true;
				d.kind = k;
				d.crash = k == BlastKind::Crash;
				d.zone = {dmg, r * mu, TypeOf(rest, armour)};
			}
		}
	} else if (!src.code.empty()) {
		for (const BlastByCode& b : c.blasts) {
			if (b.code != src.code) continue;
			BlastKind k;
			if (Kind(giant, src.aircraft, src.mobile, false, k)) {
				d.present = true;
				d.kind = k;
				d.crash = k == BlastKind::Crash;
				d.zone = {b.damage, b.radius_mu * mu, TypeOf(b.damage_type, armour), b.friendly};
			}
			break;
		}
	}
	d.air = d.air && !(d.present && d.crash);                                         // isAir: not a giant crash
	return d;
}

BlastParams MakeBlastParams(const DamageConfig& c, int32_t stepsPerSecond, int32_t blastWeaponDef) {
	BlastParams p;
	const float sps = static_cast<float>(std::max<int32_t>(1, stepsPerSecond));
	const float delay = c.death_delay_s >= 0 ? c.death_delay_s : c.land_death_to_wreck_s;
	p.stepsPerSecond = static_cast<int32_t>(sps);
	p.delayS = delay;
	p.beatS = c.death_blast_beat_s;
	p.beatSteps = BeatSteps(c.death_blast_beat_s, delay, p.stepsPerSecond);
	p.landingBoundSteps = static_cast<int32_t>(c.landing_bound_s * sps);
	p.weaponDef = blastWeaponDef;
	p.queryPad = c.blast_query_pad;
	p.inFlightHeight = c.in_flight_height;
	p.fallGravity = c.fall_gravity_mu_s2 * c.elmos_per_mu / (sps * sps);
	p.crashBounceRetain = c.crash_bounce_retain;
	return p;
}

int32_t BeatSteps(float beatS, float delayS, int32_t stepsPerSecond) {
	const float sps = static_cast<float>(std::max<int32_t>(1, stepsPerSecond));
	return std::max<int32_t>(0, std::min(static_cast<int32_t>(std::floor(beatS * sps + ROUND)),
		static_cast<int32_t>(std::floor(delayS * sps)) - 1));
}

int32_t BeatStepsFor(const BlastParams& p, const BlastDef* d) {
	if (d == nullptr || (d->beatS < 0 && d->delayS < 0)) return p.beatSteps;
	const float delay = d->delayS >= 0 ? d->delayS : p.delayS;
	return BeatSteps(d->beatS >= 0 ? d->beatS : p.beatS, delay, p.stepsPerSecond);
}

int32_t DropSteps(const BlastParams& p, const BlastDef& d) {
	const float g = p.fallGravity * static_cast<float>(p.stepsPerSecond * p.stepsPerSecond);   // elmos/s2
	const float seconds = (g > 0 && d.drop > 0) ? std::sqrt(2.0f * d.drop / g) : 0.0f;   // DESIGN: a free fall, h = g t^2 / 2
	const float ticks = std::max(1.0f, std::ceil(seconds / DROP_TICK_S));
	return std::max<int32_t>(1, static_cast<int32_t>(std::floor(ticks * DROP_TICK_S * static_cast<float>(p.stepsPerSecond) + ROUND)));
}

void BlastState::Init(int32_t maxUnits) {
	marked.Init(maxUnits);
	crashingSince.Init(marked, NONE);
	airFall.Init(marked);
	crashKill.Init(marked);
	crashContact.Init(marked);
	noBlast.Init(marked, uint8_t{0});
	falling.Init(maxUnits);
	beats.clear();
	falls.clear();
	lastBlast = {};
	log.clear();
	work = 0;
}

void BlastUnitCreated(BlastState& s, int32_t unit) {
	const DenseIndex::Slot slot = s.marked.SlotOf(unit);
	if (slot == DenseIndex::NONE) return;
	s.noBlast[slot] = 0;                                                             // GG.RemoveWithoutBlast[u] = nil
	s.crashKill[slot] = {};
}

// DS-000022: a giant aircraft is exempt from the bubble bounce only, not from its damage (FAF ShieldCollider: "but not
// damage"). As FAF's collider it strikes one bubble once per fall (ShieldImpacted), and its crash blast loses what the
// shield took. Here: the first bubble whose surface its fall crosses, in or out. `to`, when given,
// is the worked-out landing (a dead giant's fall is not stepped): its whole path is tested now. A crashing giant with a
// fall of its own is stepped in RunBlasts instead. PARITY: the original's collider is tested by the way it moves in a tick
// (faf-re projectile/Projectile.cpp:1600-1671), so a fall that starts in a bubble and stays in it does not strike it.
void GiantShieldStrike(BlastState& s, const BlastDef& e, int32_t u, BlastWorld& world, const float* to) {
	const DenseIndex::Slot slot = Enter(s, u);
	float p[3];
	if (slot == DenseIndex::NONE || !world.Position(u, p)) return;
	AirFallState& a = s.airFall[slot];
	for (int i = 0; i < AXES; ++i) a.prevPos[i] = p[i];
	a.shielded = 0;
	if (to != nullptr) {
		const float end[3] = {to[0], to[1], to[2]};
		a.shielded = world.CrashCross(u, p, end, e.zone.damage);
	}
	a.bounced = a.shielded > 0;                                                    // for a giant: it has struck (once only)
}

static bool GiantStep(AirFallState& a, const float (&p)[3], float damage, int32_t u, BlastWorld& world) {
	if (!a.bounced) {
		const float take = world.CrashCross(u, a.prevPos, p, damage);
		if (take > 0) { a.shielded = take; a.bounced = true; }
	}
	for (int i = 0; i < AXES; ++i) a.prevPos[i] = p[i];
	return a.bounced;
}

float TakeGiantShielded(BlastState& s, int32_t u) {
	const DenseIndex::Slot slot = s.marked.SlotOf(u);
	if (slot == DenseIndex::NONE || s.falling.Contains(u)) return 0;
	const float spent = s.airFall[slot].shielded;
	s.airFall[slot].shielded = 0;
	return spent;
}

void MarkNoBlast(BlastState& s, int32_t unit) {
	const DenseIndex::Slot slot = Enter(s, unit);
	if (slot != DenseIndex::NONE) s.noBlast[slot] = 1;
}

void BlastUnitDamaged(BlastState& s, const BlastContext& cx, const UnitDamage& d, int32_t step, BlastWorld& world) {
	const BlastDef* e = cx.blasts.Unit(d.unitDef);
	if (e == nullptr) return;
	if (e->air && !d.paralyzer && CrashingSince(s, d.unit) == NONE) { AirFall(s, cx, d, step, world); return; }
	if (!(e->present && e->crash) || d.paralyzer || CrashingSince(s, d.unit) != NONE || !e->fall) return;
	if (!Falls(cx, d.unit, d.killed, world)) return;
	world.CargoFall(d.unit, d.team, d.attacker, d.attackerTeam);                     // ORD-014 R2
	world.StartCrash(d.unit);                                                        // MOV-014 R1
	const DenseIndex::Slot slot = Enter(s, d.unit);
	if (slot == DenseIndex::NONE) return;
	s.crashingSince[slot] = step;
	GiantShieldStrike(s, *e, d.unit, world, nullptr);                                // DS-000022
	s.giants.Insert(d.unit);                                                         // DS-000022: stepped in RunBlasts
	Credit(s, cx, d.unit, d.unitDef, d.team, d.attacker, d.attackerTeam, step, world);
	world.SetNeutral(d.unit);                                                        // CMB-008 R5: no longer a target
	world.ClearBlocking(d.unit);
	world.StopOrder(d.unit);
}

void BlastUnitDestroyed(BlastState& s, const BlastContext& cx, const UnitDeath& d, int32_t step, BlastWorld& world) {
	const int32_t u = d.unit;
	const DenseIndex::Slot slot = s.marked.SlotOf(u);
	if (slot != DenseIndex::NONE && s.falling.Contains(u)) {
		if (s.airFall[slot].contact == NONE) {                                        // the engine's crash: ground contact
			float p[3];
			if (world.Position(u, p)) Contact(s, cx, u, d.unitDef, d.team, p, step, world);
		}
		s.airFall[slot] = {};
		s.crashingSince[slot] = NONE;
		s.falling.Erase(u);
		return;                                                                       // R7: the crash blast was its death blast
	}
	const BlastDef* e = cx.blasts.Unit(d.unitDef);
	if (e == nullptr || !e->present) return;
	const int32_t fell = slot != DenseIndex::NONE ? s.crashingSince[slot] : NONE;
	if (slot != DenseIndex::NONE) s.crashingSince[slot] = NONE;
	s.giants.Erase(u);
	if (slot != DenseIndex::NONE && s.noBlast[slot] != 0) { s.noBlast[slot] = 0; return; }
	if (world.CargoNoBlast(u, d.weaponDef)) return;                                  // ORD-014 v3 R2, R4
	if (d.removal) return;
	// a finished unit only, unless its def blasts half built (PARITY: units/UAL0401/UAL0401_Script.lua:163-169)
	if (world.BuildProgress(u) < e->builtFrom || (e->builtFrom >= 1 && world.BeingBuilt(u))) return;
	float p[3];
	if (!world.Position(u, p)) return;
	// PARITY: lua/sim/units/AirUnit.lua:181-183, 240-242: on the ground (layer not Air) an aircraft dies like a tank, and Unit.lua:1627-1642
	// deals only a weapon labelled DeathWeapon, which none of the original's aircraft has: its DeathImpact is for the crash (AirUnit.lua:104-119).
	// A transport (TRANSPORTATION) takes the crash's way wherever it dies. Cargo that dies with its carrier is settled above (CargoNoBlast).
	// The engine tells a dying unit to stop before it reports the death, and a landed aircraft then reads as told to go up (L21991): it is on the ground
	const AirState air = world.Air(u);
	const bool grounded = air == AirState::Landed || (air == AirState::Rising && !InFlight(cx, u, world));
	const bool landed = e->air && grounded && !world.Transported(u);
	if (landed && !e->transport) return;
	if (!e->crash) {
		float dir[2];
		if (e->forward != 0 && world.Facing(u, dir)) { p[0] += e->forward * dir[0]; p[2] += e->forward * dir[1]; }   // DEATH-FORWARD
		if (e->kind == BlastKind::Death || (e->kind == BlastKind::Ground && e->beatS >= 0))   // 13-022: a giant waits its own beat
			// PARITY: AirUnit.lua:216-218, ShieldCollider_script.lua:42-55, 84-95: a landed transport does not fall (CUnitMotion.cpp:3915,
			// 1866-1882); a projectile let go at its bone 0 does, and its contact is the crash. INFERENCE: the count of ticks, not measured
			QueueBlast(s, cx, u, d.unitDef, d.team, p, e->kind, step, landed ? DropSteps(cx.params, *e) : BeatStepsFor(cx.params, e), world);   // CMB-008 R5
		else Blast(s, cx, u, d.unitDef, d.team, p, e->kind, step, world);                                   // SPC-014 R2, R5
	} else if (fell != NONE || d.aircraftCrashed) {
		Blast(s, cx, u, d.unitDef, d.team, p, BlastKind::Crash, step, world, TakeGiantShielded(s, u));      // R3: where it landed; DS-000022
	} else if (InFlight(cx, u, world)) {
		QueuedBlast q;
		q.atStep = step + Landing(cx, u, q.pos, world);                                                     // R3, no fall of its own
		q.unit = u; q.unitDef = d.unitDef; q.team = d.team; q.kind = BlastKind::CrashWorkedOut;
		s.falls.push_back(q);
		GiantShieldStrike(s, *e, u, world, q.pos);                                                          // DS-000022
	}
	// PARITY:lua.nx2 lua/sim/units/AirUnit.lua:181-183 a giant aircraft killed on the ground dies like a tank, with no crash and so no
	// blast (row MO8d; none of the original's three is a transport). It was BlastKind::Landed
}

void RunBlasts(BlastState& s, const BlastContext& cx, int32_t step, BlastWorld& world) {
	// in queue order (a chain goes off in sequence); a blast queued meanwhile is visited too and kept, as ipairs does
	if (!s.beats.empty()) {
		std::vector<QueuedBlast> keep;
		for (size_t i = 0; i < s.beats.size(); ++i) {
			const QueuedBlast b = s.beats[i];
			if (step >= b.atStep) Blast(s, cx, b.unit, b.unitDef, b.team, b.pos, b.kind, step, world);
			else keep.push_back(b);
		}
		s.beats = std::move(keep);
	}
	if (!s.giants.Empty()) {                                                          // DS-000022: a bubble met mid-fall
		const std::vector<int32_t> due(s.giants.begin(), s.giants.end());
		for (int32_t u : due) {
			const DenseIndex::Slot slot = s.marked.SlotOf(u);
			if (slot == DenseIndex::NONE || s.crashingSince[slot] == NONE || !world.ValidUnit(u) || world.DeadUnit(u)) { s.giants.Erase(u); continue; }
			const BlastDef* e = cx.blasts.Unit(world.UnitDef(u));
			float p[3];
			if (e == nullptr || !world.Position(u, p)) continue;
			GiantStep(s.airFall[slot], p, e->zone.damage, u, world);
		}
	}
	if (!s.falling.Empty()) {                                                         // MOV-014 R4: water contact
		const std::vector<int32_t> due(s.falling.begin(), s.falling.end());
		for (int32_t u : due) {
			const DenseIndex::Slot slot = s.marked.SlotOf(u);
			if (slot == DenseIndex::NONE || !s.falling.Contains(u)) continue;
			if (!world.ValidUnit(u) || world.DeadUnit(u)) { s.airFall[slot] = {}; s.falling.Erase(u); continue; }
			if (s.airFall[slot].contact != NONE) continue;
			float p[3];
			if (!world.Position(u, p)) continue;
			const BlastDef* e = cx.blasts.Unit(world.UnitDef(u));
			AirFallState& a = s.airFall[slot];
			if (!a.bounced && e != nullptr && e->present) {                       // MOV-014: crossing a bubble surface bounces it, once
				const float remaining = std::max(0.0f, e->zone.damage - a.shielded);   // capped by the crash damage left
				const float take = e->bounces ? world.CrashBounce(u, a.prevPos, p, remaining, cx.params.crashBounceRetain)
					: world.CrashCross(u, a.prevPos, p, remaining);
				if (take > 0) {
					a.bounced = true;
					a.shielded += take;
					world.Position(u, p);                                         // the bounce set it on the surface
				}
			}
			for (int i = 0; i < AXES; ++i) a.prevPos[i] = p[i];
			if (p[1] <= 0 && world.GroundHeight(p[0], p[2]) < 0) {
				const float at[3] = {p[0], 0.0f, p[2]};
				Contact(s, cx, u, world.UnitDef(u), s.airFall[slot].team, at, step, world);
				world.Destroy(u);                                                         // R7: death delay and wreck from here
			}
		}
	}
	if (s.falls.empty()) return;
	s.work += 1;
	std::vector<QueuedBlast> keep;
	for (size_t i = 0; i < s.falls.size(); ++i) {
		const QueuedBlast p = s.falls[i];
		if (step >= p.atStep) Blast(s, cx, p.unit, p.unitDef, p.team, p.pos, BlastKind::CrashWorkedOut, step, world, TakeGiantShielded(s, p.unit));
		else keep.push_back(p);
	}
	s.falls = std::move(keep);
}

} // namespace KT1::Core::Damage
