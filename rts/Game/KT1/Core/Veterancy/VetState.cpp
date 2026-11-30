/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy core (step S26): unit_veterancy.lua as the Lua has it. No engine include. Correction notes:
// docs/engine/families/COMBAT.md section 9 (C-VET-*).
//
// "Unset" in the config, as the Lua's nil: a factor, share or fixture value below 0 (the config loader writes -1 where
// the Lua table has none). Floats throughout, as the engine's Lua numbers.

#include "Game/KT1/Core/Veterancy/VetState.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace KT1::Core::Veterancy {

void (*g_vetDebugSink)(const char* line) = nullptr;   // DEBUG ONLY
int32_t (*g_vetDebugFrame)() = nullptr;               // DEBUG ONLY (kt1-vet-debug2): the frame, for every line

namespace {

void Dbg(const char* fmt, ...) {   // DEBUG ONLY (kt1-vet-debug)
	if (g_vetDebugSink == nullptr) return;
	char buf[512];
	const int n = std::snprintf(buf, sizeof(buf), "f=%d ", g_vetDebugFrame != nullptr ? static_cast<int>(g_vetDebugFrame()) : -1);
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
	va_end(ap);
	g_vetDebugSink(buf);
}

constexpr const char* REDISTRIBUTE = "redistribute";
constexpr int32_t NAVAL_ROW_LIMIT = 3;      // DESIGN unit_veterancy: rows 1 to 3 (t1, t2, t3_and_command) move one up when naval

// the regeneration rows in order (ROWS) and each class's row (ROW_OF), 0-based
const char* const ROWS[] = {"t1", "t2", "t3_and_command", "support_command", "experimental"};
int32_t RowOf(VetClass c) {
	switch (c) {
		case VetClass::T1: return 0;
		case VetClass::T2: return 1;
		case VetClass::T3: return 2;   // DESIGN unit_veterancy ROW_OF
		case VetClass::Command: return 2;   // DESIGN unit_veterancy ROW_OF
		case VetClass::SupportCommand: return 3;   // DESIGN unit_veterancy ROW_OF
		case VetClass::Experimental: return 4;   // DESIGN unit_veterancy ROW_OF
		default: return 0;                  // other
	}
}
const char* ClassName(VetClass c) {
	switch (c) {
		case VetClass::T1: return "t1";
		case VetClass::T2: return "t2";
		case VetClass::T3: return "t3";
		case VetClass::Command: return "command";
		case VetClass::SupportCommand: return "support_command";
		case VetClass::Experimental: return "experimental";
		default: return "other";
	}
}

const LevelList* ListNamed(const std::vector<LevelList>& lists, const std::string& name) {
	for (const LevelList& l : lists) if (l.name == name) return &l;
	return nullptr;
}

int32_t MaxLevel(const VetContext& cx) {
	return (cx.fixture != nullptr && cx.fixture->max_level >= 0) ? static_cast<int32_t>(cx.fixture->max_level) : cx.config.max_level;
}
float HealthStep(const VetContext& cx) {
	return (cx.fixture != nullptr && cx.fixture->health_step >= 0) ? cx.fixture->health_step : cx.config.health_step;
}
float HealFactor(const VetContext& cx) {    // V.heal_factor; below 0: nil
	return (cx.fixture != nullptr && cx.fixture->heal_factor >= 0) ? cx.fixture->heal_factor : cx.config.heal_factor;
}

// CommandList: nullptr for a unit that is not a command unit; an empty list for one with none
const std::vector<LevelValue>* CommandList(const VetContext& cx, const VetDef& d) {
	static const std::vector<LevelValue> none;
	if (!d.command) return nullptr;
	if (cx.fixture != nullptr && !cx.fixture->command_vet_mass.empty()) return &cx.fixture->command_vet_mass;
	const LevelList* own = ListNamed(cx.config.command_vet_mass, d.code);
	if (own == nullptr) own = ListNamed(cx.config.command_vet_mass, "default");
	return own != nullptr ? &own->levels : &none;
}

bool HealShare(const VetContext& cx, const VetDef& d, int32_t n, float& out) {
	if (d.command && cx.fixture == nullptr) {
		const LevelList* l = ListNamed(cx.config.command_heal, d.code);
		if (l != nullptr && n >= 1 && n <= static_cast<int32_t>(l->levels.size())) { out = l->levels[n - 1].value; return true; }
	}
	out = HealFactor(cx);
	return out >= 0;
}

bool ClassFactorOf(const VetContext& cx, VetClass cls, float& out) {
	const std::vector<ClassFactorConfig>& list = (cx.fixture != nullptr && !cx.fixture->factor_class.empty())
		? cx.fixture->factor_class : cx.config.factor_class;
	const std::string name = ClassName(cls);
	for (const ClassFactorConfig& c : list) if (c.name == name) { out = c.factor; return true; }
	return false;
}

DenseIndex::Slot Enter(VetState& s, int32_t unit) {
	if (!s.units.index.InRange(unit)) return DenseIndex::NONE;
	const DenseIndex::Slot slot = s.units.index.SlotOf(unit);
	if (slot != DenseIndex::NONE) return slot;
	const DenseIndex::Slot added = s.units.AddUnit(unit);
	Dbg("SLOT Enter unit=%d new slot=%d count=%d", unit, static_cast<int>(added), static_cast<int>(s.units.index.Size()));
	return added;
}
DenseIndex::Slot SlotOf(const VetState& s, int32_t unit) { return s.units.index.SlotOf(unit); }

void SetRegen(VetState& s, DenseIndex::Slot slot, int32_t unit, float r) {
	if (r <= 0) { s.regen[slot] = 0; s.regenerating.Erase(unit); }
	else { s.regen[slot] = r; s.regenerating.Insert(unit); }
}

void Publish(VetState& s, const VetContext& cx, int32_t unit, VetWorld& world) {
	const int32_t d = world.UnitDef(unit);
	if (d == NONE) return;
	world.WriteParams(unit, Mark(s, cx, unit, d));
}

void SetLevel(VetState& s, const VetContext& cx, int32_t unit, int32_t n, bool heal, VetWorld& world) {
	const int32_t d = world.UnitDef(unit);
	const VetDef* def = cx.defs.Unit(d);
	const DenseIndex::Slot slot = Enter(s, unit);
	if (def == nullptr || slot == DenseIndex::NONE) return;
	float hp = 0, mx = 0;
	const bool known = world.Health(unit, hp, mx);
	const float base = s.baseMax[slot] >= 0 ? s.baseMax[slot] : (known ? mx : def->health);
	s.baseMax[slot] = base;
	const float newMax = base * (1 + static_cast<float>(n) * HealthStep(cx));                   // REQ VET-002 R3
	world.SetMaxHealth(unit, newMax);
	hp = std::min(known ? hp : newMax, newMax);
	if (heal) {
		float share = 0;
		if (HealShare(cx, *def, n, share)) hp = std::min(newMax, hp + share * base);               // R4
		else if (cx.config.heal_on_level_up) hp = newMax;
	}
	world.SetHealth(unit, hp);
	s.level[slot] = static_cast<uint8_t>(n);
	SetRegen(s, slot, unit, RegenAt(cx, d, n));                                                  // R5
}

float CargoShare(const VetState& s, const VetContext& cx, int32_t c, int32_t d, VetWorld& world) {
	float hp = 0, mx = 0;
	const float f = (world.Health(c, hp, mx) && mx > 0) ? std::max(0.0f, std::min(1.0f, hp / mx)) : 0.0f;   // REQ ORD-014 R5
	const DenseIndex::Slot slot = SlotOf(s, c);
	const VetDef* def = cx.defs.Unit(d);
	const float cost = (slot != DenseIndex::NONE && s.cost[slot] >= 0) ? s.cost[slot] : (def != nullptr ? def->mass : 0.0f);
	Dbg("CargoShare c=%d def=%d slot=%d costCol=%g defMass=%g cost=%g hp=%g max=%g frac=%g share=%g", c, d, static_cast<int>(slot),
		slot != DenseIndex::NONE ? s.cost[slot] : -999.0f, def != nullptr ? def->mass : -999.0f, cost, hp, mx, f, cost * f);
	return cost * f;
}

std::vector<float>& Due(VetState& s, DenseIndex::Slot t, int32_t step) {
	if (s.cargoStep[t] != step) { s.cargoDue[t].clear(); s.cargoStep[t] = step; }   // stale entries dropped
	return s.cargoDue[t];
}

void LiveCargo(VetState& s, const VetContext& cx, int32_t t, int32_t step, std::vector<float>& out, VetWorld& world) {
	std::vector<int32_t> list;
	world.Cargo(t, list);
	for (int32_t c : list) {
		const DenseIndex::Slot slot = Enter(s, c);
		if (slot == DenseIndex::NONE || s.cargoPaid[slot] == step) continue;
		s.cargoPaid[slot] = step;
		out.push_back(CargoShare(s, cx, c, world.UnitDef(c), world));
		LiveCargo(s, cx, c, step, out, world);
	}
}

void Pay(VetState& s, const VetContext& cx, int32_t u, int32_t team, int32_t attacker, float mass, VetWorld& world) {
	if (mass <= 0) { Dbg("Pay u=%d attacker=%d mass=%g: mass<=0, return", u, attacker, mass); return; }
	const DenseIndex::Slot slot = SlotOf(s, u);
	float sum = slot != DenseIndex::NONE ? s.dealtSum[slot] : 0.0f;
	Dbg("Pay u=%d team=%d attacker=%d mass=%g slot=%d dealtSum=%g dealtCount=%d", u, team, attacker, mass, static_cast<int>(slot), sum,
		slot != DenseIndex::NONE ? static_cast<int>(s.dealt[slot].size()) : -1);
	if (sum > 0) {
		std::vector<VetShare> paid;
		float paidSum = 0;
		for (const VetShare& sh : s.dealt[slot]) {                    // ascending attacker (the Lua: pairs, C-VET-1)
			const int32_t at = world.ValidUnit(sh.attacker) ? world.UnitTeam(sh.attacker) : NONE;
			if (at != NONE && !world.Allied(team, at)) { paid.push_back(sh); paidSum += sh.damage; }
		}
		if (cx.config.lost_share == REDISTRIBUTE) sum = paidSum;
		Dbg("Pay u=%d paid=%d paidSum=%g sum=%g", u, static_cast<int>(paid.size()), paidSum, sum);
		for (const VetShare& sh : paid) Dbg("Pay u=%d -> attacker=%d damage=%g credit=%g", u, sh.attacker, sh.damage, mass * sh.damage / sum);
		for (const VetShare& sh : paid) Credit(s, cx, sh.attacker, mass * sh.damage / sum, world);   // REQ VET-003 R1
	} else {
		Dbg("Pay u=%d no dealt: whole mass %g to attacker=%d", u, mass, attacker);
		Credit(s, cx, attacker, mass, world);                                                          // REQ VET-001 R1
	}
}

} // namespace

