/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: see Settlement.h.

#include "Settlement.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Economy {

namespace {

constexpr float UNIT_SLACK = 1e-6f;         // DESIGN: a quotient a hair under a whole unit counts as that unit

// ECO-003 R3/R5/R9. Dividing by 0.001f can lose one unit (2 becomes 1999).
// Skip rotation only if every debit is already whole and none is left over.
bool ExactUpkeep(const auto& parts, float share, float units, float available, float unit) {
	constexpr float SCALE = 1000.0f;    // DESIGN: thousandths for the default accounting unit
	constexpr float LIMIT = 8388608.0f; // DESIGN: 2^23, exact integer increments
	if (unit != 1.0f / SCALE || units >= LIMIT || (units + 1) / SCALE != available) return false;
	float total = 0;
	for (const auto& p : parts) {
		const float debit = p.request * share;
		const float count = std::round(debit * SCALE);
		if (count < 1 || count / SCALE != debit) return false;
		total += count;
	}
	return total == units + 1;
}

float& Of(Amounts& a, int res) { return res == MASS ? a.m : a.e; }
float Of(const Amounts& a, int res) { return res == MASS ? a.m : a.e; }

float ShareFor(const Army& army, Amounts amount, bool joined) {   // ECO-003 R6: the smaller of the shares it takes part in
	if (joined) return std::min(army.share[MASS], army.share[ENERGY]);
	return std::min(amount.m > 0 ? army.share[MASS] : 1.0f, amount.e > 0 ? army.share[ENERGY] : 1.0f);
}

void AddDual(Army& a, Amounts amount) {
	if (!(amount.m > 0 && amount.e > 0)) return;
	a.dual.m = a.dual.m + amount.m;
	a.dual.e = a.dual.e + amount.e;
}

// in a two-sided shortage a consumer of both runs at the lower share, so what it leaves of the other resource goes to
// those that ask for that one alone
void Pool(Army& a) {
	const int low = a.share[MASS] < a.share[ENERGY] ? MASS : ENERGY;
	const int high = 1 - low;
	const float at = a.share[static_cast<size_t>(low)];
	if (!(a.share[static_cast<size_t>(high)] < 1)) return;
	const float alone = Of(a.request, high) - Of(a.dual, high);
	if (!(alone > 0)) return;
	const float rest = Of(a.available, high) - Of(a.dual, high) * at;
	a.share[static_cast<size_t>(high)] = std::max(a.share[static_cast<size_t>(high)], std::min(1.0f, rest / alone));
}

} // namespace

void Settlement::Init(int32_t teams, int32_t requestCount, int32_t standingCount, float accountingUnit) {
	unit = accountingUnit;
	armies.assign(static_cast<size_t>(std::max<int32_t>(0, teams)), {});
	turn.assign(armies.size() * RESOURCES, 0);
	standing.clear();
	standing.reserve(static_cast<size_t>(std::max<int32_t>(0, standingCount)));
	parts.clear();
	parts.reserve(static_cast<size_t>(std::max<int32_t>(0, standingCount) + std::max<int32_t>(0, requestCount)));
	room.clear();
	room.reserve(armies.size());
	requests = nullptr;
}

void Settlement::Begin() {
	for (Army& a : armies) a = Army{};
	standing.clear();
	joins.clear();
	requests = nullptr;
}

Army& Settlement::Active(int32_t team) {
	Army& a = armies[static_cast<size_t>(team)];
	a.active = true;
	return a;
}

void Settlement::SetStore(int32_t team, Amounts stored, Amounts max) {
	if (!Valid(team)) return;
	// REQ ECO-001 R6: a reduced capacity cannot fund work or become shareable income.
	armies[static_cast<size_t>(team)].stored = {std::min(stored.m, max.m), std::min(stored.e, max.e)};
	armies[static_cast<size_t>(team)].max = max;
}

// KT1 hot
void Settlement::AddStanding(UnitId unit, int32_t team, Amounts amount) {
	if (!Valid(team)) return;
	standing.push_back({unit, team, amount, -1, true});
	Amounts& sum = armies[static_cast<size_t>(team)].standingSum;
	sum.m = sum.m + amount.m;
	sum.e = sum.e + amount.e;
	AddDual(armies[static_cast<size_t>(team)], amount);
}

