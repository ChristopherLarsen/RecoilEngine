/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: command units (unit_cmd_core, unit_cmd_shot, unit_cmd_move, unit_cmd_death): what the rule keeps, and its arithmetic. No engine include.

#ifndef KT1_CORE_COMMANDER_STATE_H
#define KT1_CORE_COMMANDER_STATE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/Economy/TickPay.h"
#include "Game/KT1/Core/Projectiles/HitBox.h"

namespace KT1::Core::Commander {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: the save's format (3: a def's tier 4 flag and size). Older saves are refused
constexpr int32_t NONE = -1;           // DESIGN: no unit, no frame, not seen yet

struct Def {                           // a unit def
	bool command = false, mobile = false, structure = false;
	bool experimental = false;             // a land mobile tier 4 unit: the overcharge sizes its shot to it from afar (OverchargeProjectile)
	float size = 0;                        // the smaller footprint side, elmos
	float deathScale = 1, regen = 0;
	int32_t ship = NONE;                   // the faction dropship's def (customParam drop_ship), else NONE: the pod
	template<class A> void Walk(A& a) { a(command, mobile, structure, experimental, size, deathScale, regen, ship); }
};
struct Arrival {                       // CMD-001, CMD-003, CMD-009, CMD-010, CMD-011; elmos, steps
	float hidden = 0, arrival = 0, storesDelay = 0, podDrop = 0, podDef = NONE, boxX = 0, boxY = 0, boxZ = 0;
	float massStore = 0, energyStore = 0, baseMass = 0, baseEnergy = 0, vision = 0, waterVision = 0, tick = 1, refTick = 0;
	template<class A> void Walk(A& a) {
		a(hidden, arrival, storesDelay, podDrop, podDef, boxX, boxY, boxZ);
		a(massStore, energyStore, baseMass, baseEnergy, vision, waterVision, tick, refTick);
	}
};
struct HitBox { float x = 0, y = 0, z = 0, midX = 0, midY = 0, midZ = 0; };   // full size and centre in the unit's frame, elmos
// CMD-003 R1. PARITY: the original builds each command unit's box from its own blueprint, SizeX, SizeY, SizeZ, centred at CollisionOffset plus half
// of SizeY. customParams.cmd_box ("sx sy sz mx my mz", the form of hit_land) gives it; without a valid one the box is the shared size, resting on the
// ground. Read from the def when the unit is made; the box itself is saved with the unit, so the rule's save does not change.
template<class Params> HitBox HitBoxOf(const Params& params, const Arrival& v) {
	const auto it = params.find("cmd_box");
	float s[3], m[3];
	if (it != params.end() && Projectiles::ParseHitLand(it->second, s, m)) return {s[0], s[1], s[2], m[0], m[1], m[2]};
	return {v.boxX, v.boxY, v.boxZ, 0.0f, v.boxY / 2.0f, 0.0f};   // DESIGN: half the box's height
}
struct Shot {                          // CMD-005
	float weapon = NONE, period = 0, radius = 0, detect = 0, range = 0, minStored = 0, dmgMin = 0, dmgMax = 0;
	float fraction = 0, perDamage = 1, vsStructure = 0, vsCommand = 0, slack = 0;   // slack: elmos the search reaches further
	template<class A> void Walk(A& a) {
		a(weapon, period, radius, detect, range, minStored, dmgMin, dmgMax);
		a(fraction, perDamage, vsStructure, vsCommand, slack);
	}
};
struct Move {                          // T51
	float direct = 0, radius = 0, arrival = 0, behind = 0, giveUp = 0;
	template<class A> void Walk(A& a) { a(direct, radius, arrival, behind, giveUp); }
};
struct Death {                         // CMD-012
	float rIn = 0, rOut = 0, dIn = 0, dOut = 0, weapon = NONE, elmosPerMu = 1;
	template<class A> void Walk(A& a) { a(rIn, rOut, dIn, dOut, weapon, elmosPerMu); }
};
struct Values {
	Arrival arrival;
	Shot shot;
	Move move;
	Death death;
	template<class A> void Walk(A& a) { a(arrival, shot, move, death); }
};
// The hidden-selection bridge forwards a player's click as a script
// command. Ordinary scenario orders (player -1) bypass the input lock.
inline bool PlayerOrder(bool bridge, int32_t player, bool fromLua) {
	return bridge || (player >= 0 && !fromLua);
}