void VetState::Init(int32_t maxUnits) {
	Dbg("SLOT VetState::Init maxUnits=%d: every slot cleared", maxUnits);
	units.Init(maxUnits);
	units.Own(xp, 0.0f);
	units.Own(hasXp, uint8_t{0});
	units.Own(level, uint8_t{0});
	units.Own(baseMax, -1.0f);
	units.Own(cost, -1.0f);
	units.Own(regen, 0.0f);
	units.Own(captureNow, uint8_t{0});
	units.Own(dealt);
	units.Own(dealtSum, 0.0f);
	units.Own(victims);
	units.Own(cargoDue);
	units.Own(cargoStep, NONE);
	units.Own(cargoPaid, NONE);
	units.Own(heldBy, NONE);
	units.Own(heldStep, NONE);
	regenerating.Init(maxUnits);
}

float ClassFactor(const VetContext& cx, VetClass cls) {
	float f = 0;
	return ClassFactorOf(cx, cls, f) ? f : 0.0f;
}

float Factor(const VetContext& cx, int32_t unitDef) {
	if (cx.fixture != nullptr && cx.fixture->factor >= 0) return cx.fixture->factor;
	const VetDef* d = cx.defs.Unit(unitDef);
	if (d == nullptr) return cx.config.factor_default;
	if (d->ownFactor >= 0) return d->ownFactor;                                                   // R3: the unit's own data
	for (const UnitFactorConfig& u : cx.config.factor_of) if (u.code == d->code) return u.factor;
	float f = 0;
	if (ClassFactorOf(cx, d->cls, f)) return f;                                                   // R3, R4
	if (d->tier >= 1 && d->tier <= TIERS && cx.config.factor_tier[d->tier - 1] >= 0) return cx.config.factor_tier[d->tier - 1];
	return cx.config.factor_default;
}