// KT1 hot
void Settlement::AddIncome(int32_t team, Resource res, float amount) {
	if (!Valid(team)) return;
	float& income = Of(Active(team).income, res);
	income = income + amount;
}

void Settlement::AddRequests(std::vector<Request>& list) {
	requests = &list;
	for (Request& r : list) {
		r.granted = -1;
		if (!Valid(r.team)) continue;
		Army& a = Active(r.team);
		a.request.m = a.request.m + r.amount.m;
		a.request.e = a.request.e + r.amount.e;
		AddDual(a, r.amount);
	}
}

void Settlement::Join(int32_t team, UnitId id) {
	if (Valid(team) && id != NO_UNIT) joins.emplace_back(team, id);
}

void Settlement::Share() {
	if (!joins.empty()) {
		std::sort(joins.begin(), joins.end());
		for (Standing& s : standing) {
			if ((s.amount.m > 0) == (s.amount.e > 0) || !std::binary_search(joins.begin(), joins.end(), std::pair{s.team, s.unit})) continue;
			s.joined = true;
			Army& a = armies[static_cast<size_t>(s.team)];
			a.dual.m = a.dual.m + s.amount.m;
			a.dual.e = a.dual.e + s.amount.e;
		}
	}
	for (Army& a : armies) {
		if (a.standingSum.m > 0 || a.standingSum.e > 0) {   // after the transient requests, as the Lua adds the sum
			a.active = true;
			a.request.m = a.request.m + a.standingSum.m;
			a.request.e = a.request.e + a.standingSum.e;
		}
		if (!a.active) continue;
		for (int res = 0; res < RESOURCES; ++res) {
			Of(a.available, res) = Of(a.stored, res) + Of(a.income, res);
			const float asked = Of(a.request, res);
			a.share[static_cast<size_t>(res)] = asked > 0 ? std::min(1.0f, Of(a.available, res) / asked) : 1.0f;   // ECO-003 R2 to R4
		}
		Pool(a);
	}
	for (int32_t team = 0; team < Teams(); ++team) {
		const Army& a = armies[static_cast<size_t>(team)];
		if (!a.active) continue;
		const int low = a.share[MASS] < a.share[ENERGY] ? MASS : ENERGY;
		Rotate(team, low);
		Rotate(team, 1 - low);
	}
}

