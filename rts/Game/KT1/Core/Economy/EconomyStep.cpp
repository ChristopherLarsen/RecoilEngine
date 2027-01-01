/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: see EconomyStep.h. The order of the passes and of every float operation is game_eco.lua's.

#include "EconomyStep.h"
#include "Game/KT1/Core/Common/EcoScale.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Economy {

namespace {

constexpr float HALF = 0.5f;                 // DESIGN: round half up, as the Lua's floor(x + 0.5)
constexpr int32_t REQUESTS_PER_UNIT = 1;     // DESIGN: room for one request a unit

// seconds to whole steps or settles, in the Lua's float
int32_t Count(float seconds, float perSecond) { return static_cast<int32_t>(std::floor(seconds * perSecond + HALF)); }

} // namespace

void EconomyStep::Init(int32_t maxUnits, int32_t teams, const StepValues& v) {
	values = v;
	ledger.Init(maxUnits);
	settlement.Init(teams, maxUnits * REQUESTS_PER_UNIT, maxUnits, values.accountingUnit);
	armies.assign(static_cast<size_t>(std::max<int32_t>(0, teams)), {});
	pending.clear();
	current.clear();
	pending.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
	current.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
	granted.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
	fields.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
	settling = false;
}

void EconomyStep::Destroyed(UnitId unit) {
	ledger.Destroyed(unit);
	if (!settling) return;
	for (Standing& s : settlement.StandingUnits())
		if (s.unit == unit) s.alive = false;
}

void EconomyStep::Request(const struct Request& request) {
	struct Request r = request;
	if (ValidTeam(r.team)) pending.push_back(r);
}

void EconomyStep::Gain(int32_t team, Resource res, float amount) {
	if (!ValidTeam(team)) return;
	Team& t = armies[static_cast<size_t>(team)];
	if (res == MASS) {
		t.gain.m = t.gain.m + amount;
		t.gainMass = true;
	} else {
		t.gain.e = t.gain.e + amount;
		t.gainEnergy = true;
	}
}

namespace {

// PARITY: when an army's converters go off (energy low, or less room than it uses) and come back.
// lua.nx2 lua/shared/FabricatorBehaviorParams.lua:2-6 and
// lua/aibrains/components/EnergyManagerBrainComponent.lua:165-216 (trend -1 a tick there)
// The energies are the original's (Core/Common/EcoScale.h).
constexpr float OFF_FILL = 0.8f;           // of the storage
constexpr float OFF_STORED = 105000.0f;    // energy; a store this large is never short
constexpr float ON_FILL = 0.9f;            // of the storage
constexpr float ON_STORED = 108000.0f;     // energy
constexpr float ON_TREND = -10.0f;         // energy per second; a near-full store may drain this fast

} // namespace

// each human army switches at most one converter per settle, in unit id order
// KT1 hot
void EconomyStep::ToggleConverters(const World& world) {
	toggled.assign(armies.size(), false);
	for (const UnitId unit : ledger.Upkeeps()) {
		UnitEconomy& u = ledger.At(unit);
		if (!u.def.converter || !world.Active(unit)) continue;
		const int32_t team = world.Team(unit);
		if (!ValidTeam(team)) continue;
		// PARITY:EC6b lua.nx2 lua/aibrain.lua:79-92: a computer's army has no such manager; its converters run on, on the share they get
		if (!world.Human(team)) {
			u.idled = false;
			continue;
		}
		if (toggled[static_cast<size_t>(team)]) continue;
		const float stored = world.Stored(team).e;
		const float storage = world.Storage(team).e;
		const float drawn = settlement.ArmyOf(team).drawn.e;           // the last settle's, not the average (component:159)
		const float room = storage - drawn;                                // what is left above one settle's use
		const float usage = drawn * values.settlesPerSecond;
		// PARITY:EC6a the blueprint's use, without a neighbour's discount (component:178-181, 213-216)
		const float draw = u.def.upkeep.e / values.settlesPerSecond;
		const bool off = room <= 0 || (stored < storage * OFF_FILL && stored < Eco().Energy(OFF_STORED) && stored < room * OFF_FILL);
		const bool on = !off && (stored >= storage * ON_FILL || stored > Eco().Energy(ON_STORED)
			|| (stored >= room && Income(team, ENERGY, world) - usage >= Eco().Energy(ON_TREND)));
		// PARITY: 09-033. Only restarting needs room for another draw. A large
		// converter must still shut down when the army loses storage.
		// the original leaves a converter on whose draw is above the room left (component:181)
		if (u.idled ? !(on && draw <= room) : !(off && !(room > 0 && draw > room))) continue;
		u.idled = !u.idled;
		toggled[static_cast<size_t>(team)] = true;
	}
}