bool Threshold(const VetContext& cx, int32_t unitDef, int32_t n, float& out) {
	if (n > MaxLevel(cx)) return false;
	const VetDef* d = cx.defs.Unit(unitDef);
	if (d == nullptr) return false;
	if (const std::vector<LevelValue>* list = CommandList(cx, *d)) {
		if (n > static_cast<int32_t>(list->size())) return false;
		float s = 0;
		for (int32_t i = 0; i < n; ++i) s += (*list)[i].value;                                    // REQ VET-003 R2: cumulative
		out = s;
		return true;
	}
	const float own = (cx.fixture != nullptr && cx.fixture->own_mass >= 0) ? cx.fixture->own_mass : d->mass;
	if (own <= 0) return false;
	out = static_cast<float>(n) * Factor(cx, unitDef) * own;                                     // REQ VET-001 R3
	return true;
}

float RegenAt(const VetContext& cx, int32_t unitDef, int32_t n) {
	if (n <= 0) return 0;
	const std::vector<LevelValue>* row = nullptr;
	if (cx.fixture != nullptr) {
		row = cx.fixture->regen_row.empty() ? nullptr : &cx.fixture->regen_row;                  // a fixture: its own row only
	} else if (!cx.config.regen_rows.empty()) {
		const VetDef* d = cx.defs.Unit(unitDef);
		int32_t r = d != nullptr ? RowOf(d->cls) : 0;
		if (r < NAVAL_ROW_LIMIT && d != nullptr && d->naval) r += 1;                               // naval: one row up
		const LevelList* l = ListNamed(cx.config.regen_rows, ROWS[r]);
		row = l != nullptr ? &l->levels : nullptr;
	}
	if (row == nullptr || row->empty()) return 0;
	return (*row)[std::min<size_t>(static_cast<size_t>(n), row->size()) - 1].value;
}