// ECO-003 v6 R9: in a shortage, the consumers with a unit id that this resource binds get whole accounting units of
// share x request; the units left over go one each to them in unit id order, from a position that moves on every settle.
// KT1 hot
void Settlement::Rotate(int32_t team, int res) {
	Army& a = armies[static_cast<size_t>(team)];
	const float share = a.share[static_cast<size_t>(res)];
	const float other = a.share[static_cast<size_t>(1 - res)];
	// Pool can fully supply single-resource users even when the whole request
	// would not fit. A mixed job rounded up on the first pass still needs a cap.
	if (!(share > 0) || (share >= 1 && Of(a.request, res) <= Of(a.available, res))) return;
	parts.clear();
	float fixed = 0;
	float rounded = 0;
	float unbound = 0;
	const auto add = [&](UnitId id, Amounts amount, float& granted, bool joined) {
		const float asked = Of(amount, res);
		if (!(asked > 0)) return;
		const float target = ShareFor(a, amount, joined);
		if (!(target > 0)) return;
		// an ask of one resource whose share is less than a unit gets its exact share too: the last of a charge's tick (TickPay.h).
		// Rounded down it would get nothing on every settle, and alone it has no other's remainder to wait for
		const bool sliver = asked * target < unit && !(Of(amount, 1 - res) > 0);
		if (id == NO_UNIT || sliver || target >= 1 || (granted >= 0 && granted <= target)) {
			fixed += asked * (granted >= 0 ? granted : target);
			return;
		}
		if (granted >= 0) rounded += asked * granted;
		else unbound += asked * (joined ? target : share);
		parts.push_back({id, static_cast<uint32_t>(parts.size()), asked, 0, &granted, joined ? target : -1.0f});
	};
	if (requests != nullptr) {
		for (Request& r : *requests)
			if (r.team == team) add(r.unit, r.amount, r.granted, false);
	}
	const bool upkeepOnly = res == ENERGY && parts.empty() && a.dual.e == 0 && share < 1;
	for (Standing& s : standing)
		if (s.team == team) add(s.unit, s.amount, s.granted, s.joined);

	// REQ ECO-003 R6, R9: reserve the actual cost of mixed jobs rounded by the scarcer resource.
	// When that extra work would overspend this resource, give it its own limit too.
	const bool limitMixed = rounded > 0 && fixed + rounded + unbound > Of(a.available, res);
	if (rounded > 0 && !limitMixed) {
		fixed += rounded;
		std::erase_if(parts, [](const Part& p) { return *p.granted >= 0; });
	}
	const size_t n = parts.size();
	if (n == 0) return;
	std::sort(parts.begin(), parts.end(), [](const Part& x, const Part& y) { return x.unit != y.unit ? x.unit < y.unit : x.seq < y.seq; });
	const float units = std::floor((Of(a.available, res) - fixed) / unit + UNIT_SLACK);
	uint32_t& counter = turn[static_cast<size_t>(team) * RESOURCES + static_cast<size_t>(res)];
	const size_t start = counter % n;
	++counter;
	// unbound sums the raw debits in standing order. Unset grants keep that share in ShareOfStanding.
	if (upkeepOnly && fixed == 0 && unbound == a.available.e && ExactUpkeep(parts, share, units, unbound, unit)) return;
	float given = 0;
	for (Part& p : parts) {
		const float target = *p.granted >= 0 ? other : p.low >= 0 ? p.low : share;
		p.units = std::floor(target * p.request / unit + UNIT_SLACK);
		given = given + p.units;
	}
	// A mixed job can be the only one rounded up in the first pass. Let it use
	// a spare unit here too, or sub-unit shares could never advance.
	const float limit = static_cast<float>(limitMixed ? n : n - 1);
	const size_t left = static_cast<size_t>(std::max(0.0f, std::min(limit, units - given)));
	for (size_t j = 0; j < left; ++j) {
		Part& p = parts[(start + j) % n];
		p.units = p.units + 1;
	}
	for (const Part& p : parts)
		*p.granted = std::min(*p.granted >= 0 ? *p.granted : 1.0f, p.units * unit / p.request);
}

// KT1 hot
float Settlement::Draw(size_t request) {
	const Request& r = (*requests)[request];
	if (!Valid(r.team)) return 0;
	Army& a = armies[static_cast<size_t>(r.team)];
	const float share = r.granted >= 0 ? r.granted : ShareFor(a, r.amount, false);
	a.drawn.m = a.drawn.m + r.amount.m * share;
	a.drawn.e = a.drawn.e + r.amount.e * share;
	return share;
}

void Settlement::Refund(size_t request) {
	const Request& r = (*requests)[request];
	if (!Valid(r.team)) return;
	Army& a = armies[static_cast<size_t>(r.team)];
	const float share = r.granted >= 0 ? r.granted : ShareFor(a, r.amount, false);
	a.drawn.m = a.drawn.m - r.amount.m * share;
	a.drawn.e = a.drawn.e - r.amount.e * share;
}

void Settlement::DrawStanding() {
	for (Army& a : armies) {
		a.standingFull = a.active && a.share[MASS] >= 1 && a.share[ENERGY] >= 1;
		if (!a.standingFull) continue;
		a.drawn.m = a.drawn.m + a.standingSum.m;
		a.drawn.e = a.drawn.e + a.standingSum.e;
	}
}

// KT1 hot
float Settlement::ShareOfStanding(size_t index) {
	const Standing& s = standing[index];
	Army& a = armies[static_cast<size_t>(s.team)];
	if (a.standingFull) return 1;
	const float share = s.granted >= 0 ? s.granted : ShareFor(a, s.amount, s.joined);
	a.drawn.m = a.drawn.m + s.amount.m * share;
	a.drawn.e = a.drawn.e + s.amount.e * share;
	return s.joined ? ShareFor(a, s.amount, false) : share;
}

