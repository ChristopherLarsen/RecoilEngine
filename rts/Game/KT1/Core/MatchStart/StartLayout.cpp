/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: StartLayout.h, as mch_logic.lua has it: in float, in its order.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/MatchStart/StartLayout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

namespace KT1::Core::MatchStart {

namespace {
constexpr float MODULUS = 2147483647.0f;   // DESIGN (mch_logic.lua): Park-Miller's, in float
constexpr float TIE = 1e-9f;               // DESIGN (mch_logic.lua): a tie of two sums
constexpr int WARM = 12;                   // DESIGN (mch_logic.lua): steps before the first draw
// PARITY:MCH-005 the original's match quality with no rating deviation: exp(-gap^2 / (2 n beta^2)), beta 250. Sums of
// squared team ratings within this much per player of the least keep 95 % of the best quality: beta^2 * ln(1 / 0.95)
constexpr double FLEX_PER_PLAYER = 3205.83;
constexpr double EVEN_TIE = 1e-6;          // DESIGN: two deals equally even
constexpr int64_t ALL_DEALS = 20000;       // DESIGN: every deal is weighed up to here (8 v 8 has 12870)
constexpr int SAMPLES = 2000;              // DESIGN: beyond it, this many random deals and a greedy one

float Mod(float a, float b) { return a - std::floor(a / b) * b; }   // DESIGN: Lua's %
std::vector<int32_t> Shuffle(std::vector<int32_t> t, Rng& rng) {
	for (int32_t i = static_cast<int32_t>(t.size()); i >= 2; --i) std::swap(t[i - 1], t[rng.Next(i) - 1]);   // DESIGN: down to the second
	return t;
}
std::vector<int32_t> Rest(const std::vector<int32_t>& in, int32_t n) {
	std::vector<int32_t> out;
	for (int32_t i = 1; i <= n; ++i) if (std::find(in.begin(), in.end(), i) == in.end()) out.push_back(i);
	return out;
}
// the splits whose sums differ least: the seed picks one
std::vector<int32_t> Split(const std::vector<float>& value, int32_t k, Rng& rng) {
	float total = 0, best = std::numeric_limits<float>::infinity();
	for (const float v : value) total = total + v;
	std::vector<std::vector<int32_t>> least;
	for (const std::vector<int32_t>& s : Subsets(static_cast<int32_t>(value.size()), k)) {
		float sum = 0;
		for (const int32_t i : s) sum = sum + value[i - 1];
		const float d = std::fabs(total - sum - sum);
		if (d < best - TIE) {
			best = d;
			least = {s};
		} else if (std::fabs(d - best) <= TIE) {
			least.push_back(s);
		}
	}
	return least[rng.Next(static_cast<int32_t>(least.size())) - 1];
}
// how many ways there are to fill teams of these sizes, counted no further than past ALL_DEALS
int64_t DealCount(const std::vector<int32_t>& size) {
	int64_t count = 1, placed = 0;
	for (const int32_t members : size) {
		int64_t choose = 1;
		for (int64_t i = 1; i <= members; ++i) {
			choose = choose * (placed + i) / i;
			if (choose > ALL_DEALS) return choose;
		}
		placed += members;
		count *= choose;
		if (count > ALL_DEALS) return count;
	}
	return count;
}
// the team of each player, for every deal weighed
std::vector<std::vector<int32_t>> Deals(const std::vector<float>& value, const std::vector<int32_t>& size, Rng& rng) {
	std::vector<std::vector<int32_t>> out;
	const int32_t n = static_cast<int32_t>(value.size());
	std::vector<int32_t> deal(n, 0), room = size;
	if (DealCount(size) <= ALL_DEALS) {
		const auto Rec = [&](const auto& self, int32_t player) -> void {
			if (player == n) {
				out.push_back(deal);
				return;
			}
			for (size_t t = 0; t < room.size(); ++t) {
				if (room[t] == 0) continue;
				--room[t];
				deal[player] = static_cast<int32_t>(t);
				self(self, player + 1);
				++room[t];
			}
		};
		Rec(Rec, 0);
		return out;
	}
	// greedy: the best rated first, each to the weakest team with room
	std::vector<int32_t> order(n);
	std::iota(order.begin(), order.end(), 0);
	std::stable_sort(order.begin(), order.end(), [&value](int32_t a, int32_t b) { return value[a] > value[b]; });
	std::vector<double> sum(size.size(), 0.0);
	for (const int32_t player : order) {
		size_t pick = size.size();
		for (size_t t = 0; t < size.size(); ++t)
			if (room[t] > 0 && (pick == size.size() || sum[t] < sum[pick])) pick = t;
		--room[pick];
		sum[pick] += value[player];
		deal[player] = static_cast<int32_t>(pick);
	}
	out.push_back(deal);
	std::vector<int32_t> seats;
	for (size_t t = 0; t < size.size(); ++t) seats.insert(seats.end(), size[t], static_cast<int32_t>(t));
	for (int i = 0; i < SAMPLES; ++i) out.push_back(seats = Shuffle(seats, rng));
	return out;
}
// the deals that leave the teams' rating sums most even; flex: any that keeps 95 % of the best. The seed picks one
std::vector<int32_t> EvenDeal(const std::vector<float>& value, const std::vector<int32_t>& size, bool flex, Rng& rng) {
	const std::vector<std::vector<int32_t>> deals = Deals(value, size, rng);
	std::vector<double> spread;
	double best = std::numeric_limits<double>::infinity();
	for (const auto& deal : deals) {
		std::vector<double> sum(size.size(), 0.0);
		for (size_t i = 0; i < deal.size(); ++i) sum[deal[i]] += value[i];
		double squares = 0;
		for (const double v : sum) squares += v * v;
		spread.push_back(squares);
		best = std::min(best, squares);
	}
	const double limit = best + (flex ? FLEX_PER_PLAYER * static_cast<double>(value.size()) : EVEN_TIE);
	std::vector<size_t> even;
	for (size_t i = 0; i < deals.size(); ++i) if (spread[i] <= limit) even.push_back(i);
	return deals[even[rng.Next(static_cast<int32_t>(even.size())) - 1]];
}
std::vector<float> Ratings(const std::vector<Army>& armies) {   // an army without one: the median
	std::vector<float> known, out;
	for (const Army& a : armies) if (a.rated) known.push_back(a.rating);
	std::sort(known.begin(), known.end());
	const float median = known.empty() ? 0.0f : known[(known.size() + 1) / 2 - 1];   // DESIGN: the lower middle
	for (const Army& a : armies) out.push_back(a.rated ? a.rating : median);
	return out;
}
// Reserve every valid choice before filling empty places, including on maps
// with more markers than players. A repeated marker is awarded once.
std::vector<int32_t> SelectedPoints(const Spec& spec) {
	std::vector<int32_t> points(spec.armies.size());
	std::vector<bool> taken(spec.points.size() + 1);
	for (size_t i = 0; i < points.size() && i < spec.preferred.size(); ++i) {
		const int32_t p = spec.preferred[i];
		if (p <= 0 || static_cast<size_t>(p) >= taken.size() || taken[p]) continue;
		points[i] = p;
		taken[p] = true;
	}
	size_t next = 1;
	for (int32_t& p : points) {
		if (p != 0) continue;
		while (next < taken.size() && taken[next]) ++next;
		if (next < taken.size()) p = static_cast<int32_t>(next++);
	}
	return points;
}

void Seat(Layout& out, const std::vector<int32_t>& slots, const std::vector<int32_t>& points, int32_t team) {
	for (size_t i = 0; i < slots.size() && i < points.size(); ++i) {
		out.pointOf[slots[i] - 1] = points[i];
		out.team[slots[i] - 1] = team;
	}
}
} // namespace

Rng::Rng(float seed) {
	s = Mod(std::floor(seed) * 2654435761.0f + 12345.0f, MODULUS);   // DESIGN (mch_logic.lua): the scramble
	if (s <= 0) s = 1;
	for (int i = 0; i < WARM; ++i) Step();
}
float Rng::Step() { return s = Mod(s * 16807.0f, MODULUS); }         // DESIGN: Park-Miller's multiplier
int32_t Rng::Next(int32_t n) {
	const float r = Step() / MODULUS;
	return std::clamp(static_cast<int32_t>(std::floor(r * static_cast<float>(n))) + 1, 1, std::max(1, n));
}

std::vector<std::vector<int32_t>> Subsets(int32_t n, int32_t k) {
	std::vector<std::vector<int32_t>> out;
	std::vector<int32_t> cur;
	const auto Rec = [&](const auto& self, int32_t start, int32_t left) -> void {
		if (left == 0) {
			out.push_back(cur);
			return;
		}
		for (int32_t i = start; i <= n - left + 1; ++i) {
			cur.push_back(i);
			self(self, i + 1, left - 1);
			cur.pop_back();
		}
	};
	Rec(Rec, 1, k);
	return out;
}

std::vector<int32_t> AutoTeams(const std::string& pattern, const std::vector<Point>& at, float cx, float cz) {
	std::vector<int32_t> team(at.size(), 0);
	if (pattern == "odd_even") {
		for (size_t i = 0; i < at.size(); ++i) team[i] = i % 2 == 0 ? 1 : 2;   // DESIGN: the two teams
		return team;
	}
	if (pattern != "top_bottom" && pattern != "left_right") return {};
	int32_t size[2] = {0, 0};
	std::vector<size_t> onLine;
	for (size_t i = 0; i < at.size(); ++i) {
		const float d = pattern == "top_bottom" ? at[i].z - cz : at[i].x - cx;
		if (d == 0) {
			onLine.push_back(i);
			continue;
		}
		team[i] = d < 0 ? 1 : 2;       // DESIGN: the two teams
		++size[team[i] - 1];
	}
	for (const size_t i : onLine) {    // R6: the fewer members, then the lower slot's team
		int32_t t = 1;
		if (size[0] != size[1]) t = size[0] < size[1] ? 1 : 2;   // DESIGN: the two teams
		else if (i != 0 && team[0] != 0) t = team[0];
		team[i] = t;
		++size[t - 1];
	}
	return team;
}

Layout Assign(const Spec& spec) {
	const int32_t n = static_cast<int32_t>(spec.armies.size());
	Rng rng(spec.seed);
	Layout out;
	out.pointOf.assign(n, 0);
	out.team.assign(n, 0);
	if (n == 0 || spec.points.size() < spec.armies.size()) return out;
	if (!spec.preferred.empty()) {
		const auto chosen = SelectedPoints(spec);
		Spec active = spec;
		active.preferred.clear();
		active.points.clear();
		for (const int32_t point : chosen) active.points.push_back(spec.points[point - 1]);
		out = Assign(active);
		for (int32_t& point : out.pointOf) if (point > 0) point = chosen[point - 1];
		return out;
	}
	std::vector<int32_t> slots;
	for (int32_t i = 1; i <= n; ++i) slots.push_back(i);
	if (spec.mode != "fixed" && spec.alliances.size() == spec.armies.size()) {
		std::map<int32_t, std::vector<int32_t>> groups;
		for (const int32_t i : slots) groups[spec.alliances[i - 1]].push_back(i);
		if (spec.mode == "balanced_mirrored" && groups.size() == 2 && groups.begin()->second.size() * 2 == slots.size()) {
			// A central reflection reverses lexicographic order, even when
			// map markers interleave both teams. Shuffle the pairs together.
			const bool vertical = spec.autoTeam == "top_bottom";
			const auto before = [&](int32_t a, int32_t b) {
				const auto& p = spec.points[a - 1];
				const auto& q = spec.points[b - 1];
				if (vertical && p.z != q.z) return p.z < q.z;
				if (p.x != q.x) return p.x < q.x;
				return p.z != q.z ? p.z < q.z : a < b;
			};
			const auto& one = groups.begin()->second;
			const auto& two = groups.rbegin()->second;
			if (spec.autoTeam == "left_right" || vertical || spec.autoTeam == "odd_even") {
				// The first army in the script need not be on the left/top.
				slots = one;
				slots.insert(slots.end(), two.begin(), two.end());
				std::sort(slots.begin(), slots.begin() + one.size(), before);
				std::sort(slots.begin() + one.size(), slots.end(), before);
			} else {
				std::sort(slots.begin(), slots.end(), before);
			}
			std::vector<int32_t> order(one.size());
			std::iota(order.begin(), order.end(), 0);
			order = Shuffle(std::move(order), rng);
			for (size_t i = 0; i < one.size(); ++i) {
				const auto j = static_cast<size_t>(order[i]);
				out.pointOf[one[i] - 1] = slots[j];
				out.pointOf[two[i] - 1] = slots[slots.size() - 1 - j];
			}
			out.team = spec.alliances;
			return out;
		}
		// 15-055/087: a second global shuffle would break the lobby's
		// positional teams. Shuffle within each side's eligible markers.
		if (groups.size() > 1 && (spec.autoTeam != "none" || (spec.mode == "random" && groups.size() < slots.size()))) {
			for (const auto& [team, members] : groups) Seat(out, members, Shuffle(members, rng), team);
			return out;
		}
	}
	const bool fixed = spec.mode == "fixed";
	if (fixed || spec.mode == "random") {            // R1, R2
		out.pointOf = fixed ? slots : Shuffle(slots, rng);
		std::vector<Point> at;
		for (const int32_t p : out.pointOf) at.push_back(spec.points[p - 1]);
		const std::vector<int32_t> team = AutoTeams(spec.autoTeam, at, spec.centreX, spec.centreZ);
		if (!team.empty()) out.team = team;
		return out;
	}
	if (spec.autoTeam == "top_bottom" || spec.autoTeam == "left_right") {   // the points' two groups are fixed; the armies are split between them
		const std::vector<Point> first(spec.points.begin(), spec.points.begin() + n);
		const std::vector<int32_t> g = AutoTeams(spec.autoTeam, first, spec.centreX, spec.centreZ);
		std::vector<int32_t> points[2];
		for (int32_t i = 1; i <= n; ++i) points[g[i - 1] - 1].push_back(i);
		const std::vector<int32_t> one = Split(Ratings(spec.armies), static_cast<int32_t>(points[0].size()), rng);
		const std::vector<int32_t> a = Shuffle(points[0], rng), b = Shuffle(points[1], rng);
		Seat(out, one, a, 1);
		Seat(out, Rest(one, n), b, 2);               // DESIGN: the two teams
		return out;
	}
	// PARITY:MCH-005 R3 (FAF lobby.lua AssignRandomStartSpots): a team belongs to its start spots, the players are dealt
	// over them by rating alone. Army i sits on point i: the pattern odd_even, else the lobby's team there; else alone
	std::map<int32_t, size_t> teamAt;
	std::vector<std::vector<int32_t>> spots;
	for (const int32_t i : slots) {
		int32_t key = i;
		if (spec.autoTeam == "odd_even") key = i % 2;                                 // DESIGN: the two teams
		else if (spec.alliances.size() == spec.armies.size()) key = spec.alliances[i - 1];
		const auto at = teamAt.emplace(key, spots.size());
		if (at.second) spots.emplace_back();
		spots[at.first->second].push_back(i);
	}
	std::vector<int32_t> size;
	for (const auto& team : spots) size.push_back(static_cast<int32_t>(team.size()));
	const std::vector<int32_t> deal = EvenDeal(Ratings(spec.armies), size, spec.mode == "balanced_flex", rng);
	for (size_t t = 0; t < spots.size(); ++t) {
		std::vector<int32_t> members;
		for (const int32_t i : slots) if (deal[i - 1] == static_cast<int32_t>(t)) members.push_back(i);
		Seat(out, members, Shuffle(spots[t], rng), static_cast<int32_t>(t) + 1);
	}
	return out;
}

} // namespace KT1::Core::MatchStart