VetMark Mark(const VetState& s, const VetContext& cx, int32_t unit, int32_t unitDef) {
	VetMark m;
	const DenseIndex::Slot slot = SlotOf(s, unit);
	const int32_t n = slot != DenseIndex::NONE ? s.level[slot] : 0;
	m.level = n;
	m.xp = slot != DenseIndex::NONE ? s.xp[slot] : 0.0f;
	float t = 0;
	m.prev = (n > 0 && Threshold(cx, unitDef, n, t)) ? t : 0.0f;
	m.next = Threshold(cx, unitDef, n + 1, t) ? t : 0.0f;
	m.regen = slot != DenseIndex::NONE ? s.regen[slot] : 0.0f;
	return m;
}

void Credit(VetState& s, const VetContext& cx, int32_t unit, float mass, VetWorld& world) {
	if (!world.ValidUnit(unit)) { Dbg("Credit unit=%d mass=%g: invalid, return", unit, mass); return; }
	if (world.DeadUnit(unit)) { Dbg("Credit unit=%d mass=%g: dead, return", unit, mass); return; }
	const int32_t d = world.UnitDef(unit);
	const VetDef* def = cx.defs.Unit(d);
	if (def == nullptr || !def->canGain) { Dbg("Credit unit=%d mass=%g def=%d: %s, return", unit, mass, d, def == nullptr ? "no def" : "!canGain"); return; }   // REQ VET-001 R5
	const DenseIndex::Slot slot = Enter(s, unit);
	if (slot == DenseIndex::NONE) { Dbg("Credit unit=%d mass=%g: no slot, return", unit, mass); return; }
	const int32_t n = s.level[slot];
	const float xpBefore = s.xp[slot];
	float nxt = 0;
	if (Threshold(cx, d, n + 1, nxt)) {
		float prev = 0;
		if (!(n > 0 && Threshold(cx, d, n, prev))) prev = 0;
		s.xp[slot] += std::min(mass, nxt - prev);                                                // REQ VET-002 R1
		s.hasXp[slot] = 1;
		Dbg("Credit unit=%d mass=%g n=%d nxt=%g prev=%g xp %g -> %g%s", unit, mass, n, nxt, prev, xpBefore, s.xp[slot],
			s.xp[slot] >= nxt - cx.config.level_epsilon ? " LEVEL UP" : "");
		if (s.xp[slot] >= nxt - cx.config.level_epsilon) SetLevel(s, cx, unit, n + 1, true, world);
	} else {
		s.xp[slot] += mass;                                                                       // after the last level
		s.hasXp[slot] = 1;
		Dbg("Credit unit=%d mass=%g n=%d no next level: xp %g -> %g", unit, mass, n, xpBefore, s.xp[slot]);
	}
	Publish(s, cx, unit, world);
}

