/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core (step S21): cmb_stun.lua, cmb_charge.lua and cmb_crush.lua (with gamedata/cmb_crush.lua) as the
// Lua has them. No engine include. Correction notes: docs/engine/families/COMBAT.md section 9 (C-TMR-*).
//
// The rows' end effects: effects[row] holds the end effect of row `row` (Init), and SetEffect gives every entry of that
// name its function. "clear_paralyze" is built in (the stun row). A row's end is armed on the DueWheel with key
// row * maxIds + unit; a re-armed row leaves its old entry, which is skipped when it comes out (its due is later).

#include "Game/KT1/Core/TimedRules/TimedState.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Economy/TickPay.h"

namespace KT1::Core::TimedRules {

namespace {

constexpr float ROUND = 0.5f;                    // DESIGN: seconds to steps rounds half up (cmb_stun: floor(s * FPS + 0.5))
constexpr const char* CLEAR_PARALYZE = "clear_paralyze";
constexpr const char* STUN_ROW = "stun";
constexpr const char* FOOT_DAMAGE = "quake";   // the damage type of feet and wheels in the armour table (cmb_roster.toml)

int32_t Steps(float seconds, int32_t sps) {
	return static_cast<int32_t>(std::floor(seconds * static_cast<float>(sps) + ROUND));
}

RuleSlot* SlotOf(TimedState& state, int32_t rule, int32_t unit) {
	if (rule < 0 || rule >= static_cast<int32_t>(state.rowIds.size()) || rule >= MAX_RULES) return nullptr;
	const DenseIndex::Slot s = state.units.index.SlotOf(unit);
	if (s == DenseIndex::NONE) return nullptr;
	return &state.rules[s][rule];
}

// cmb_charge Tell: at most chargeLookCap look events a step, fire and progress together
template <class E> void Tell(TimedState& state, const TimedParams& p, int32_t step, const E& event, TimedWorld& world) {
	if (state.lookStep != step) { state.lookStep = step; state.lookCount = 0; }
	if (state.lookCount >= p.chargeLookCap) return;
	state.lookCount += 1;
	world.Show(event);
}

void SetParalyze(const TimedParams& p, int32_t unit, bool on, TimedWorld& world) {
	float h = 0, maxH = 0;
	if (world.Health(unit, h, maxH)) world.SetParalyze(unit, on ? maxH * p.paralyzeOver : 0.0f);
}

// cmb_stun Passes, REQ CMB-023 R1
bool Passes(const TimedDefs& defs, const StunEntry& e, int32_t unitDef) {
	static const std::vector<int32_t> none;
	const std::vector<int32_t>& cls = (unitDef >= 0 && unitDef < static_cast<int32_t>(defs.units.size())) ? defs.units[unitDef].classes : none;
	auto has = [&](int32_t c) { return std::find(cls.begin(), cls.end(), c) != cls.end(); };
	for (int32_t c : e.deny) if (has(c)) return false;
	if (e.allow.empty()) return true;
	for (int32_t c : e.allow) {
		if (c >= 0 && c < static_cast<int32_t>(defs.classNames.size())) {
			const std::string& n = defs.classNames[c];
			if (n == "anything" || n == "any") return true;
		}
		if (has(c)) return true;
	}
	return false;
}

bool Enemy(int32_t firerTeam, int32_t unit, TimedWorld& world) {
	if (world.Neutral(unit)) return true;
	const int32_t t = world.UnitTeam(unit);
	return t != NONE && !world.Allied(firerTeam, t);
}

float Dist2(const float (&a)[3], const float (&b)[3]) {
	const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
	return dx * dx + dy * dy + dz * dz;
}

// cmb_stun HitUnit: the nearest unit whose radius (+ pad) holds the point, in id order; NONE: a ground hit
int32_t HitUnit(const TimedParams& p, const float (&pos)[3], TimedWorld& world) {
	std::vector<int32_t> list;
	world.UnitsInSphere(pos, p.stunHitSearch, list);
	std::sort(list.begin(), list.end());
	int32_t best = NONE;
	float bd = 0;
	for (int32_t u : list) {
		float m[3];
		if (!world.MidPosition(u, m)) continue;
		const float d = std::sqrt(Dist2(m, pos));
		if (d <= (world.Radius(u)) + p.stunHitPad && (best == NONE || d < bd)) { best = u; bd = d; }
	}
	return best;
}

ChargeSlot* ChargeOf(TimedState& state, const TimedContext& cx, int32_t unit, int32_t weapon, TimedWorld& world) {
	if (weapon < 1 || weapon > MAX_UNIT_WEAPONS) return nullptr;
	const int32_t d = world.UnitDef(unit);
	if (d < 0 || d >= static_cast<int32_t>(cx.defs.units.size())) return nullptr;
	const int32_t wd = cx.defs.units[d].weapons[weapon - 1];
	if (wd <= 0 || wd >= static_cast<int32_t>(cx.defs.charges.size()) || cx.defs.charges[wd].cost <= 0) return nullptr;
	if (!state.units.index.Has(unit)) TimedUnitCreated(state, cx, unit, d);                    // the Lua's tables need no entry
	const DenseIndex::Slot s = state.units.index.SlotOf(unit);
	if (s == DenseIndex::NONE) return nullptr;
	ChargeSlot& c = state.charge[s][weapon - 1];
	if (!c.used) {
		c = ChargeSlot{};
		c.used = true;
		c.weaponDef = wd;
		state.charging.Insert(unit);
	}
	return &c;
}

} // namespace

TimedParams MakeTimedParams(const TimedRulesConfig& c, int32_t stepsPerSecond) {
	TimedParams p;
	p.stepsPerSecond = std::max<int32_t>(1, stepsPerSecond);
	p.chargeLookSteps = std::max<int32_t>(1, Steps(c.charge_look_period_s, p.stepsPerSecond));
	p.chargeLookCap = c.charge_look_cap;
	p.stunLogCap = c.stun_log_cap;
	p.paralyzeOver = c.paralyze_over;
	p.stunHitSearch = c.stun_hit_search;
	p.stunAreaPad = c.stun_area_pad;
	p.stunHitPad = c.stun_hit_pad;
	p.stunAreaEpsilon = c.stun_area_epsilon;
	p.chargeReadyEpsilon = Eco().Energy(c.charge_ready_epsilon);
	p.chargeMinRequest = Eco().Energy(c.charge_min_request);
	p.crushContactPad = c.crush_contact_pad;
	p.crushQueryPad = c.crush_query_pad;
	p.crushMoveThreshold = c.crush_move_threshold;
	p.pulse = MakeStunPulse(p.stepsPerSecond);
	return p;
}

void TimedState::Init(int32_t maxUnits, const TimedRulesConfig& config) {
	maxIds = std::max<int32_t>(1, maxUnits);
	units.Init(maxIds);
	units.Own(rules);
	units.Own(charge);
	units.Own(stunEnabled);
	units.Own(footfallLastX);
	units.Own(footfallLastZ);
	units.Own(footfallTravelled);
	units.Own(footfallSide);
	units.Own(treadDueStep);
	units.Own(pulseReady);
	units.Own(pulseProtected);
	units.Own(pulseOwed);
	units.Own(pulsePending);
	units.Own(pulseRest);
	pulseCharging.Init(maxIds);
	pulsers.Init(maxIds);
	pulses.clear();
	crushers.Init(maxIds);
	footfallers.Init(maxIds);
	treadCrushers.Init(maxIds);
	charging.Init(maxIds);
	wheel.Init(WHEEL_BUCKETS, WHEEL_PER_BUCKET, maxIds);
	rowIds.clear();
	effects.clear();
	for (const TimedRow& r : config.rows) {
		if (static_cast<int32_t>(rowIds.size()) >= MAX_RULES) break;
		rowIds.push_back(r.id);
		effects.push_back({r.effect_end, nullptr, nullptr});
	}
	stunLog.clear();
	shotLog.clear();
	lookStep = NONE;
	lookCount = 0;
}

void TimedUnitCreated(TimedState& state, const TimedContext& cx, int32_t unit, int32_t unitDef) {
	if (!state.units.index.InRange(unit)) return;
	if (!state.units.index.Has(unit)) state.units.AddUnit(unit);
	if (unitDef >= 0 && unitDef < static_cast<int32_t>(cx.defs.units.size()) && cx.defs.units[unitDef].crusher)
		state.crushers.Insert(unit);                                  // cmb_crush UnitCreated
	if (unitDef >= 0 && unitDef < static_cast<int32_t>(cx.defs.units.size()) && cx.defs.units[unitDef].footfallAmount > 0)
		state.footfallers.Insert(unit);
	if (unitDef >= 0 && unitDef < static_cast<int32_t>(cx.defs.units.size()) && cx.defs.units[unitDef].treadAmount > 0)
		state.treadCrushers.Insert(unit);
}

void TimedUnitDestroyed(TimedState& state, int32_t unit) {
	// cmb_stun: state[u], enabled[u] = nil; cmb_charge: charges[u] = nil; cmb_crush: crushers[u] = nil.
	// The unit's wheel entries stay and are skipped when they come out (the unit is gone).
	state.crushers.Erase(unit);
	state.footfallers.Erase(unit);
	state.treadCrushers.Erase(unit);
	state.charging.Erase(unit);
	state.pulsers.Erase(unit);
	state.pulseCharging.Erase(unit);
	std::erase_if(state.pulses, [unit](const ActivePulse& p) { return p.unit == unit; });   // the pulse stops with its unit
	if (state.units.index.Has(unit)) state.units.RemoveUnit(unit);
}

// ---- stun (REQ CMB-023) ----

bool Stun(TimedState& state, const TimedContext& cx, int32_t unit, const StunEntry& e, int32_t weaponDef, int32_t step,
	TimedWorld& world) {
	if (!state.units.index.Has(unit)) TimedUnitCreated(state, cx, unit, world.UnitDef(unit));   // the Lua's tables need no entry
	const int32_t row = RuleIndex(state, STUN_ROW);
	const int32_t untilStep = step + e.steps;
	if (DueStep(state, row, unit) >= untilStep) return false;    // R8: no stacking, the later end stands
	if (!Arm(state, row, unit, untilStep)) return false;
	SetParalyze(cx.params, unit, true, world);
	state.stunLog.push_back({step, unit, weaponDef, e.seconds});
	if (static_cast<int32_t>(state.stunLog.size()) > cx.params.stunLogCap) state.stunLog.erase(state.stunLog.begin());
	return true;
}

bool Stunned(const TimedState& state, int32_t unit) {
	return DueStep(state, RuleIndex(state, STUN_ROW), unit) != NONE;
}

void SetStunEnabled(TimedState& state, int32_t unit, bool on, TimedWorld& world) {
	const DenseIndex::Slot s = state.units.index.SlotOf(unit);
	if (s != DenseIndex::NONE) state.stunEnabled[s] = on ? 1 : 0;
	world.WriteStunParam(unit, on);
}

void StunExplosion(TimedState& state, const TimedContext& cx, int32_t weaponDef, const float (&pos)[3], int32_t attacker,
	int32_t step, TimedWorld& world) {
	if (weaponDef < 0 || weaponDef >= static_cast<int32_t>(cx.defs.stuns.size())) return;
	const WeaponStun& s = cx.defs.stuns[weaponDef];
	if (s.entries.empty()) return;
	if (attacker < 0 || !world.ValidUnit(attacker) || world.DeadUnit(attacker)) return;         // R5
	if (s.needsUpgrade) {                                                                         // R6
		const DenseIndex::Slot fs = state.units.index.SlotOf(attacker);
		const bool on = fs != DenseIndex::NONE && state.stunEnabled[fs] != 0;
		if (!on && !world.StunParam(attacker)) return;
	}
	const int32_t team = world.UnitTeam(attacker);
	bool hitKnown = false;
	int32_t hit = NONE;
	std::vector<int32_t> list;
	for (const StunEntry& e : s.entries) {
		if (e.radius > 0) {
			list.clear();
			world.UnitsInSphere(pos, e.radius + cx.params.stunAreaPad, list);
			std::sort(list.begin(), list.end());
			const float r2 = e.radius * e.radius + cx.params.stunAreaEpsilon;
			for (int32_t u : list) {
				float m[3];
				if (world.MidPosition(u, m) && Dist2(m, pos) <= r2 && Enemy(team, u, world)
					&& Passes(cx.defs, e, world.UnitDef(u)) && !world.InAirLayer(u))
					Stun(state, cx, u, e, weaponDef, step, world);
			}
		} else {
			if (!hitKnown) { hit = HitUnit(cx.params, pos, world); hitKnown = true; }
			if (hit != NONE && Enemy(team, hit, world) && Passes(cx.defs, e, world.UnitDef(hit)) && !world.InAirLayer(hit))
				Stun(state, cx, hit, e, weaponDef, step, world);
		}
	}
}

void StunDeath(TimedState& state, const TimedContext& cx, int32_t unitDef, int32_t team, const float (&pos)[3], int32_t step,
	TimedWorld& world) {
	if (unitDef < 0 || unitDef >= static_cast<int32_t>(cx.defs.units.size())) return;
	const WeaponStun& s = cx.defs.units[unitDef].deathStun;
	std::vector<int32_t> list;
	for (const StunEntry& e : s.entries) {
		if (!(e.radius > 0)) continue;
		list.clear();
		world.UnitsInSphere(pos, e.radius + cx.params.stunAreaPad, list);
		std::sort(list.begin(), list.end());
		const float r2 = e.radius * e.radius + cx.params.stunAreaEpsilon;
		for (int32_t u : list) {
			float m[3];
			if (world.MidPosition(u, m) && Dist2(m, pos) <= r2 && Enemy(team, u, world)
				&& Passes(cx.defs, e, world.UnitDef(u)) && !world.InAirLayer(u))
				Stun(state, cx, u, e, NONE, step, world);
		}
	}
}

// ---- stun pulse (port 13-094) ----

void SetPulse(TimedState& state, int32_t unit, bool on) {
	if (!state.units.index.Has(unit)) return;
	if (on) state.pulsers.Insert(unit);
	else state.pulsers.Erase(unit);
}

namespace {
bool PulseTarget(const TimedContext& cx, int32_t team, int32_t u, TimedWorld& world) {
	const int32_t d = world.UnitDef(u);
	if (d >= 0 && d < static_cast<int32_t>(cx.defs.units.size()) && cx.defs.units[d].pulseImmune) return false;
	return Enemy(team, u, world) && Passes(cx.defs, cx.defs.pulse, d) && !world.InAirLayer(u);
}

// one slice: every eligible unprotected enemy within its radius of the unit's centre, stunned and then protected
void PulseSlice(TimedState& state, const TimedContext& cx, const ActivePulse& p, int32_t step, TimedWorld& world) {
	const StunPulseConfig& c = cx.params.pulse;
	float pos[3];
	if (!world.MidPosition(p.unit, pos)) return;
	const float reach = world.PulseReach(p.unit);
	std::vector<int32_t> list;
	world.UnitsInSphere(pos, SliceRadius(c, reach, p.slice) + cx.params.stunAreaPad, list);
	std::sort(list.begin(), list.end());
	StunEntry e = cx.defs.pulse;
	e.seconds = SliceSeconds(c, p.slice);
	e.steps = static_cast<int32_t>(std::floor(e.seconds * static_cast<float>(cx.params.stepsPerSecond) + 0.5f));
	e.radius = SliceRadius(c, reach, p.slice);
	for (int32_t u : list) {
		float m[3];
		const DenseIndex::Slot us = state.units.index.SlotOf(u);
		const int32_t guard = us != DenseIndex::NONE ? state.pulseProtected[us] : 0;
		if (!world.MidPosition(u, m) || !SliceHits(c, reach, p.slice, Dist2(m, pos), step, guard)) continue;
		if (!PulseTarget(cx, p.team, u, world)) continue;
		Stun(state, cx, u, e, NONE, step, world);
		if (us != DenseIndex::NONE) state.pulseProtected[us] = p.fireStep + c.protectSteps;   // counted from the firing
	}
}
}

void RunPulses(TimedState& state, const TimedContext& cx, int32_t step, TimedWorld& world) {
	const StunPulseConfig& c = cx.params.pulse;
	std::vector<int32_t> list;
	for (int32_t unit : state.pulsers.Ids()) {   // ascending id
		const DenseIndex::Slot ps = state.units.index.SlotOf(unit);
		if (ps == DenseIndex::NONE || step < state.pulseReady[ps] || state.pulseOwed[ps] > 0 || world.DeadUnit(unit) || !world.CanStartPulse(unit)) continue;
		const int32_t team = world.UnitTeam(unit);
		float pos[3];
		if (team == NONE || !world.MidPosition(unit, pos)) continue;
		const float reach = world.PulseReach(unit);
		list.clear();
		world.UnitsInSphere(pos, reach + cx.params.stunAreaPad, list);
		std::sort(list.begin(), list.end());
		const float r2 = reach * reach;
		bool any = false;
		for (int32_t u : list) {
			float m[3];
			if (world.MidPosition(u, m) && Dist2(m, pos) <= r2 && PulseTarget(cx, team, u, world)) { any = true; break; }
		}
		if (!any) continue;
		state.pulseReady[ps] = step + c.reloadSteps;
		state.pulseOwed[ps] = std::max(c.energy, 0.0f);             // the next pulse's charge starts with this one
		state.pulsePending[ps] = state.pulseRest[ps] = 0;
		if (state.pulseOwed[ps] > 0) state.pulseCharging.Insert(unit);
		state.pulses.push_back({unit, team, step, 1});
	}
	for (size_t i = 0; i < state.pulses.size(); ) {
		ActivePulse& p = state.pulses[i];
		if (world.DeadUnit(p.unit) || !world.ValidUnit(p.unit)) { state.pulses.erase(state.pulses.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
		while (p.slice <= c.slices && SliceFrame(c, p.fireStep, p.slice) <= step) { PulseSlice(state, cx, p, step, world); ++p.slice; }
		if (p.slice > c.slices) { state.pulses.erase(state.pulses.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
		++i;
	}
}

// ---- weapon charge (REQ ECO-018) ----

// what this charge costs its unit
static float ChargeCost(const TimedContext& cx, const ChargeSlot& c) { return cx.defs.charges[c.weaponDef].cost * c.energy; }
// its running tick. PARITY:lua sim/weapons/DefaultProjectileWeapon.lua StartEconomyDrain: the event's time is cost over drain, 0.1 s
// at least (the energy bonus is in both)
static float ChargeTick(const TimedContext& cx, const ChargeSlot& c) {
	const ChargeSpec& spec = cx.defs.charges[c.weaponDef];
	const int32_t ticks = Economy::WholeTicks(std::max(spec.cost / (spec.drain * c.speed), 0.1f));
	return Economy::PayTick(ChargeCost(cx, c), ticks, c.drawn);
}
static float PulseTick(const TimedContext& cx, float owed) {
	const float cost = std::max(cx.params.pulse.energy, 0.0f);
	const int32_t ticks = Economy::WholeTicks(std::max(cost / cx.params.pulse.drain, 0.1f));
	return Economy::PayTick(cost, ticks, std::max(cost - owed, 0.0f));
}

// the gun is asked for a shot: whether its charge is complete. A gun not armed yet starts here
static bool ChargeFull(ChargeSlot* c, const TimedContext& cx, int32_t step) {
	if (!c->started) {                                                                           // R5: not armed (no finish seen): first target
		c->started = true;
		if (cx.defs.charges[c->weaponDef].firstFree) c->drawn = cx.defs.charges[c->weaponDef].cost; else c->charging = true;
	}
	// PARITY:RE a tick grants the open requests (CArmyImpl.cpp 1748), then asks the guns (1769-1775), then counts what the energy events were
	// granted (Sim.cpp 10662-10664, Unit::MotionTick, CEconomyEvent.cpp 708-738). An event begins with nothing granted (658-662), so a charge
	// that begins with a shot is paid from the next tick on, and one that completes in this step is too late for this step's shot
	if (c->fullStep != NONE && c->fullStep == step) return false;
	return c->drawn >= ChargeCost(cx, *c) - cx.params.chargeReadyEpsilon;
}

bool ChargeReady(TimedState& state, const TimedContext& cx, int32_t unit, int32_t weapon, int32_t step, TimedWorld& world) {
	ChargeSlot* c = ChargeOf(state, cx, unit, weapon, world);
	return c == nullptr || ChargeFull(c, cx, step);
}

bool ChargeFire(TimedState& state, const TimedContext& cx, int32_t unit, int32_t weapon, int32_t step, TimedWorld& world) {
	ChargeSlot* c = ChargeOf(state, cx, unit, weapon, world);
	if (c == nullptr) return true;
	if (ChargeFull(c, cx, step)) {
		// PARITY: lua sim/weapons/DefaultBeamWeapon.lua:278-292 asks for the economy as the gun gets ready, before it waits for the charge: one that has
		// begun (ChargeBegin asked then) ends in a shot, whatever the store holds by then. A free first shot is asked for here. A beam turned down
		// keeps its shot: FirstShot is cleared by the shot alone (DefaultProjectileWeapon.lua:130, 405, 417, 1151)
		const ChargeSpec& spec = cx.defs.charges[c->weaponDef];
		if (spec.beam && c->speed <= 0 && !world.EnergyCarries(world.UnitTeam(unit), spec.cost * c->energy, spec.drain * c->energy)) return false;
		c->drawn = c->rest = 0; c->charging = true; c->energy = 1; c->speed = 0;                // R2: the next charge starts
		ChargeFired ev; ev.unit = unit; ev.weapon = weapon;
		Tell(state, cx.params, step, ev, world);                                                // look only
		if (state.keepShots) state.shotLog.push_back({step, unit});
		return true;
	}
	return false;
}

void ChargeWind(TimedState& state, const TimedContext& cx, int32_t unit, int32_t weapon, float progress, int32_t step,
	TimedWorld& world) {
	if (progress >= 1) {
		ChargeFired ev; ev.unit = unit; ev.weapon = weapon;
		Tell(state, cx.params, step, ev, world);
	} else if (step % cx.params.chargeLookSteps == 0) {
		ChargeProgress ev; ev.unit = unit; ev.weapon = weapon; ev.progress = progress;
		Tell(state, cx.params, step, ev, world);
	}
}

void ChargeArm(TimedState& state, const TimedContext& cx, int32_t unit, TimedWorld& world) {
	for (int32_t n = 1; n <= MAX_UNIT_WEAPONS; ++n) {
		ChargeSlot* c = ChargeOf(state, cx, unit, n, world);
		if (c == nullptr || c->started) continue;
		c->started = true;
		if (cx.defs.charges[c->weaponDef].firstFree) c->drawn = cx.defs.charges[c->weaponDef].cost;   // first shot free
		else c->charging = true;                                                                // idle drain
	}
}

void ChargeSet(TimedState& state, const TimedContext& cx, int32_t unit, int32_t weapon, float drawn, TimedWorld& world) {
	ChargeSlot* c = ChargeOf(state, cx, unit, weapon, world);
	if (c == nullptr) return;
	c->drawn = drawn; c->started = true; c->charging = drawn < cx.defs.charges[c->weaponDef].cost; c->energy = 1; c->speed = 0; c->rest = 0;
}

void ChargeGrant(TimedState& state, const TimedContext& cx, int32_t unit, int32_t weapon, float want, float share, int32_t step) {
	// the Lua callback holds its slot even when the unit is gone: a gone unit's grant changes nothing anyone reads
	if (weapon < PULSE_WEAPON || weapon > MAX_UNIT_WEAPONS) return;
	const DenseIndex::Slot s = state.units.index.SlotOf(unit);
	if (s == DenseIndex::NONE) return;
	if (weapon == PULSE_WEAPON) {
		if (!state.pulseCharging.Contains(unit)) return;
		const float tick = PulseTick(cx, state.pulseOwed[s]);
		if (!Economy::PayGrant(state.pulseRest[s], tick, state.pulsePending[s], want, share)) return;
		state.pulseOwed[s] -= tick;
		if (state.pulseOwed[s] <= Eco().Energy(PULSE_PAID)) {
			state.pulseOwed[s] = state.pulsePending[s] = 0;
			state.pulseCharging.Erase(unit);
		}
		return;
	}
	ChargeSlot& c = state.charge[s][weapon - 1];
	if (!c.used) return;
	const float cost = ChargeCost(cx, c);
	if (!c.charging || !(c.speed > 0)) {                  // an answer after the last tick, or to a charge since set again or fired
		c.pending = std::max(c.pending - want, 0.0f);
		return;
	}
	const float tick = ChargeTick(cx, c);
	if (!Economy::PayGrant(c.rest, tick, c.pending, want, share)) return;                       // PARITY:EC4a a tick paid in part does not count
	c.drawn += tick;
	if (c.drawn >= cost - cx.params.chargeReadyEpsilon) { c.drawn = cost; c.charging = false; c.fullStep = step; }
}

// PARITY: lua sim/weapons/DefaultProjectileWeapon.lua StartEconomyDrain, a charge's energy and pace are the unit's as it begins.
// False: a beam that waits for the economy, or a charge with nothing to pay
static bool ChargeBegin(ChargeSlot& c, const ChargeSpec& spec, int32_t unit, TimedWorld& world) {
	if (c.speed > 0) return true;
	const float energy = std::max(world.ChargeEnergy(unit), 0.0f), speed = world.ChargeSpeed(unit);
	const float pace = speed > 0 ? speed : 1.0f;
	if (spec.beam && !world.EnergyCarries(world.UnitTeam(unit), spec.cost * energy, spec.drain * energy * pace)) return false;
	c.drawn *= energy; c.energy = energy; c.speed = pace;                                       // drawn: what a test gave it, else 0
	if (energy > 0) return true;
	c.charging = false;
	return false;
}

// REQ ECO-018 R1, R2, R4: the stun pulse's energy, asked for as a weapon's charge is; it goes on when the upgrade is taken off, as the original's event does
static void ChargePulses(TimedState& state, const TimedContext& cx, TimedWorld& world) {
	const std::vector<int32_t> ids(state.pulseCharging.begin(), state.pulseCharging.end());   // a grant may come at once
	for (const int32_t u : ids) {
		const DenseIndex::Slot s = state.units.index.SlotOf(u);
		if (s == DenseIndex::NONE || !world.ValidUnit(u) || world.DeadUnit(u)) { state.pulseCharging.Erase(u); continue; }
		const float tick = PulseTick(cx, state.pulseOwed[s]);
		const float want = Economy::PayAsk(state.pulseRest[s], tick, state.pulsePending[s],
			Economy::PayStep(tick, static_cast<float>(cx.params.stepsPerSecond)));
		if (!(want > cx.params.chargeMinRequest)) continue;
		state.pulsePending[s] += want;
		world.RequestEnergy(world.UnitTeam(u), want, u, PULSE_WEAPON);
	}
}

void TimedUnitGiven(TimedState& state, const TimedContext& cx, int32_t unit, bool built, TimedWorld& world) {
	const DenseIndex::Slot s = state.units.index.SlotOf(unit);
	if (s == DenseIndex::NONE) return;
	std::array<float, MAX_UNIT_WEAPONS> owed{};
	for (int32_t i = 0; i < MAX_UNIT_WEAPONS; ++i) owed[i] = state.charge[s][i].pending;
	state.charge[s] = {};
	state.charging.Erase(unit);
	if (built) ChargeArm(state, cx, unit, world);
	// what the old army was still asked for is answered later: the running tick lacks that much more, so it pays for nothing new
	for (int32_t i = 0; i < MAX_UNIT_WEAPONS; ++i) {
		ChargeSlot& c = state.charge[s][i];
		if (!(owed[i] > 0) || !c.used || !c.charging) continue;
		c.pending = owed[i];
		c.rest = ChargeTick(cx, c) + owed[i];
	}
}

void RunCharges(TimedState& state, const TimedContext& cx, int32_t step, TimedWorld& world) {
	ChargePulses(state, cx, world);
	std::vector<int32_t> ids(state.charging.begin(), state.charging.end());
	for (int32_t u : ids) {
		if (!world.ValidUnit(u) || world.DeadUnit(u)) {
			const DenseIndex::Slot s = state.units.index.SlotOf(u);
			if (s != DenseIndex::NONE) state.charge[s] = {};
			state.charging.Erase(u);
			continue;
		}
		const DenseIndex::Slot s = state.units.index.SlotOf(u);
		if (s == DenseIndex::NONE) { state.charging.Erase(u); continue; }
		for (int32_t i = 0; i < MAX_UNIT_WEAPONS; ++i) {
			ChargeSlot& c = state.charge[s][i];
			if (!c.used) continue;
			const ChargeSpec& spec = cx.defs.charges[c.weaponDef];
			if (c.charging && (step + u) % cx.params.chargeLookSteps == 0 && c.sent != c.drawn) {   // look only
				c.sent = c.drawn;
				ChargeProgress ev; ev.unit = u; ev.weapon = i + 1; ev.progress = c.drawn / ChargeCost(cx, c);
				Tell(state, cx.params, step, ev, world);
			}
			if (c.charging && ChargeBegin(c, spec, u, world) && c.drawn < ChargeCost(cx, c)) {
				const float tick = ChargeTick(cx, c);
				const float want = Economy::PayAsk(c.rest, tick, c.pending, Economy::PayStep(tick, static_cast<float>(cx.params.stepsPerSecond)));
				if (want > cx.params.chargeMinRequest) {
					c.pending += want;
					world.RequestEnergy(world.UnitTeam(u), want, u, i + 1);
				}
			}
		}
	}
}

// ---- crushing (REQ CMB-017) ----

void RunCrush(TimedState& state, const TimedContext& cx, int32_t, TimedWorld& world) {
	const TimedParams& p = cx.params;
	std::vector<int32_t> ids(state.crushers.begin(), state.crushers.end());   // a crusher destroyed meanwhile is skipped
	std::vector<int32_t> list, killed;
	for (int32_t c : ids) {
		if (!state.crushers.Contains(c) || std::find(killed.begin(), killed.end(), c) != killed.end()) continue;
		float v[3];
		const bool moving = world.Velocity(c, v) && (v[0] * v[0] + v[2] * v[2]) > p.crushMoveThreshold;
		if (!moving && !world.HasOrder(c)) continue;          // walking, or blocked in front of it with an order
		float cp[3];
		if (!world.Position(c, cp)) continue;
		const int32_t team = world.UnitTeam(c);
		const float cr = world.Radius(c);
		list.clear();
		world.UnitsInCylinder(cp[0], cp[2], cr + p.crushContactPad + p.crushQueryPad, list);   // the engine's order, as the Lua
		for (int32_t u : list) {
			if (u == c) continue;
			const int32_t d = world.UnitDef(u);
			if (d < 0 || d >= static_cast<int32_t>(cx.defs.units.size()) || !cx.defs.units[d].crushable) continue;
			float up[3];
			if (!world.Position(u, up)) continue;
			const float dx = up[0] - cp[0], dz = up[2] - cp[2];
			const float dist = std::sqrt(dx * dx + dz * dz);
			const bool allied = world.Allied(world.UnitTeam(u), team);
			if (!allied && dist <= cr + p.crushContactPad + world.Radius(u)) {   // R1, R2, R3: Legal, InContact
				world.Destroy(u, c);
				killed.push_back(u);
			}
		}
	}
}

// ---- footfall damage (REQ CMB-017 v2, SPC-014 R4) ----

// a foot or a wheel comes down at `at`: whatever touches the sphere with its body takes the whole amount, enemies only (a
// neutral counts as one), the giants' armour none, wrecks without armour. PARITY: lua/sim/Unit.lua:3584-3598 (feet),
// moho/sim/CDamage.cpp:855-863, 893-900 (touching, no falloff), lua/armordefinition.lua:83-89
static void HurtUnder(int32_t giant, const float (&at)[3], float radius, float amount, const TimedContext& cx, TimedWorld& world) {
	if (!world.ValidUnit(giant) || world.DeadUnit(giant)) return;   // an earlier foot's victim took it along
	world.DamageFeaturesInBlast(at, radius, amount, giant);
	const int32_t team = world.UnitTeam(giant);
	std::vector<int32_t> list;
	world.UnitsInBlast(at, radius, list);
	std::sort(list.begin(), list.end());
	for (const int32_t victim : list) {
		if (victim == giant || !world.ValidUnit(victim) || world.DeadUnit(victim) || world.InAirLayer(victim)) continue;
		if (!Enemy(team, victim, world)) continue;
		const float damage = amount * world.ArmourMult(world.UnitDef(victim), FOOT_DAMAGE);
		const KT1::Core::Damage::AreaHit area(victim);
		if (damage > 0) world.DamageUnit(victim, damage, giant);
	}
}

void RunFootfall(TimedState& state, const TimedContext& cx, int32_t, TimedWorld& world) {
	const TimedParams& p = cx.params;
	std::vector<int32_t> ids(state.footfallers.begin(), state.footfallers.end());   // a footfaller destroyed meanwhile is skipped
	for (int32_t u : ids) {
		if (!state.footfallers.Contains(u) || !world.ValidUnit(u) || world.DeadUnit(u)) continue;
		const int32_t def = world.UnitDef(u);
		if (def < 0 || def >= static_cast<int32_t>(cx.defs.units.size())) continue;
		const UnitTimed& ud = cx.defs.units[def];
		if (!(ud.footfallAmount > 0) || !(ud.footfallRadiusElmos > 0) || !(ud.footfallStepElmos > 0)) continue;
		const DenseIndex::Slot s = state.units.index.SlotOf(u);
		if (s == DenseIndex::NONE) continue;
		float pos[3];
		if (!world.Position(u, pos)) continue;
		int32_t& side = state.footfallSide[s];
		if (side == 0) {                                 // first sight, or after the load of a save before 5: seed, no footfall
			state.footfallLastX[s] = pos[0];
			state.footfallLastZ[s] = pos[2];
			state.footfallTravelled[s] = 0;
			side = 1;
			continue;
		}
		float v[3];
		const bool moving = world.Velocity(u, v) && (v[0] * v[0] + v[2] * v[2]) > p.crushMoveThreshold;
		if (!moving) {                                   // stationary: no footfalls, and the travel starts again
			state.footfallTravelled[s] = 0;
			state.footfallLastX[s] = pos[0];
			state.footfallLastZ[s] = pos[2];
			continue;
		}
		const float dx = pos[0] - state.footfallLastX[s], dz = pos[2] - state.footfallLastZ[s];
		const float dist = std::sqrt(dx * dx + dz * dz);
		if (dist > 2.0f * ud.footfallStepElmos) {        // a jump (a teleport, a lift): seed again, no footfall
			state.footfallTravelled[s] = 0;
			state.footfallLastX[s] = pos[0];
			state.footfallLastZ[s] = pos[2];
			continue;
		}
		state.footfallLastX[s] = pos[0];
		state.footfallLastZ[s] = pos[2];
		state.footfallTravelled[s] += dist;
		if (state.footfallTravelled[s] < ud.footfallStepElmos) continue;
		state.footfallTravelled[s] -= ud.footfallStepElmos;
		side = NextFootfall(side);                       // the feet alternate
		if (world.OnSeabed(u)) continue;                 // PARITY: the footfall table names the Land layer only (units.nx2:UAL0401_unit.bp:94-140)
		const float len = std::sqrt(v[0] * v[0] + v[2] * v[2]);   // moving: len > 0
		const float off = (side < 0 ? -0.6f : 0.6f) * ud.footfallRadiusElmos;   // DESIGN: a model without points: the foot beside the body
		float foot[3] = {pos[0] - v[2] / len * off, pos[1], pos[2] + v[0] / len * off};
		if (const int32_t n = world.FootPoints(u); n > 0) world.FootPoint(u, FootfallIndex(side) % n, foot);
		if (!world.DamageActive()) continue;   // DamageApi answers the neutral 1.0 while its rule is off, which would silently break the Experimental armour immunity (§2): the footfall stands down with Damage instead
		HurtUnder(u, foot, ud.footfallRadiusElmos, ud.footfallAmount, cx, world);
	}
}

// ---- tread crushing (REQ CMB-017 v3) ----

void RunTreadCrush(TimedState& state, const TimedContext& cx, int32_t step, TimedWorld& world) {
	const TimedParams& p = cx.params;
	std::vector<int32_t> ids(state.treadCrushers.begin(), state.treadCrushers.end());   // a tread crusher destroyed meanwhile is skipped
	for (int32_t u : ids) {
		if (!state.treadCrushers.Contains(u) || !world.ValidUnit(u) || world.DeadUnit(u)) continue;
		const int32_t def = world.UnitDef(u);
		if (def < 0 || def >= static_cast<int32_t>(cx.defs.units.size())) continue;
		const UnitTimed& ud = cx.defs.units[def];
		if (!(ud.treadAmount > 0) || !(ud.treadRadiusElmos > 0) || ud.treadPulseSteps <= 0) continue;
		const DenseIndex::Slot s = state.units.index.SlotOf(u);
		if (s == DenseIndex::NONE) continue;
		float pos[3];
		if (!world.Position(u, pos)) continue;
		float v[3];
		const bool moving = world.Velocity(u, v) && (v[0] * v[0] + v[2] * v[2]) > p.crushMoveThreshold;
		if (!moving) {                                   // stationary: the thread is suspended; the due resets, so movement resumes firing at once
			state.treadDueStep[s] = step;
			continue;
		}
		if (step < state.treadDueStep[s]) continue;
		state.treadDueStep[s] = step + ud.treadPulseSteps;
		if (!world.DamageActive()) continue;   // as RunFootfall: the pulse stands down with Damage (its armour table would answer the neutral 1.0 and break the Experimental immunity)
		const float len = std::sqrt(v[0] * v[0] + v[2] * v[2]);   // moving: len > 0
		const float hx = v[0] / len, hz = v[2] / len;             // heading
		const float off = 0.8f * world.Radius(u);                 // DESIGN: the four corners, heading and perpendicular alike
		float points[4][3] = {
			{pos[0] + hx * off - hz * off, pos[1], pos[2] + hz * off + hx * off},
			{pos[0] + hx * off + hz * off, pos[1], pos[2] + hz * off - hx * off},
			{pos[0] - hx * off - hz * off, pos[1], pos[2] - hz * off + hx * off},
			{pos[0] - hx * off + hz * off, pos[1], pos[2] - hz * off - hx * off}};
		if (world.FootPoints(u) == 4)   // the wheels of the model, where it names them
			for (int32_t i = 0; i < 4; ++i) world.FootPoint(u, i, points[i]);
		// PARITY: lua/defaultcomponents.lua:417-452 one area damage per wheel: what two wheels touch takes two hits
		for (const float (&pt)[3] : points) HurtUnder(u, pt, ud.treadRadiusElmos, ud.treadAmount, cx, world);
	}
}

// ---- rows ----

void RunDue(TimedState& state, const TimedContext& cx, int32_t step, TimedWorld& world) {
	while (state.wheel.Now() < step) {
		const std::span<const DueWheel::Id> due = state.wheel.Take();
		const int32_t now = state.wheel.Now();
		for (DueWheel::Id key : due) {
			const int32_t rule = key / state.maxIds, unit = key % state.maxIds;
			RuleSlot* r = SlotOf(state, rule, unit);
			if (r == nullptr || r->state == 0 || r->due > now) continue;   // gone, cleared, or armed again later
			r->state = 0;
			r->due = NONE;
			const RegisteredEffect& fx = state.effects[rule];
			if (fx.fn != nullptr) fx.fn(fx.context, unit, rule, false);
			else if (fx.name == CLEAR_PARALYZE && world.ValidUnit(unit)) SetParalyze(cx.params, unit, false, world);
		}
	}
}

int32_t RuleIndex(const TimedState& state, std::string_view id) {
	for (size_t i = 0; i < state.rowIds.size(); ++i)
		if (state.rowIds[i] == id) return static_cast<int32_t>(i);
	return NONE;
}

void SetEffect(TimedState& state, std::string_view name, EffectFn fn, void* context) {
	bool found = false;
	for (RegisteredEffect& e : state.effects)
		if (e.name == name) { e.fn = fn; e.context = context; found = true; }
	if (!found) state.effects.push_back({std::string(name), fn, context});
}

bool Arm(TimedState& state, int32_t rule, int32_t unit, int32_t dueStep) {
	RuleSlot* r = SlotOf(state, rule, unit);
	if (r == nullptr) return false;
	if (r->state != 0 && r->due >= dueStep) return false;
	r->state = 1;
	r->due = dueStep;
	state.wheel.Schedule(rule * state.maxIds + unit, dueStep);
	return true;
}

void Disarm(TimedState& state, int32_t rule, int32_t unit) {
	RuleSlot* r = SlotOf(state, rule, unit);
	if (r != nullptr) *r = RuleSlot{};
}

int32_t DueStep(const TimedState& state, int32_t rule, int32_t unit) {
	if (rule < 0 || rule >= static_cast<int32_t>(state.rowIds.size()) || rule >= MAX_RULES) return NONE;
	const DenseIndex::Slot s = state.units.index.SlotOf(unit);
	if (s == DenseIndex::NONE) return NONE;
	const RuleSlot& r = state.rules[s][rule];
	return r.state != 0 ? r.due : NONE;
}

} // namespace KT1::Core::TimedRules