// CMD-001: the original blocks a player's command queue for the whole warp-in (CommanderWarpDelay, then
// PlayCommanderWarpInEffect unblocks after the arrival), so player orders wait for hidden + arrival steps.
inline float OrderLock(const Arrival& v) { return v.hidden + v.arrival; }

struct Unit {
	int32_t born = 0, team = 0, pod = NONE, under = NONE;   // under: 0, 1, NONE: not looked yet
	bool arriving = false, atStart = false, dead = false;
	float regen = 0, podGround = 0;
	int32_t ship = NONE;                // the dropship's def while one carries this unit
	float startX = 0, startZ = 0;       // where the ship sits (world); the commander ends on the start point
	float bayX = 0, bayZ = 0, rampX = 0, rampZ = 0, endX = 0, endZ = 0;   // the walk: bay, ramp foot, start point
	bool AcceptsOrder(int32_t frame, float hidden, bool player) const {
		return !arriving || !player || static_cast<float>(frame - born) >= hidden;
	}
	void SetArrival(int32_t frame, bool prebuilt) {
		born = frame;
		atStart = frame == 0;   // starting stores also apply to prebuilt armies
		arriving = atStart && !prebuilt;
	}
	template<class A> void Walk(A& a) { a(born, team, pod, under, arriving, atStart, dead, regen, podGround, ship, startX, startZ, bayX, bayZ, rampX, rampZ, endX, endZ); }
};