void SetBase(VetState& s, const VetContext& cx, int32_t unit, float maxHealth, VetWorld& world) {
	const DenseIndex::Slot slot = Enter(s, unit);
	if (slot == DenseIndex::NONE) return;
	s.baseMax[slot] = maxHealth;
	if (s.hasXp[slot] != 0 || s.level[slot] != 0) {                                              // xp[u] or level[u] (C-VET-3)
		const int32_t d = world.UnitDef(unit);
		SetRegen(s, slot, unit, d != NONE ? RegenAt(cx, d, s.level[slot]) : 0.0f);
		Publish(s, cx, unit, world);
	}
}

void SetCost(VetState& s, int32_t unit, float mass) {
	const DenseIndex::Slot slot = Enter(s, unit);
	Dbg("SLOT SetCost unit=%d slot=%d mass=%g", unit, static_cast<int>(slot), mass);
	if (slot != DenseIndex::NONE) s.cost[slot] = mass;
}

void Carry(VetState& s, int32_t unit, bool hasXp, float xp, int32_t level) {
	const DenseIndex::Slot slot = Enter(s, unit);
	Dbg("SLOT Carry (xp/level reset) unit=%d slot=%d hasXp=%d xp=%g level=%d", unit, static_cast<int>(slot), hasXp ? 1 : 0, xp, level);
	if (slot == DenseIndex::NONE) return;
	s.hasXp[slot] = hasXp ? 1 : 0;
	s.xp[slot] = hasXp ? xp : 0.0f;
	s.level[slot] = static_cast<uint8_t>(level);
}

void Rebuild(VetState& s, const VetContext& cx, int32_t unit, VetWorld& world) {
	const int32_t d = world.ValidUnit(unit) ? world.UnitDef(unit) : NONE;
	const DenseIndex::Slot slot = SlotOf(s, unit);
	Dbg("SLOT Rebuild unit=%d def=%d slot=%d hasXp=%d level=%d", unit, d, static_cast<int>(slot),
		slot != DenseIndex::NONE ? static_cast<int>(s.hasXp[slot]) : -1, slot != DenseIndex::NONE ? static_cast<int>(s.level[slot]) : -1);
	if (d == NONE || slot == DenseIndex::NONE || s.hasXp[slot] == 0) return;
	int32_t n = 0;
	float t = 0;
	while (Threshold(cx, d, n + 1, t) && !(s.xp[slot] < t - cx.config.level_epsilon)) n += 1;
	if (n != s.level[slot]) SetLevel(s, cx, unit, n, false, world);
	Publish(s, cx, unit, world);
}