// PARITY:09-034. Each active generator supplies its base output plus demand beyond
// the other producers' income. Read the prior output of its peers before updating any of them.
// KT1 hot
void EconomyStep::UpdateInfiniteGenerators(const World& world) {
	const auto& producers = ledger.Producers();
	if (std::none_of(producers.begin(), producers.end(), [&](UnitId id) {
		const auto& u = ledger.At(id);
		return u.def.infinite && !u.productionOff;
	})) return;
	for (int32_t team = 0; team < Teams(); ++team) {
		Amounts income;
		bool active = false;
		for (const UnitId unit : ledger.Producers()) {
			if (!ledger.Produces(unit) || world.Team(unit) != team) continue;
			const UnitEconomy& u = ledger.At(unit);
			if (u.def.infinite && !u.productionOff) active = true;
			const Amounts booked = ledger.Booked(unit);
			income.m += booked.m;
			income.e += booked.e;
		}
		if (!active) continue;
		const Army& a = settlement.ArmyOf(team);
		const auto output = [&](float Amounts::*resource, const UnitEconomy& u) {
			const float needed = (a.request.*resource + a.standingSum.*resource) * values.settlesPerSecond;
			const float others = income.*resource - u.dynamicProduction.*resource;
			return std::min(u.def.productionCap.*resource, u.def.production.*resource + std::max(0.0f, needed - others));
		};
		for (const UnitId unit : ledger.Producers()) {
			if (!ledger.Produces(unit) || world.Team(unit) != team) continue;
			UnitEconomy& u = ledger.At(unit);
			if (u.def.infinite && !u.productionOff)
				u.dynamicProduction = {output(&Amounts::m, u), output(&Amounts::e, u)};
		}
	}
}

// KT1 hot
void EconomyStep::OpenUpkeep(Step now, const World& world) {
	for (const UnitId unit : ledger.Upkeeps()) {
		UnitEconomy& u = ledger.At(unit);
		bool active = world.Active(unit);
		if (u.def.converter) {
			if (!active) u.idled = true;                               // switched on again, it waits for spare energy
			active = active && !u.idled;
		}
		const int32_t team = world.Team(unit);
		const bool waits = !active || (u.upkeep.restartAt != NO_STEP && now < u.upkeep.restartAt);
		if (!waits) u.team = team;
		Amounts per;
		if (BeginUpkeep(u.upkeep, active, now, !waits && world.Free(team), u.adjacency.upkeep, values.settlesPerSecond, per))
			settlement.AddStanding(unit, team, per);
	}
}

void EconomyStep::FeedUpgrades(const World& world) {
	for (const UnitId unit : ledger.Producers()) {
		UnitEconomy& u = ledger.At(unit);
		u.feed = -1;
		if (u.def.natural || u.def.infinite || !u.hasUpkeep || !u.upkeep.hasShare || !world.Upgrading(unit)) continue;
		const int32_t team = world.Team(unit);
		if (team < 0 || team >= Teams()) continue;
		Amounts per = {0, u.upkeep.perSecond.e * u.adjacency.upkeep};
		for (const struct Request& r : pending) {
			if (r.unit != unit || r.team != team) continue;
			per.m += r.amount.m * values.settlesPerSecond;
			per.e += r.amount.e * values.settlesPerSecond;
		}
		const Army& a = settlement.ArmyOf(team);
		u.feed = UpgradingFeed(world.Paused(unit), u.upkeep.share, a.share[MASS], a.share[ENERGY], world.Stored(team), per,
			a.income, a.request);
	}
}

// KT1 hot
void EconomyStep::OpenIncome(const World& world) {
	for (const UnitId unit : ledger.Producers()) {
		const int32_t team = world.Team(unit);
		if (team < 0 || !ledger.Produces(unit)) continue;
		const Amounts booked = ledger.Booked(unit);
		const float scale = world.IncomeScale(team);
		settlement.AddIncome(team, MASS, booked.m * scale / values.settlesPerSecond);
		settlement.AddIncome(team, ENERGY, booked.e * scale / values.settlesPerSecond);
		++ledger.At(unit).booked;
	}
	for (int32_t team = 0; team < Teams(); ++team) {
		Team& t = armies[static_cast<size_t>(team)];
		if (t.gainMass) settlement.AddIncome(team, MASS, t.gain.m);
		if (t.gainEnergy) settlement.AddIncome(team, ENERGY, t.gain.e);
		t.gain = {};
		t.gainMass = false;
		t.gainEnergy = false;
	}
}