// the dropship's arrival (docs/plans/dropship-arrival.md): frames after the unit's creation
struct Key { float t = 0, v = 0; };
inline float Sample(const std::vector<Key>& k, float t) {   // linear between keys, held at the ends
	if (k.empty()) return 0;
	if (t <= k.front().t) return k.front().v;
	for (size_t i = 1; i < k.size(); ++i) {
		if (t > k[i].t) continue;
		const float span = k[i].t - k[i - 1].t;
		return span > 0 ? k[i - 1].v + (k[i].v - k[i - 1].v) * (t - k[i - 1].t) / span : k[i].v;
	}
	return k.back().v;
}
struct ShipPlan {
	int32_t start = 0, land = 0, out = 0, release = 0, takeoff = 0;
	// release: the old pod's end (hidden + arrival); the doors open before it, the commander walks out in the hold
	static ShipPlan Of(float hidden, float arrival, float descendS, float openS, float holdS, float clipS, float fps) {
		const auto fr = [fps](float s) { return static_cast<int32_t>(std::lround(s * fps)); };
		ShipPlan p;
		p.release = static_cast<int32_t>(std::lround(hidden + arrival));
		p.land = std::max<int32_t>(1, p.release - fr(openS + holdS));
		p.out = std::min(p.release, p.land + fr(openS));
		p.start = std::max<int32_t>(1, p.land - fr(descendS));
		p.takeoff = std::max(p.release, p.land + fr(clipS));
		return p;
	}
	float Height(int32_t age, float drop) const {   // above the ground while descending
		if (age >= land || land <= start) return 0;
		return drop * static_cast<float>(land - age) / static_cast<float>(land - start);
	}
};
// The long arrival (owner 2027-01-01, QA/2027-01-01/commander-arrival/PLAN.md and POLISH-REQUEST.md): its beats in seconds, the same for
// every race. Config arrival_full, mod option arrival_full; without it the short ShipPlan above runs, unchanged.
struct Beats {
	float descend = 0;   // from its first sight to the ground
	float brake = 0;     // before touchdown: it slows its fall
	float level = 0;     // before touchdown: it is level, faces the way it lands and comes straight down (Flight.h)
	float open = 0;      // before touchdown: all its doors begin to open, open at touchdown
	float walk = 0;      // from touchdown until the commander stands on the start point, free to go
	float clear = 0;     // from touchdown until the commander is clear of the ship
	float shut = 0;      // then the ramp comes in and the doors close
	float spool = 0;     // the engines run up, until lift-off
	float ready = 0;     // from doors shut to lift-off
	float lift = 0;
	float settle = 0;    // the engines fall back to idle after touchdown
	static std::optional<Beats> Of(const std::vector<float>& v) {
		constexpr size_t COUNT = 11;
		if (v.size() != COUNT) return std::nullopt;
		for (const float s : v) if (!(s > 0)) return std::nullopt;
		const Beats b{v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10]};
		const bool fits = b.brake <= b.descend && b.level < b.descend && b.open <= b.level && b.clear <= b.walk && b.settle <= b.clear
			&& b.spool <= b.shut + b.ready;
		return fits ? std::optional<Beats>(b) : std::nullopt;
	}
};
struct LongPlan {
	// frames after the unit's creation, each on a tenth of a second: a step at 30 and at 10 steps a second
	int32_t start = 0, brake = 0, level = 0, open = 0, land = 0, idle = 0, clear = 0, release = 0, shut = 0, spool = 0, takeoff = 0, lifted = 0;
	static LongPlan Of(const Beats& b, int32_t fps) {
		const int32_t tenth = std::max<int32_t>(1, fps / 10);
		const auto fr = [tenth](float s) { return std::max<int32_t>(1, static_cast<int32_t>(std::lround(s * 10.0f))) * tenth; };
		LongPlan p;
		p.start = tenth;
		p.land = p.start + fr(b.descend);
		p.brake = std::max(p.start, p.land - fr(b.brake));
		p.level = p.land - fr(b.level);
		p.open = p.land - fr(b.open);
		p.idle = p.land + fr(b.settle);
		p.clear = p.land + fr(b.clear);
		p.release = p.land + fr(b.walk);
		p.shut = p.clear + fr(b.shut);
		p.takeoff = p.shut + fr(b.ready);
		p.spool = p.takeoff - fr(b.spool);
		p.lifted = p.takeoff + fr(b.lift);
		return p;
	}
	static float Part(int32_t age, int32_t from, int32_t to) {
		return to > from ? std::clamp(static_cast<float>(age - from) / static_cast<float>(to - from), 0.0f, 1.0f) : (age >= to ? 1.0f : 0.0f);
	}
	// above the ground: an even fall, then braked softly to TOUCH of its speed at the ground; flying away slowly, then faster and faster
	float Height(int32_t age, float drop, float climb) const {
		constexpr float TOUCH = 0.05f;   // DESIGN
		if (age < land) {
			const float even = static_cast<float>(brake - start), slow = static_cast<float>(land - brake);
			const float speed = drop / (even + slow * (1.0f + TOUCH) * 0.5f);
			const float x = Part(age, brake, land);   // the speed falls as x x (3 - 2 x); this is what is left of its way
			const float braked = slow * ((1.0f - x) - (1.0f - TOUCH) * (0.5f - x * x * x + x * x * x * x * 0.5f));
			return speed * (braked + static_cast<float>(std::max(0, brake - std::max(age, start))));
		}
		if (age <= takeoff) return 0;
		const float u = static_cast<float>(age - takeoff) / static_cast<float>(lifted - takeoff);   // goes on past the beat, until the ship is out of sight
		return climb * 0.5f * (u * u + u * u * u);
	}
	// seconds into the clip CargoBay, which opens everything in its first half and shuts it in its second. lead: the clip's wait
	// before the first piece moves, and after the last one stands; rest: where the first half comes to rest
	float DoorTime(int32_t age, float seconds, float lead, float rest) const {
		if (age < clear) return lead + (rest - lead) * Part(age, open, land);
		return seconds - rest + (rest - lead) * Part(age, clear, shut);
	}
};
// when the first piece of a clip that opens in its first half and shuts in its second begins to move, and when the last one is open
template<class Tracks> void OpenSpan(const Tracks& tracks, float seconds, float& lead, float& rest) {
	constexpr float STEP = 0.02f, SHARE = 0.01f;   // DESIGN: seconds; of a piece's way
	const float half = seconds * 0.5f;
	const int32_t steps = static_cast<int32_t>(half / STEP);
	lead = half;
	rest = 0.0f;
	for (const auto& t : tracks) {
		const float shut = Sample(t.keys, 0.0f), open = Sample(t.keys, half), least = std::fabs(open - shut) * SHARE;
		if (!(least > 0.0f)) continue;
		for (int32_t i = 0; i <= steps; ++i) {
			const float at = STEP * static_cast<float>(i), v = Sample(t.keys, at);
			if (std::fabs(v - shut) <= least) continue;
			lead = std::min(lead, std::max(0.0f, at - STEP));
			if (std::fabs(v - open) > least) rest = std::max(rest, std::min(half, at + STEP));
		}
	}
	if (rest <= lead) { lead = 0.0f; rest = half; }
}
// The walk out of a dropship, in the ship's model frame (elmos, +z forward): from the bay down the ramp to its foot, then
// `away` further on the same heading. End: where the commander stops (the start point); the ship sits at -end from it.
struct Ramp {
	float bayX = 0, bayZ = 0, footX = 0, footZ = 0, endX = 0, endZ = 0;
	// inside: how far behind the hinge the walk begins, straight back from the ramp
	static Ramp Of(float bayX, float bayZ, float footX, float footZ, float away, float inside = 0.0f) {
		Ramp r{bayX, bayZ, footX, footZ, footX, footZ};
		float dx = footX - bayX, dz = footZ - bayZ, n = std::sqrt(dx * dx + dz * dz);
		if (n <= 0) { dx = footX; dz = footZ; n = std::sqrt(dx * dx + dz * dz); }   // no bay: out from the centre
		if (n <= 0) { dx = 0; dz = 1; n = 1; }
		r.endX = footX + dx / n * away;
		r.endZ = footZ + dz / n * away;
		r.bayX -= dx / n * inside;
		r.bayZ -= dz / n * inside;
		return r;
	}
	// how far above the ground the commander stands at u: the bay floor's height `top` as far as the hinge, nothing from the foot on
	float Rise(float u, float top, float inside = 0.0f) const {
		const float a = DetMath::Dist2(footX - bayX, footZ - bayZ), b = DetMath::Dist2(endX - footX, endZ - footZ);
		const float d = std::clamp(u, 0.0f, 1.0f) * (a + b);
		if (d <= inside) return top;
		return d < a ? top * (1.0f - (d - inside) / (a - inside)) : 0.0f;
	}
	// the point at u (0: bay, 1: end), at an even pace along bay -> foot -> end
	void At(float u, float& x, float& z) const {
		const float a = DetMath::Dist2(footX - bayX, footZ - bayZ), b = DetMath::Dist2(endX - footX, endZ - footZ);
		float d = std::clamp(u, 0.0f, 1.0f) * (a + b);
		if (d <= a && a > 0) { x = bayX + (footX - bayX) * d / a; z = bayZ + (footZ - bayZ) * d / a; return; }
		d -= a;
		x = b > 0 ? footX + (endX - footX) * d / b : footX;
		z = b > 0 ? footZ + (endZ - footZ) * d / b : footZ;
	}
};
// model (x left, z forward) to world offsets for a unit facing (fx, fz) with right (rx, rz)
inline void ModelToWorld(float mx, float mz, float fx, float fz, float rx, float rz, float& wx, float& wz) {
	wx = fx * mz - rx * mx;
	wz = fz * mz - rz * mx;
}
// The dropship's turn (playtest 1257 bug 4): the front (fx, fz) of a unit whose model direction (mx, mz) (x left, z forward)
// points along the world direction (tx, tz); the unit's right is then (-fz, fx). Any lengths; the front has unit length.
// The model's own door direction is turned, never the mesh: a side door (A) gets a ship side-on, a nose ramp a ship nose-on.
inline void AimModel(float mx, float mz, float tx, float tz, float& fx, float& fz) {
	const float m = std::sqrt(mx * mx + mz * mz), t = std::sqrt(tx * tx + tz * tz);
	if (m <= 0 || t <= 0) { fx = tx; fz = t > 0 ? tz : 1; if (t > 0) { fx /= t; fz /= t; } return; }
	mx /= m; mz /= m; tx /= t; tz /= t;
	fz = tz * mz + tx * mx;   // (fz + i fx) = (tz + i tx) / (mz + i mx)
	fx = tx * mz - tz * mx;
}
// The ways the commander may walk out of its dropship, best first (DESIGN, playtest 1257 bug 4: the ship lands just north
// of the start point, its door south, and the commander walks south onto it): south, then away from south in 1/16 turns,
// clockwise before anticlockwise, north last. Engine headings: 16 bits a turn, 0 = +z (south), 16384 = +x (east).
constexpr int32_t WALK_STEPS = 16;   // DESIGN
inline std::vector<int32_t> WalkHeadings() {
	std::vector<int32_t> out{0};
	const int32_t step = 65536 / WALK_STEPS;
	for (int32_t k = 1; k < WALK_STEPS / 2; ++k) { out.push_back(k * step); out.push_back(-k * step); }
	out.push_back(-32768);
	return out;
}
// the first way with nothing in it, else the least blocked one, the earlier on a tie ("the nearest clear spot")
inline size_t PickWalk(const std::vector<int32_t>& blocked) {
	size_t best = 0;
	for (size_t i = 0; i < blocked.size(); ++i) {
		if (blocked[i] == 0) return i;
		if (blocked[i] < blocked[best]) best = i;
	}
	return best;
}
// DESIGN (bug 4): the walk takes the first WALK_SHARE of the hold; the commander then turns on the start point to the
// heading it is given at match start, and is there, facing that way, when the arrival ends.
constexpr float WALK_SHARE = 0.75f;
inline float WalkPart(float u) { return std::clamp(u / WALK_SHARE, 0.0f, 1.0f); }
inline float TurnPart(float u) { return std::clamp((u - WALK_SHARE) / (1.0f - WALK_SHARE), 0.0f, 1.0f); }
// a heading between `from` (u 0) and `to` (u 1) the short way round, in engine units
inline int32_t TurnHeading(int32_t from, int32_t to, float u) {
	int32_t d = (to - from) % 65536;
	if (d > 32767) d -= 65536;
	if (d < -32768) d += 65536;
	int32_t h = from + static_cast<int32_t>(std::lround(static_cast<float>(d) * std::clamp(u, 0.0f, 1.0f)));
	h = ((h + 32768) % 65536 + 65536) % 65536 - 32768;
	return h;
}