void VetUnitDamaged(VetState& s, const VetDamage& e, VetWorld& world) {
	if (e.paralyzer || e.damage <= 0 || e.attacker == NONE || e.attacker == e.unit || e.attackerTeam == NONE
		|| world.Allied(e.team, e.attackerTeam)) return;
	float damage = e.damage;
	float hp = 0, mx = 0;
	if (world.Health(e.unit, hp, mx) && mx > 0) damage = std::min(damage, mx);
	const DenseIndex::Slot v = Enter(s, e.unit);
	const DenseIndex::Slot a = Enter(s, e.attacker);
	if (v == DenseIndex::NONE || a == DenseIndex::NONE) return;
	std::vector<VetShare>& t = s.dealt[v];
	const auto it = std::lower_bound(t.begin(), t.end(), e.attacker, [](const VetShare& x, int32_t id) { return x.attacker < id; });
	if (it != t.end() && it->attacker == e.attacker) it->damage += damage;
	else t.insert(it, VetShare{e.attacker, damage});
	s.dealtSum[v] += damage;
	std::vector<int32_t>& h = s.victims[a];
	const auto hv = std::lower_bound(h.begin(), h.end(), e.unit);
	if (hv == h.end() || *hv != e.unit) h.insert(hv, e.unit);
}

void VetNoteLethal(VetState& s, int32_t t, int32_t step, VetWorld& world) {
	std::vector<int32_t> list;
	world.Cargo(t, list);
	for (int32_t c : list) {
		const DenseIndex::Slot slot = Enter(s, c);
		if (slot == DenseIndex::NONE) continue;
		s.heldBy[slot] = t;
		s.heldStep[slot] = step;
	}
}

void CreditCargo(VetState& s, const VetContext& cx, int32_t t, int32_t team, int32_t attacker, int32_t attackerTeam, int32_t step,
	VetWorld& world) {
	if (!(attacker != NONE && attacker != t && attackerTeam != NONE) || world.Allied(team, attackerTeam)) return;
	std::vector<float> shares;
	LiveCargo(s, cx, t, step, shares, world);
	for (float m : shares) Pay(s, cx, t, team, attacker, m, world);
}

void VetUnitDestroyed(VetState& s, const VetContext& cx, const VetDeath& e, int32_t step, VetWorld& world) {
	const int32_t u = e.unit;
	const bool enemyKill = e.attacker != NONE && e.attacker != u && e.attackerTeam != NONE && !world.Allied(e.team, e.attackerTeam);
	int32_t t = world.Carrier(u);                                          // the engine clears the link first
	const DenseIndex::Slot us = SlotOf(s, u);
	const bool paidNow = us != DenseIndex::NONE && s.cargoPaid[us] == step;
	Dbg("VetUnitDestroyed u=%d step=%d enemyKill=%d t=%d us=%d paidNow=%d heldBy=%d heldStep=%d", u, step, enemyKill ? 1 : 0, t,
		static_cast<int>(us), paidNow ? 1 : 0, us != DenseIndex::NONE ? s.heldBy[us] : -999, us != DenseIndex::NONE ? s.heldStep[us] : -999);
	if (!enemyKill && t != NONE && !paidNow) {                                                    // ORD-014 R1, R5
		const float own = CargoShare(s, cx, u, e.unitDef, world);
		const DenseIndex::Slot ts = Enter(s, t);
		const DenseIndex::Slot us2 = SlotOf(s, u);                         // Enter may have added t only; u's slot is stable
		if (ts != DenseIndex::NONE) {
			std::vector<float>& due = Due(s, ts, step);
			due.push_back(own);
			if (us2 != DenseIndex::NONE && s.cargoStep[us2] == step)
				for (float m : s.cargoDue[us2]) due.push_back(m);                                   // R4 nesting
			Dbg("VetUnitDestroyed u=%d own=%g -> t=%d ts=%d due.size=%d cargoStep[ts]=%d", u, own, t, static_cast<int>(ts),
				static_cast<int>(due.size()), s.cargoStep[ts]);
		} else {
			Dbg("VetUnitDestroyed u=%d own=%g t=%d: no slot for t", u, own, t);
		}
	}
	if (enemyKill) {
		const DenseIndex::Slot slot = SlotOf(s, u);
		const VetDef* def = cx.defs.Unit(e.unitDef);
		float mass = (slot != DenseIndex::NONE && s.cost[slot] >= 0) ? s.cost[slot] : (def != nullptr ? def->mass : 0.0f);
		float progress = 0;
		if (world.BeingBuilt(u, progress)) mass *= std::max(0.0f, std::min(1.0f, progress));     // REQ VET-001 R1
		Pay(s, cx, u, e.team, e.attacker, mass, world);
		std::vector<float> shares;
		const DenseIndex::Slot slot2 = SlotOf(s, u);
		Dbg("EnemyKill u=%d mass=%g slot2=%d cargoStep=%d step=%d dueSize=%d", u, mass, static_cast<int>(slot2),
			slot2 != DenseIndex::NONE ? s.cargoStep[slot2] : -999, step, slot2 != DenseIndex::NONE ? static_cast<int>(s.cargoDue[slot2].size()) : -1);
		if (slot2 != DenseIndex::NONE && s.cargoStep[slot2] == step) shares = s.cargoDue[slot2];
		LiveCargo(s, cx, u, step, shares, world);
		Dbg("EnemyKill u=%d shares.size=%d", u, static_cast<int>(shares.size()));
		for (size_t i = 0; i < shares.size(); ++i) Dbg("EnemyKill u=%d share[%d]=%g", u, static_cast<int>(i), shares[i]);
		for (float m : shares) Pay(s, cx, u, e.team, e.attacker, m, world);                       // ORD-014 R5
	}
	const DenseIndex::Slot slot = SlotOf(s, u);
	if (slot != DenseIndex::NONE) {
		for (int32_t v : s.victims[slot]) {                                // its share stays in the sum
			const DenseIndex::Slot vs = SlotOf(s, v);
			if (vs == DenseIndex::NONE) continue;
			std::vector<VetShare>& d = s.dealt[vs];
			d.erase(std::remove_if(d.begin(), d.end(), [u](const VetShare& x) { return x.attacker == u; }), d.end());
		}
		for (const VetShare& sh : s.dealt[slot]) {
			const DenseIndex::Slot as = SlotOf(s, sh.attacker);
			if (as == DenseIndex::NONE) continue;
			std::vector<int32_t>& h = s.victims[as];
			h.erase(std::remove(h.begin(), h.end(), u), h.end());
		}
		Dbg("SLOT RemoveUnit unit=%d slot=%d step=%d cost=%g count=%d", u, static_cast<int>(slot), step, s.cost[slot],
			static_cast<int>(s.units.index.Size()));
		s.units.RemoveUnit(u);
	}
	else Dbg("SLOT VetUnitDestroyed unit=%d step=%d: had no slot", u, step);
	s.regenerating.Erase(u);
}