// MCH-004 v4 R4: a full store's surplus goes to allies with room; the rest is wasted. Armies are taken in ascending team
// id, so a later one sees what it was given.
// PARITY:faf-re src/moho/sim/CEconomy.cpp:483-530 (and HasStorageRoom :298): the recipients are the allies with room in
// either resource, in army-list order; one pass, the i-th of n offered surplus / (n - i) of each resource, capped by its
// room, so what one cannot take rolls on to the later ones and what the last cannot take is lost.
void Settlement::Overflow(const OverflowRules& rules) {
	for (int32_t team = 0; team < Teams(); ++team) {
		Army& a = armies[static_cast<size_t>(team)];
		const Amounts cut = rules.Lost(team);
		if (a.active) a.after = {a.available.m - a.drawn.m, a.available.e - a.drawn.e};
		else a.after = a.stored;   // REQ MCH-004 R4: even an idle ally can receive surplus
		// REQ ECO-001 R3/R6: grants can finish or remove storage. A loss cuts the
		// stored balance, leaving only the surplus that already exceeded the old cap.
		const Amounts capacity = rules.Storage(team);
		for (int res = 0; res < RESOURCES; ++res) {
			const float old = Of(a.max, res), cap = Of(capacity, res);
			float& balance = Of(a.after, res);
			if (cap < old && balance > cap) balance = cap + std::max(0.0f, balance - old);
		}
		a.max = capacity;
		// DS-000264 PARITY:faf-re CEconomy.cpp:483-538: FAF leaves mStored alone when max storage falls, so the amount between
		// the new and old cap is excess and is offered to allies before the clamp. It cannot fund work (SetStore cut it).
		if (cut.m > 0 || cut.e > 0) {
			a.after = {a.after.m + cut.m, a.after.e + cut.e};
			a.active = true;   // an idle army's cut surplus is settled (and written back) too
		}
	}
	for (int32_t team = 0; team < Teams(); ++team) {
		Army& a = armies[static_cast<size_t>(team)];
		if (!a.active || !rules.Passes(team)) continue;
		float surplus[RESOURCES];
		bool any = false;
		for (int res = 0; res < RESOURCES; ++res) {
			surplus[res] = std::max(0.0f, Of(a.after, res) - Of(a.max, res));
			any = any || surplus[res] > 0;
		}
		if (!any) continue;
		room.clear();
		for (int32_t other = 0; other < Teams(); ++other) {
			const Army& w = armies[static_cast<size_t>(other)];
			const bool hasRoom = w.after.m < w.max.m || w.after.e < w.max.e;   // either resource
			if (other != team && hasRoom && rules.Takes(team, other)) room.push_back(other);
		}
		const size_t n = room.size();
		for (size_t i = 0; i < n; ++i) {
			Army& w = Active(room[i]);   // write both stores back, including any untouched balance
			const float fraction = 1.0f / static_cast<float>(n - i);
			for (int res = 0; res < RESOURCES; ++res) {
				if (!(surplus[res] > 0)) continue;
				const float give = std::min(surplus[res] * fraction, std::max(0.0f, Of(w.max, res) - Of(w.after, res)));
				Of(w.after, res) = Of(w.after, res) + give;
				Of(w.received, res) += give;
				surplus[res] = std::max(0.0f, surplus[res] - give);
			}
		}
		for (int res = 0; res < RESOURCES; ++res) {
			if (!(Of(a.after, res) - Of(a.max, res) > 0)) continue;
			a.gave = true;
			Of(a.given, res) = Of(a.after, res) - Of(a.max, res) - surplus[res];
			Of(a.after, res) = Of(a.max, res) + surplus[res];   // the rest is wasted by the clamp
		}
	}
}

Amounts Settlement::Store(int32_t team) const {
	const Army& a = armies[static_cast<size_t>(team)];
	return {std::max(0.0f, std::min(a.max.m, a.after.m)), std::max(0.0f, std::min(a.max.e, a.after.e))};
}

} // namespace KT1::Core::Economy