struct Shell {
	int32_t team = 0, target = NONE;
	bool ground = false, paid = false;
	template<class A> void Walk(A& a) { a(team, target, ground, paid); }
};
struct Direct {                        // a short move driven by its goal
	float x = 0, y = 0, z = 0;
	int32_t since = 0;
	template<class A> void Walk(A& a) { a(x, y, z, since); }
};
// What an arriving command unit shows: nothing, or (walking out of its dropship) itself but not yet clickable.
struct ArrivalLook { int32_t unit = NONE; bool hidden = true; };
struct State {
	Values values;
	std::map<int32_t, Def> defs;
	std::map<int32_t, Unit> units;
	std::map<int32_t, Shell> shells;       // by projectile
	std::map<int32_t, int32_t> inFlight;   // by team
	std::map<int32_t, int32_t> lastShot;   // by unit
	std::map<int32_t, int32_t> automatic;  // by unit: 1
	std::map<int32_t, Direct> direct;
	template<class A> void Walk(A& a) { a(values, defs, units, shells, inFlight, lastShot, automatic, direct); }
	// The engine does not save the hidden and unselectable flags: after a load at `frame` these are set again.
	// `shipOut(def)`: the age at which a dropship lets its commander out.
	template<class F> std::vector<ArrivalLook> ArrivalLooks(int32_t frame, const F& shipOut) const {
		std::vector<ArrivalLook> out;
		for (const auto& [id, c] : units) {
			if (c.dead || !c.arriving) continue;
			const bool walking = c.ship != NONE && c.pod != NONE && frame - c.born >= shipOut(c.ship);
			out.push_back({id, !walking});
		}
		return out;
	}
	std::vector<int32_t> Carriers() const {   // the pods and dropships in the world, never clickable (a ship stays for its takeoff)
		std::vector<int32_t> out;
		for (const auto& [id, c] : units) if (!c.dead && c.pod != NONE) out.push_back(c.pod);
		return out;
	}
	const Def* DefOf(int32_t def) const;
	bool IsCommand(int32_t def) const;
	bool Begin(int32_t projectile, int32_t team, int32_t target);
	int32_t Claim(int32_t projectile);     // marks the shell resolved: its army's share count, or 0 if resolved or unknown
	void Uncount(int32_t team);            // a resolved shell's energy is paid, or will never be: it leaves the count
	int32_t Release(int32_t projectile);   // Claim, and out of the count at once
	void ForgetTarget(int32_t unit);
};
// Who fired each special shot in the air (CO19). PARITY (OverchargeProjectile OnImpact): a shot whose shooter is gone when it lands
// does no damage and takes no energy. Gone is not killed: a dead unit stays until its death thread ends.
struct Shooter {
	int32_t unit = NONE, gone = NONE;   // gone: the step from which it no longer counts; NONE: it lives
	template<class A> void Walk(A& a) { a(unit, gone); }
};
struct Shooters {
	std::map<int32_t, Shooter> shots;   // by projectile
	template<class A> void Walk(A& a) { a(shots); }
	void Fired(int32_t projectile, int32_t unit) { shots[projectile] = {unit, NONE}; }
	void Drop(int32_t projectile) { shots.erase(projectile); }
	bool Waits(int32_t unit) const {    // the unit has a shot in the air
		return std::any_of(shots.begin(), shots.end(), [unit](const auto& s) { return s.second.unit == unit; });
	}
	// The unit counts until `step`; the earlier step stays, so a later unit with the same id changes nothing.
	void Lost(int32_t unit, int32_t step) {
		for (auto& [id, s] : shots)
			if (s.unit == unit && (s.gone == NONE || step < s.gone)) s.gone = step;
	}
	bool Counts(int32_t projectile, int32_t step) const {   // a shot of an older save has no shooter on record and counts
		const auto it = shots.find(projectile);
		return it == shots.end() || it->second.gone == NONE || step < it->second.gone;
	}
};
// How long a killed command unit or deputy still counts, in steps. PARITY (CommandUnit DeathThreadDestructionWaitTime 2 s, after Unit's
// DestructionExplosionWaitDelay, drawn from 0 to 0.5 s; the scripts wait whole ticks, at least one). draw: 0 to 1, without 1
inline int32_t ShooterStays(float draw, int32_t stepsPerSecond) {
	constexpr int32_t TICKS_PER_SECOND = 10, STAY = 20, DELAY = 5;   // PARITY: ticks: a second, the wait and the most of the delay
	const int32_t delay = std::max<int32_t>(1, static_cast<int32_t>(draw * static_cast<float>(DELAY)));
	return (STAY + delay) * stepsPerSecond / TICKS_PER_SECOND;
}