void VetAllowTransfer(VetState& s, int32_t unit, bool capture) {
	Dbg("SLOT VetAllowTransfer unit=%d capture=%d slot=%d", unit, capture ? 1 : 0, static_cast<int>(SlotOf(s, unit)));
	if (capture) {
		const DenseIndex::Slot slot = Enter(s, unit);
		if (slot != DenseIndex::NONE) s.captureNow[slot] = 1;
	} else if (const DenseIndex::Slot slot = SlotOf(s, unit); slot != DenseIndex::NONE) {
		s.captureNow[slot] = 0;
	}
}

void VetUnitGiven(VetState& s, const VetContext& cx, int32_t unit, VetWorld& world) {
	Dbg("SLOT VetUnitGiven unit=%d slot=%d", unit, static_cast<int>(SlotOf(s, unit)));
	if (const DenseIndex::Slot slot = SlotOf(s, unit); slot != DenseIndex::NONE) s.captureNow[slot] = 0;
	Rebuild(s, cx, unit, world);
}

void RunRegen(VetState& s, const VetContext& cx, VetWorld& world) {
	const float sps = static_cast<float>(std::max<int32_t>(1, cx.stepsPerSecond));
	std::vector<int32_t> ids(s.regenerating.begin(), s.regenerating.end());   // order-free: each unit alone
	for (int32_t u : ids) {
		const DenseIndex::Slot slot = SlotOf(s, u);
		if (slot == DenseIndex::NONE) continue;
		float hp = 0, mx = 0;
		if (world.Health(u, hp, mx) && hp > 0 && hp < mx) world.SetHealth(u, std::min(mx, hp + s.regen[slot] / sps));
	}
}

} // namespace KT1::Core::Veterancy