void EconomyStep::Open(Step now, const World& world) {
	ToggleConverters(world);   // before Begin: it reads the last settle's draw
	FeedUpgrades(world);       // and this one its shares
	settlement.Begin();
	for (const Grant& g: granted)
		if (ledger.Valid(g.unit)) ledger.At(g.unit).displayDraw = {};
	granted.clear();
	fields.clear();
	OpenUpkeep(now, world);
	for (int32_t team = 0; team < Teams(); ++team) {
		settlement.SetStore(team, world.Stored(team), world.Storage(team));
		armies[static_cast<size_t>(team)].requested = {};
	}
	current.swap(pending);
	pending.clear();
	settlement.AddRequests(current);
	for (const struct Request& r : current)
		if (r.amount.m > 0 && r.amount.e > 0) settlement.Join(r.team, world.Payer(r));
	UpdateInfiniteGenerators(world);
	OpenIncome(world);
	settlement.Share();
	cursor = 0;
	taken = false;
	settling = true;
}

// KT1 hot
bool EconomyStep::Next(Grant& grant) {
	if (!settling || taken || cursor >= current.size()) return false;
	const struct Request& r = current[cursor];
	grant = {r.consumer, r.tag, r.unit, settlement.Draw(cursor)};
	Amounts& requested = armies[static_cast<size_t>(r.team)].requested;
	requested.m = requested.m + r.amount.m * grant.share;
	requested.e = requested.e + r.amount.e * grant.share;
	granted.push_back(grant);
	taken = true;
	return true;
}

void EconomyStep::Done(bool ok) {
	if (!taken) return;
	if (!ok) {
		settlement.Refund(cursor);
	} else if (ledger.Valid(current[cursor].unit)) {
		const auto& request = current[cursor];
		auto& used = ledger.At(request.unit).displayDraw;
		const float scale = granted.back().share * values.settlesPerSecond;
		used.m += request.amount.m * scale;
		used.e += request.amount.e * scale;
	}
	taken = false;
	++cursor;
}

// KT1 hot
void EconomyStep::CloseStanding(Step now) {
	settlement.DrawStanding();
	const std::span<Standing> standing = settlement.StandingUnits();
	for (size_t i = 0; i < standing.size(); ++i) {
		const Standing& s = standing[i];
		if (!s.alive || !ledger.At(s.unit).hasUpkeep) continue;
		UnitEconomy& u = ledger.At(s.unit);
		const float own = u.def.restartDelay;
		const Step delay = Count(own >= 0 ? own : values.stallRestartSeconds, values.stepsPerSecond);
		EndUpkeep(u.upkeep, settlement.ShareOfStanding(i), now, u.def.Field(), delay);
	}
}

void EconomyStep::CloseArmies(Step now) {
	const int32_t window = Count(values.powerWindowSeconds, values.settlesPerSecond);
	const Step wait = Count(values.fieldRestartSeconds, values.stepsPerSecond);
	for (int32_t team = 0; team < Teams(); ++team) {
		const Army& a = settlement.ArmyOf(team);
		Team& t = armies[static_cast<size_t>(team)];
		// Empty ticks have no unmet demand. Let the previous stall age out.
		if (!a.active && !t.hasPower) continue;
		t.power.Settle(a.share[ENERGY], now, window, wait);
		t.hasPower = true;
		t.drawnTotal.m = t.drawnTotal.m + a.drawn.m;
		t.drawnTotal.e = t.drawnTotal.e + a.drawn.e;
	}
}

void EconomyStep::Close(Step now, const World& world) {
	if (!settling) return;
	CloseStanding(now);
	CloseArmies(now);
	settlement.Overflow(world);
	// the average's weight: a settle's share of the averaging time (the Lua's SETTLE / 15 at 30 steps a second)
	const float weight = static_cast<float>(values.stepsPerSettle) / static_cast<float>(Count(values.spendSeconds, values.stepsPerSecond));
	const float tps = values.settlesPerSecond;
	for (int32_t team = 0; team < Teams(); ++team) {
		const Army& a = settlement.ArmyOf(team);
		Spend& s = armies[static_cast<size_t>(team)].spend;
		if (!a.active) {
			s = {};
			continue;
		}
		s.requested.m = s.requested.m + (a.request.m * tps - s.requested.m) * weight;
		s.requested.e = s.requested.e + (a.request.e * tps - s.requested.e) * weight;
		s.granted.m = s.granted.m + (a.drawn.m * tps - s.granted.m) * weight;
		s.granted.e = s.granted.e + (a.drawn.e * tps - s.granted.e) * weight;
	}
	// REQ ECO-003 v9 R5: the original's EnergyDepleted trigger (the store's ratio at or below 0) switches maintained
	// intel off; it comes back at the energy return level (the shields' rule, EnergyReturn)
	for (int32_t team = 0; team < Teams(); ++team) {
		const Army& a = settlement.ArmyOf(team);
		if (!a.active) continue;
		bool& depleted = armies[static_cast<size_t>(team)].depleted;
		const float stored = settlement.Store(team).e;
		if (stored <= 0) depleted = true;
		else if (depleted && values.energyReturn.Reached(stored, a.max.e)) depleted = false;
	}
	CloseFields();
	settling = false;
}

