/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: see Settlement.h.

#include "Settlement.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Economy {

namespace {

constexpr float UNIT_SLACK = 1e-6f;         // DESIGN: a quotient a hair under a whole unit counts as that unit
constexpr float SURPLUS_LEFT = 1e-9f;       // DESIGN: less surplus than this is not passed on

float& Of(Amounts& a, int res) { return res == MASS ? a.m : a.e; }
float Of(const Amounts& a, int res) { return res == MASS ? a.m : a.e; }

float ShareFor(const Army& army, Amounts amount) {   // ECO-003 R6: the smaller of the shares it takes part in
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
	requests = nullptr;
}

Army& Settlement::Active(int32_t team) {
	Army& a = armies[static_cast<size_t>(team)];
	a.active = true;
	return a;
}

void Settlement::SetStore(int32_t team, Amounts stored, Amounts max) {
	if (!Valid(team)) return;
	armies[static_cast<size_t>(team)].stored = stored;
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

void Settlement::Share() {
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
		if (!armies[static_cast<size_t>(team)].active) continue;
		for (int res = 0; res < RESOURCES; ++res) Rotate(team, res);
	}
}

// ECO-003 v6 R9: in a shortage, the consumers with a unit id that this resource binds get whole accounting units of
// share x request; the units left over go one each to them in unit id order, from a position that moves on every settle.
// KT1 hot
void Settlement::Rotate(int32_t team, int res) {
	Army& a = armies[static_cast<size_t>(team)];
	const float share = a.share[static_cast<size_t>(res)];
	const float other = a.share[static_cast<size_t>(1 - res)];
	if (!(share < 1 && share > 0)) return;
	parts.clear();
	float otherDraw = 0;
	const auto binds = [&](Amounts amount) { return !(Of(amount, 1 - res) > 0 && other < share); };
	const auto add = [&](UnitId unit, float asked, float* granted) {
		parts.push_back({unit, static_cast<uint32_t>(parts.size()), asked, 0, granted});
	};
	const auto slowed = [&](Amounts amount) { if (!binds(amount)) otherDraw = otherDraw + Of(amount, res) * other; };
	if (requests != nullptr) {
		for (Request& r : *requests) {
			if (r.team != team) continue;
			const float asked = Of(r.amount, res);
			slowed(r.amount);
			if (!(asked > 0) || !binds(r.amount)) continue;
			if (r.unit != NO_UNIT) add(r.unit, asked, &r.granted);
			else otherDraw = otherDraw + asked * share;
		}
	}
	for (Standing& s : standing) {
		if (s.team != team) continue;
		const float asked = Of(s.amount, res);
		slowed(s.amount);
		if (asked > 0 && binds(s.amount)) add(s.unit, asked, &s.granted);
	}
	const size_t n = parts.size();
	if (n == 0) return;
	std::sort(parts.begin(), parts.end(), [](const Part& x, const Part& y) { return x.unit != y.unit ? x.unit < y.unit : x.seq < y.seq; });
	const float units = std::floor((Of(a.available, res) - otherDraw) / unit + UNIT_SLACK);
	float given = 0;
	for (Part& p : parts) {
		p.units = std::floor(share * p.request / unit + UNIT_SLACK);
		given = given + p.units;
	}
	const size_t left = static_cast<size_t>(std::max(0.0f, std::min(static_cast<float>(n - 1), units - given)));
	uint32_t& counter = turn[static_cast<size_t>(team) * RESOURCES + static_cast<size_t>(res)];
	const size_t start = counter % n;
	++counter;
	for (size_t j = 0; j < left; ++j) {
		Part& p = parts[(start + j) % n];
		p.units = p.units + 1;
	}
	for (const Part& p : parts) *p.granted = std::min(1.0f, p.units * unit / p.request);
}

// KT1 hot
float Settlement::Draw(size_t request) {
	const Request& r = (*requests)[request];
	if (!Valid(r.team)) return 0;
	Army& a = armies[static_cast<size_t>(r.team)];
	const float share = r.granted >= 0 ? r.granted : ShareFor(a, r.amount);
	a.drawn.m = a.drawn.m + r.amount.m * share;
	a.drawn.e = a.drawn.e + r.amount.e * share;
	return share;
}

void Settlement::Refund(size_t request) {
	const Request& r = (*requests)[request];
	if (!Valid(r.team)) return;
	Army& a = armies[static_cast<size_t>(r.team)];
	const float share = r.granted >= 0 ? r.granted : ShareFor(a, r.amount);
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
	const float share = s.granted >= 0 ? s.granted : ShareFor(a, s.amount);
	a.drawn.m = a.drawn.m + s.amount.m * share;
	a.drawn.e = a.drawn.e + s.amount.e * share;
	return share;
}

// MCH-004 v4 R4: a full store's surplus goes to allies with room, split equally, each up to its free capacity; the rest is
// wasted. Armies are taken in ascending team id, so a later one sees what it was given.
void Settlement::Overflow(const OverflowRules& rules) {
	for (Army& a : armies) {
		if (a.active) a.after = {a.available.m - a.drawn.m, a.available.e - a.drawn.e};
		else a.after = a.stored;   // REQ MCH-004 R4: even an idle ally can receive surplus
	}
	for (int32_t team = 0; team < Teams(); ++team) {
		Army& a = armies[static_cast<size_t>(team)];
		if (!a.active || !rules.Passes(team)) continue;
		for (int res = 0; res < RESOURCES; ++res) {
			float surplus = Of(a.after, res) - Of(a.max, res);
			if (!(surplus > 0)) continue;
			room.clear();
			for (int32_t other = 0; other < Teams(); ++other) {
				const Army& w = armies[static_cast<size_t>(other)];
				if (other != team && Of(w.after, res) < Of(w.max, res) && rules.Takes(team, other)) room.push_back(other);
			}
			while (surplus > SURPLUS_LEFT && !room.empty()) {
				const float each = surplus / static_cast<float>(room.size());
				size_t kept = 0;
				for (const int32_t other : room) {
					Army& w = Active(other);   // write both stores back, including any untouched balance
					const float give = std::min(each, Of(w.max, res) - Of(w.after, res));
					Of(w.after, res) = Of(w.after, res) + give;
					surplus = surplus - give;
					if (Of(w.after, res) < Of(w.max, res) - SURPLUS_LEFT) room[kept++] = other;
				}
				room.resize(kept);
			}
			a.gave = true;
			Of(a.given, res) = Of(a.after, res) - Of(a.max, res) - surplus;
			Of(a.after, res) = Of(a.max, res) + surplus;   // the rest is wasted by the clamp
		}
	}
}

Amounts Settlement::Store(int32_t team) const {
	const Army& a = armies[static_cast<size_t>(team)];
	return {std::max(0.0f, std::min(a.max.m, a.after.m)), std::max(0.0f, std::min(a.max.e, a.after.e))};
}

} // namespace KT1::Core::Economy