// The energy of a shell that has landed, not yet paid. PARITY:EC4a lua OverchargeProjectile.lua:143-160: an economy event of no
// time, so one 0.1 s tick (Economy/TickPay.h); the army's count of shells and the kill of a shielded unit wait until it is paid.
struct Drain {
	int32_t unit = NONE, team = 0;       // who pays
	float cost = 0, rest = 0, pending = 0;
	int32_t target = NONE, weapon = 0;   // the unit that dies once it is paid and its bubble is down; NONE: none
	int32_t gone = NONE;                 // the step from which the payer no longer pays, as Shooter's; NONE: it lives
	template<class A> void Walk(A& a) { a(unit, team, cost, rest, pending, target, weapon, gone); }
};
struct Drains {
	std::map<int32_t, Drain> open;       // by number, in the order the shells landed
	int32_t next = 1;
	template<class A> void Walk(A& a) { a(open, next); }
	void Add(const Drain& d) { open[next++] = d; }
	bool Waits(int32_t unit) const {   // the unit still pays one
		return std::any_of(open.begin(), open.end(), [unit](const auto& d) { return d.second.unit == unit; });
	}
	// a killed payer pays until `step`, as its shell in the air counts until then (CO19); the earlier step stays
	void Lost(int32_t unit, int32_t step) {
		for (auto& [n, d] : open)
			if (d.unit == unit && (d.gone == NONE || step < d.gone)) d.gone = step;
	}
	void ForgetTarget(int32_t unit) {   // it died by other means: its id may come again
		for (auto& [n, d] : open)
			if (d.target == unit) d.target = NONE;
	}
	static bool Ended(const Drain& d, int32_t step) { return d.gone != NONE && step >= d.gone; }
	// what this step asks for drain `d`, `fps` steps a second
	static float Ask(Drain& d, float fps) {
		const float want = Economy::PayAsk(d.rest, d.cost, d.pending, Economy::PayStep(d.cost, fps));
		d.pending += want;
		return want;
	}
	// the economy's answer to one ask, the oldest waiting. True: paid in full
	static bool Grant(Drain& d, float share, float fps) {
		if (!(d.pending > 0)) return false;
		return Economy::PayGrant(d.rest, d.cost, d.pending, Economy::PayWant(d.pending, Economy::PayStep(d.cost, fps)), share);
	}
};