// ECO-003 v9 R5 (a): a field is at full range while its averaged power fraction is above zero and its army's store
// has not run empty (or has come back to the return level); otherwise off. The range is never scaled by the fraction.
// KT1 hot
void EconomyStep::CloseFields() {
	for (const UnitId unit : ledger.Upkeeps()) {
		UnitEconomy& u = ledger.At(unit);
		if (!u.def.Field()) continue;
		const bool on = u.upkeep.pay && !u.productionOff && !u.workSuspended && !Depleted(u.team) && FieldFraction(u.team) > 0;
		const float fraction = on ? 1.0f : 0.0f;
		if (u.hasFraction && fraction == u.fraction) continue;
		u.hasFraction = true;
		u.fraction = fraction;
		float range = 0;
		if (u.def.radar > 0 && FieldRange(u.def.radar, fraction, u.hasRadar, u.radar, values.fieldStep, range)) {
			u.hasRadar = true;
			u.radar = range;
			fields.push_back({unit, false, range});
		}
		if (u.def.sonar > 0 && FieldRange(u.def.sonar, fraction, u.hasSonar, u.sonar, values.fieldStep, range)) {
			u.hasSonar = true;
			u.sonar = range;
			fields.push_back({unit, true, range});
		}
	}
}

float EconomyStep::Income(int32_t team, Resource res, const World& world) const {
	float sum = 0;
	for (const UnitId unit : ledger.Producers()) {
		if (world.Team(unit) != team || !ledger.Produces(unit)) continue;
		const Amounts booked = ledger.Booked(unit);
		sum = sum + (res == MASS ? booked.m : booked.e);
	}
	return sum * world.IncomeScale(team);
}

float EconomyStep::PowerFraction(int32_t team) const {
	return ValidTeam(team) && armies[static_cast<size_t>(team)].hasPower ? armies[static_cast<size_t>(team)].power.RawFraction() : 1.0f;
}

float EconomyStep::FieldFraction(int32_t team) const {
	return ValidTeam(team) && armies[static_cast<size_t>(team)].hasPower ? armies[static_cast<size_t>(team)].power.Fraction() : 1.0f;
}

float EconomyStep::PowerScale(int32_t team) const {
	return ValidTeam(team) && armies[static_cast<size_t>(team)].hasPower ? armies[static_cast<size_t>(team)].power.Scale() : 1.0f;
}

float EconomyStep::FieldScale(UnitId unit) const {
	if (!ledger.Valid(unit)) return 1;
	const UnitEconomy& u = ledger.At(unit);
	// REQ ECO-003 v9 R5: a field keeps its full radius while any averaged power reaches it (original: CIntel sets
	// each radius once from the blueprint); it goes off only when the averaged share is zero.
	// A manual switch or an upgrade suspension turns the field off immediately.
	if (u.workSuspended || u.productionOff || (u.hasUpkeep && !u.upkeep.on && !u.upkeep.pay)) return 0;
	if (!(u.hasUpkeep && u.team >= 0 && u.upkeep.pay)) return 1;
	if (Depleted(u.team)) return 0;   // REQ ECO-003 v9 R5: off from an empty store to the return level
	return PowerScale(u.team) > 0 ? 1.0f : 0.0f;
}

Amounts EconomyStep::TotalDrawn(int32_t team) const { return ValidTeam(team) ? armies[static_cast<size_t>(team)].drawnTotal : Amounts{}; }
Amounts EconomyStep::RequestedDrawn(int32_t team) const { return ValidTeam(team) ? armies[static_cast<size_t>(team)].requested : Amounts{}; }
Amounts EconomyStep::RequestedAsked(int32_t team, UnitId unit) const {
	Amounts a;
	for (const struct Request& r : current)
		if (r.team == team && (unit == NO_UNIT || r.unit == unit)) { a.m = a.m + r.amount.m; a.e = a.e + r.amount.e; }
	return a;
}
Amounts EconomyStep::OverflowGiven(int32_t team) const { return ValidTeam(team) ? settlement.ArmyOf(team).given : Amounts{}; }
Spend EconomyStep::SpendOf(int32_t team) const { return ValidTeam(team) ? armies[static_cast<size_t>(team)].spend : Spend{}; }

} // namespace KT1::Core::Economy