// The rule's saved block: the state, then (from CLOCK_SAVE_VERSION) the frame the match clock starts, then (from SHOOTER_SAVE_VERSION)
// who fired the shots in the air, then (from RULE_SAVE_VERSION) the energy still to be paid. A SAVE_VERSION block ends after the state and leaves controlFrame NONE. False: another version, or
// a block cut off anywhere.
constexpr uint32_t CLOCK_SAVE_VERSION = SAVE_VERSION + 1;
constexpr uint32_t SHOOTER_SAVE_VERSION = SAVE_VERSION + 2;   // DESIGN: the save's format
constexpr uint32_t RULE_SAVE_VERSION = SAVE_VERSION + 3;
template<class In> bool ReadSaved(In& a, uint32_t version, State& state, int32_t& controlFrame, Shooters& shooters, Drains& drains) {
	if (version < SAVE_VERSION || version > RULE_SAVE_VERSION) return false;
	controlFrame = NONE;
	shooters = {};
	drains = {};
	a(state);
	if (version >= CLOCK_SAVE_VERSION) a(controlFrame);
	if (version >= SHOOTER_SAVE_VERSION) a(shooters);
	if (version >= RULE_SAVE_VERSION) a(drains);
	return a.Ok();
}

struct Wanted {                            // F36: one unit near the impact
	float hp = 0, personal = 0;
	bool sheltered = false;
};
// A deputy's overcharge (its own weapon, behind an upgrade): the Commander's shot with the weapon's own numbers. number: the
// weapon's customParams, none when absent; range in elmos, the def's; cmd_shot_radius in map units, cmd_shot_period in seconds.
Shot ShotOf(const Shot& base, int32_t weapon, float range, float elmosPerMu, int32_t stepsPerSecond, const std::function<std::optional<float>(const char*)>& number);
bool LargestWanted(const std::vector<Wanted>& list, float& best);   // false: none counts
struct Hit {
	float wanted = 0, damage = 0, cost = 0;
};
// R5, R6: the shot's damage and cost from the stored energy, shared between split shells
constexpr float EXPERIMENTAL_REACH = 13.2f / 2.7f;   // PARITY: the experimental search reaches 13.2 where the plain one reaches 2.7
// an experimental at `gap` from the shell sizes the shot when its health beats the best so far and it is nearer than its smaller side plus the blast radius
bool ExperimentalCounts(float hp, float best, bool any, float gap, float size, float radius);
// PARITY (OverchargeProjectile UnitsDetection): a raised experimental bubble counts at its max health when above the largest so far
bool ShieldCounts(float bubbleMax, float best);
Hit HitOf(const Shot& v, float energy, float split, float wanted, bool ground = false);
// 13-092: the damage wanted at a unit under its own raised bubble of `bubble` (none: 0) - enough to break it, a structure's
// the minimum; with no bubble the wanted damage stands
float BubbleWanted(const Shot& v, float bubble, bool structure, float wanted);
float Wrap(float headingDifference);
// 13-044 (PARITY: the original pauses the special shot): paused while the cooldown since `lastShot` runs or the store is
// below the minimum; the order panel greys the Special button while it holds. lastShot NONE: never fired.
bool ShotPaused(const Shot& v, int32_t now, int32_t lastShot, float energy);
// how far the automatic shot looks for a target: the unit's own weapon, a range upgrade in it. PARITY: a gun upgrade gives OverCharge
// and AutoOverCharge the same new radius (UEL0001_script.lua, UAL0001, URL0001, XSL0001). upgrades false: a Commander looks as far as
// the table says, whatever its upgrades (auto-shot-range); own 0: the unit has no such weapon
inline float AutoReach(const Shot& v, float own, bool commander, bool upgrades) { return own > 0 && (upgrades || !commander) ? own : v.range; }
// 13-044: the button is for manual use. Automatic mode has an additional wait.
struct ShotStatus { bool manualPaused = false, autoPaused = false; };
ShotStatus ReadShotStatus(const Shot& v, int32_t now, int32_t lastShot, float energy, bool inactive, bool reloading);

} // namespace KT1::Core::Commander

#endif
