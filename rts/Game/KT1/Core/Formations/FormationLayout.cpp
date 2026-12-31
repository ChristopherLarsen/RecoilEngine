/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: gamedata/frm_layout.lua and frm_values.lua V.rankWidth, function by function (FormationLayout.h).
// Each function names the Lua it replaces; the arithmetic is the Lua's, in float and in its order. No engine include.

#include "FormationLayout.h"
#include "RowStart.h"

#include "BlockRows.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_set>

namespace KT1::Core::Formations {

namespace {

constexpr Num TWO = 2;   // DESIGN: halving (a midpoint), as frm_layout.lua
constexpr Num FACING_MIN = static_cast<Num>(1e-6);        // PARITY:frm_layout.lua L.Facing `l > 1e-6`
constexpr Num CEIL_EPS = static_cast<Num>(1e-9);          // PARITY:frm_layout.lua L.Block `- 1e-9`
constexpr Num LAND_STEP_FRACTION = static_cast<Num>(2.78);   // DESIGN (03-046): the land step fallback, max(median * this, median + LAND_STEP_ABSOLUTE)
constexpr Num LAND_STEP_ABSOLUTE = static_cast<Num>(2.05);
// DESIGN (03-046): the land block tables when the chosen one is empty (cutoffs near the original's, widths exact):
// the line (attack) widths and the compact (growth) widths, each ending in its catch-all row
constexpr LandBlockRow LAND_LINE_DEFAULTS[] = {{static_cast<Num>(16.5), 8}, {static_cast<Num>(30.5), 10}, {static_cast<Num>(48.5), 12},
                                               {static_cast<Num>(70.5), 14}, {static_cast<Num>(96.5), 16}, {static_cast<Num>(126.5), 18}, {-1, 20}};
constexpr LandBlockRow LAND_COMPACT_DEFAULTS[] = {{static_cast<Num>(3.5), 3}, {static_cast<Num>(12.5), 4}, {static_cast<Num>(20.5), 5},
                                                  {static_cast<Num>(30.5), 6}, {static_cast<Num>(42.5), 7}, {-1, 8}};
constexpr Num KEY_FACING = 1000;                          // PARITY:frm_layout.lua L.Key facing to a thousandth
constexpr Num AIR_SMALL = static_cast<Num>(2.08);         // FRM-001 v10: other air (and the T1 cap)
constexpr Num AIR_MEDIUM = static_cast<Num>(3.12);        // FRM-001 v10: gunship (and the T2 cap)
constexpr Num AIR_LARGE = static_cast<Num>(4.16);         // FRM-001 v10: bomber (and the T3 cap)
constexpr Num EXTENT_MIN = static_cast<Num>(2.1);         // DESIGN (FRM-002 v2): a layer extent's floor, elmos (the original's 2)
constexpr Num MERGED_EXTENT_MIN = static_cast<Num>(10.5); // DESIGN (FRM-002 v2): a merged extent's floor, elmos (the original's 10)
constexpr int32_t MAX_PROBES = 1950;                      // DESIGN (FRM-001 v10): near the original's 2000 spiral probes

// Lua 5.1 math.max(a, b) / math.min(a, b): the first unless the second is strictly beyond it
Num LuaMax(Num a, Num b) { return (b > a) ? b : a; }
Num LuaMin(Num a, Num b) { return (b < a) ? b : a; }
// Lua: math.ceil(x)
Num LuaCeil(Num x) { return std::ceil(x); }

bool ById(const Member& a, const Member& b) { return a.id < b.id; }

// L.Slots Row(list, depth): a centred rank, one slot apart
void Row(std::span<const Member* const> list, Num depth, Num slot, std::vector<Slot>& out) {
	const Num k = static_cast<Num>(list.size());
	const int32_t rank = out.empty() ? 0 : out.back().startRow + 1;   // the ranks are laid front to back
	for (size_t i = 0; i < list.size(); ++i) {
		Slot s;
		s.startRow = rank;
		s.cat = list[i]->cat;
		s.id = list[i]->id;
		s.across = (static_cast<Num>(i + 1) - (k + 1) / TWO) * slot;
		s.behind = depth;
		out.push_back(s);
	}
}

// L.RowSlots: nil (false) unless the group is the four-unit row
bool RowSlots(std::vector<Member>& members, const LayoutValues& F, std::vector<Slot>& out, Num& step) {
	if (!F.hasRow || static_cast<int32_t>(members.size()) != F.rowCount || members.empty()) return false;
	if (F.rowSlotX.size() < members.size() || F.rowSteps.empty()) return false;
	const Num fp = RowFootprint(members[0]);
	for (const Member& m: members)
		if (m.fly || m.water || RowFootprint(m) != fp) return false;
	step = RowStep(F.rowSteps, fp);
	for (size_t i = 0; i < members.size(); ++i) {
		members[i].cat = Category::Front;   // one row: the units take its slots by position
		Slot s;
		s.cat = Category::Front;
		s.id = members[i].id;
		s.across = F.rowSlotX[i] * step;
		s.behind = 0;
		out.push_back(s);
	}
	return true;
}

void AirSlot(const Member& m, Num across, Num behind, std::vector<Slot>& out) {
	Slot s;
	s.cat = Category::Front;
	s.id = m.id;
	s.across = across;
	s.behind = behind;
	out.push_back(s);
}

// MO4 (PARITY:categorizeUnits.lua:237-242, 281-299): one formation unit of an air group is its cell, set by the median footprint of
// all its members; the largest one's is divided out again there
Num AirStep(const std::vector<Member>& members, const AirValues& A) {
	std::vector<Num> fps;
	fps.reserve(members.size());
	for (const Member& m: members) fps.push_back(RowFootprint(m));
	std::sort(fps.begin(), fps.end());
	const Num median = fps[(fps.size() + 1) / 2 - 1];
	return LuaMax(median * A.gridFraction, median + A.gridAbsolute);
}

// BlockBuilderAirT3Bombers (Growth only): the leader row of 1, then lines of 2 columns, or 3 past stratWideOver,
// at stratFactor times the spacing; strat is in id order
void StratSlots(const std::vector<const Member*>& strat, const AirValues& A, Num spacing, std::vector<Slot>& out) {
	const int32_t wide = static_cast<int32_t>(strat.size()) > A.stratWideOver ? 3 : 2;
	const Num sp = spacing * A.stratFactor;
	int32_t len = 0, col = 1;
	for (const Member* m: strat) {
		Num ax = 0, behind = 0;
		ChevronPoint(1, col, len, A, ax, behind);
		AirSlot(*m, ax * sp, behind * sp, out);
		if (len == 0) { len = 1; col = 1; }
		else if (col >= wide) { ++len; col = 1; }
		else ++col;
	}
}

struct AirUnit {
	const Member* m;
	int32_t cell = 1;
	bool done = false;
};
struct LargePlace {
	Num x = 0, y = 0;   // formation units: across, behind
	int32_t size = 1;
};
int32_t CellOf(const Member& m, Num spacing) {
	return spacing > 0 ? std::max(1, static_cast<int32_t>(LuaCeil(RowFootprint(m) / spacing - CEIL_EPS))) : 1;
}

// The places for large fliers (PARITY:lua/formations.lua:1291-1360 GetLargeAirPositions). The original's quirk, kept on purpose:
// the size of a place is the NUMBER of the group's units with one footprint, not the footprint's cells (1295 reads the counts twice),
// so a large flier gets a place only when some footprint occurs as often as it is cells wide; the others go in the chevrons.
// Two footprints that occur equally often are one size (1294-1297); a footprint that occurs once makes no place.
// `all`: the whole group, the T3 bombers laid before included (BlockBuilderAirT3Bombers leaves the counts as they are).
// INFERENCE (lua/formations.lua:1294-1299): the original walks sizeCounts, a table keyed by the count, in no promised order; small
// whole keys most likely lie in its array part, so here the counts go from the smallest up
template<class W> std::vector<LargePlace> LargePlaces(const std::vector<Member>& all, const std::vector<int32_t>& cells, W widthAt, const AirValues& A) {
	std::map<Num, int32_t> footprints;
	for (const Member& m: all) ++footprints[RowFootprint(m)];
	std::map<int32_t, int32_t> sizes;   // size -> places
	for (const auto& [footprint, count]: footprints)
		if (count > 1) sizes[count] += count;
	const auto wanted = [&cells](const auto& s) { return std::find(cells.begin(), cells.end(), s.first) != cells.end(); };
	while (!sizes.empty() && !wanted(*sizes.rbegin())) sizes.erase(std::prev(sizes.end()));   // nobody takes these, and they come after the rest
	std::vector<LargePlace> places;
	const auto blocked = [&places](Num x, Num y, Num radius) {
		for (size_t i = places.size(); i-- > 0;) {   // the last ones are the nearest
			const Num dx = x - places[i].x, dy = y - places[i].y;
			if (std::sqrt(dx * dx + dy * dy) < radius + static_cast<Num>(places[i].size) / TWO) return true;
		}
		return false;
	};
	int32_t len = -1, col = 0, rowLen = 0;   // one walk over the rows for all the sizes
	bool wide = false;
	for (auto [size, count]: sizes) {
		const Num radius = static_cast<Num>(size) / TWO;
		Num x = 0, y = 0;
		while (count > 0) {
			if (col >= rowLen || count == 1) {
				rowLen = widthAt(++len);
				col = 1;
				ChevronPoint(1, rowLen, len, A, x, y);
				wide = std::fabs(x) >= radius;
			} else col += 2;
			if (count == 2 && col == 1 && wide) continue;   // the last two go side by side
			ChevronPoint(1, col, len, A, x, y);
			if ((col != 1 && std::fabs(x) < radius) || blocked(x, y, radius)) continue;
			places.push_back({x, y, size});
			--count;
			if (col == 1) continue;
			places.push_back({-x, y, size});
			--count;
		}
	}
	return places;
}

// BlockBuilderAir over pool (every member flies): fliers of more than one cell first, on the places of their size (LargePlaces), then
// the chevrons, homogeneous by airPriority with the Lua's advance rules. Two quirks of the original, kept on purpose:
// - a place takes one unit of EACH group, a kind of one tier (AA3, AA2, Trans2), so large fliers of different groups share a point
//   (PARITY:lua/formations.lua:1087-1110: the break at 1102 leaves the walk over the footprints only);
// - a chevron leaves out no point, also not one a large flier or a T3 bomber has (1112-1177: nothing there asks).
void AirChevronFill(const std::vector<Member>& all, const std::vector<const Member*>& pool, const std::vector<int32_t>& widths, const AirValues& A, Num spacing,
                    std::vector<Slot>& out) {
	if (pool.empty() || widths.empty()) return;
	const int32_t chevronSize = A.chevronSize > 0 ? A.chevronSize : 1;   // DESIGN: a degenerate size still lays out
	const auto widthAt = [&widths](int32_t row) {
		const int32_t last = static_cast<int32_t>(widths.size()) - 1;
		const int32_t w = widths[static_cast<size_t>(row < last ? row : last)];
		return w > 0 ? w : 1;
	};
	std::vector<AirUnit> units;
	units.reserve(pool.size());
	std::vector<int32_t> cells;   // of the large ones
	for (const Member* m: pool) {
		units.push_back({m, CellOf(*m, spacing), false});
		if (units.back().cell > 1) cells.push_back(units.back().cell);
	}
	// a kind's tiers from the highest down (302-310). INFERENCE: a group's footprints from the smallest up, its table's order there
	const auto first = [](const AirUnit& a, const AirUnit& b) {
		const Num fa = RowFootprint(*a.m), fb = RowFootprint(*b.m);
		return std::tie(a.m->airPriority, b.m->tier, fa, a.m->id) < std::tie(b.m->airPriority, a.m->tier, fb, b.m->id);
	};
	std::sort(units.begin(), units.end(), first);
	if (!cells.empty()) {
		for (const LargePlace& p: LargePlaces(all, cells, widthAt, A)) {
			const Member* last = nullptr;   // the units of a group stand together
			for (AirUnit& u: units) {
				if (u.done || u.cell != p.size) continue;
				if (last != nullptr && last->airPriority == u.m->airPriority && last->tier == u.m->tier) continue;
				AirSlot(*u.m, p.x * spacing, p.y * spacing, out);
				u.done = true;
				last = u.m;
			}
		}
	}
	std::vector<AirUnit*> rest;
	for (AirUnit& u: units)
		if (!u.done) rest.push_back(&u);
	std::vector<char> takenUnit(rest.size(), 0);
	int32_t remaining = static_cast<int32_t>(rest.size());
	int32_t whichRow = 0, whichCol = 1, chevronPos = 1, formationLength = 0;
	int32_t currRowLen = widthAt(0);
	int32_t chevronType = -1;
	if (remaining < chevronSize && remaining % 2 == 0) chevronPos = 2;   // BlockBuilderAir: no apex for an even remainder under a chevron
	int32_t guard = 100000 + remaining * 1000;
	while (remaining > 0 && guard > 0) {
		--guard;
		if (chevronPos > chevronSize) {
			chevronPos = (remaining < chevronSize && remaining % 2 == 0) ? 2 : 1;
			chevronType = -1;
			if (whichCol >= currRowLen || remaining < chevronSize || (remaining < chevronSize * 2 && whichCol % 2 == 1)) {
				const int32_t last = static_cast<int32_t>(widths.size()) - 1;
				if (whichRow < last) { ++whichRow; currRowLen = widthAt(whichRow); }
				++formationLength;
				whichCol = 1;
			} else ++whichCol;
		}
		int32_t pick = -1;
		for (size_t t = 0; t < rest.size(); ++t)
			if (!takenUnit[t] && (chevronType < 0 || rest[t]->m->airPriority == chevronType)) { pick = static_cast<int32_t>(t); break; }
		if (pick >= 0) {
			Num ax = 0, behind = 0;
			ChevronPoint(chevronPos, whichCol, formationLength, A, ax, behind);
			if (chevronType < 0) chevronType = rest[static_cast<size_t>(pick)]->m->airPriority;
			AirSlot(*rest[static_cast<size_t>(pick)]->m, ax * spacing, behind * spacing, out);
			takenUnit[static_cast<size_t>(pick)] = 1;
			--remaining;
		}
		++chevronPos;
	}
}

// FRM-001 v10: the pools behind the front rank (Line) or after the first row (Compact). Each pool is taken in
// member order; centre is the single centre artillery member of the Line path (empty for Compact).
struct SpreadPools {
	std::vector<const Member*> centre, missile, spare, rest, intel, antiAir, shield, support;
	size_t centreNext = 0, missileNext = 0, spareNext = 0, restNext = 0, intelNext = 0, antiAirNext = 0, shieldNext = 0, supportNext = 0;
	int32_t Remaining() const {
		return static_cast<int32_t>((centre.size() - centreNext) + (missile.size() - missileNext) + (spare.size() - spareNext) +
		                            (rest.size() - restNext) + (intel.size() - intelNext) + (antiAir.size() - antiAirNext) +
		                            (shield.size() - shieldNext) + (support.size() - supportNext));
	}
};
const Member* TakeNext(const std::vector<const Member*>& pool, size_t& next) { return next < pool.size() ? pool[next++] : nullptr; }
// the remaining places' fallback order (FRM-001 v10): missiles, spare fronts, rest artillery, intel, anti-air, shields, supports
const Member* TakeFallback(SpreadPools& p) {
	if (const Member* m = TakeNext(p.missile, p.missileNext)) return m;
	if (const Member* m = TakeNext(p.spare, p.spareNext)) return m;
	if (const Member* m = TakeNext(p.rest, p.restNext)) return m;
	if (const Member* m = TakeNext(p.intel, p.intelNext)) return m;
	if (const Member* m = TakeNext(p.antiAir, p.antiAirNext)) return m;
	if (const Member* m = TakeNext(p.shield, p.shieldNext)) return m;
	return TakeNext(p.support, p.supportNext);
}
// one behind rank, k wide, built slot by slot: the ends take anti-air then intel, the quarter positions shields,
// the centre artillery / missiles / spare fronts; the rest fill centre-out (RanksBehind's behaviour) from the
// fallback order. With no shield/anti-air/intel this is RanksBehind's list exactly (centre first, then the
// fallbacks in their old order), so the older layouts keep their places.
void SpreadRank(SpreadPools& pools, int32_t k, std::vector<const Member*>& row) {
	row.assign(static_cast<size_t>(k), nullptr);
	if (k <= 0) return;
	const auto isCentre = [k](int32_t i) { return (k % 2 != 0) ? (i == k / 2) : (i == k / 2 - 1 || i == k / 2); };
	if (k > 1) {
		for (const int32_t end : {0, k - 1}) {
			if (row[static_cast<size_t>(end)] != nullptr) continue;
			row[static_cast<size_t>(end)] = TakeNext(pools.antiAir, pools.antiAirNext);
			if (row[static_cast<size_t>(end)] == nullptr) row[static_cast<size_t>(end)] = TakeNext(pools.intel, pools.intelNext);
		}
		for (const int32_t q : {k / 4, (3 * k) / 4}) {
			if (q == 0 || q == k - 1 || isCentre(q) || row[static_cast<size_t>(q)] != nullptr) continue;
			row[static_cast<size_t>(q)] = TakeNext(pools.shield, pools.shieldNext);
		}
	}
	for (int32_t i = 0; i < k; ++i) {
		if (!isCentre(i) || row[static_cast<size_t>(i)] != nullptr) continue;
		const Member* m = TakeNext(pools.centre, pools.centreNext);
		if (m == nullptr) m = TakeNext(pools.missile, pools.missileNext);
		if (m == nullptr) m = TakeNext(pools.spare, pools.spareNext);
		row[static_cast<size_t>(i)] = m;
	}
	std::vector<int32_t> rest;
	for (int32_t i = 0; i < k; ++i)
		if (row[static_cast<size_t>(i)] == nullptr) rest.push_back(i);
	const Num centre = static_cast<Num>(k - 1) / TWO;
	std::sort(rest.begin(), rest.end(), [centre](int32_t a, int32_t b) {
		const Num da = std::fabs(static_cast<Num>(a) - centre);
		const Num db = std::fabs(static_cast<Num>(b) - centre);
		if (da != db) return da < db;
		return a < b;
	});
	for (const int32_t i: rest) row[static_cast<size_t>(i)] = TakeFallback(pools);
}

constexpr int32_t CHEVRON_SIZE = 5;   // FRM-001 v10: a template dimension, kept exact
// FRM-001 v10: an all-fly group in homogeneous chevrons (anti-air, artillery, intel, front, missile, support;
// a shield flyer goes last, as a remainder). The chevron formula at the section-2 geometry, times the slot size;
// the leader is at across/behind 0. False unless every member flies (BlockOf's fly refusal stands for mixed groups).
bool ChevronSlots(const std::vector<Member>& members, Kind kind, const LayoutValues& F, Num slot, std::vector<Slot>& out) {
	if (members.empty()) return false;
	for (const Member& m: members)
		if (!m.fly) return false;
	const Category priority[] = {Category::AntiAir, Category::Artillery, Category::Intel, Category::Front, Category::Missile, Category::Support, Category::Shield};
	const std::vector<Num>& thresholds = (kind == Kind::Line) ? F.airAttackThresholds : F.airGrowthThresholds;
	int32_t width = 1;
	for (const Num t: thresholds)
		if (static_cast<Num>(members.size()) > t) width += 2;
	int32_t chevron = 0;
	for (const Category cat: priority) {
		std::vector<const Member*> bucket;
		for (const Member& m: members)
			if (m.cat == cat) bucket.push_back(&m);
		for (size_t start = 0; start < bucket.size(); start += static_cast<size_t>(CHEVRON_SIZE)) {
			const int32_t col = chevron % width + 1;          // 1-based, as GetChevronPosition's currCol
			const int32_t length = chevron / width;
			const size_t count = std::min(bucket.size() - start, static_cast<size_t>(CHEVRON_SIZE));
			for (size_t j = 0; j < count; ++j) {
				const int32_t pos = static_cast<int32_t>(j) + 1;
				const int32_t offset = pos / 2;
				const Num intra = static_cast<Num>((pos % 2 == 0) ? -offset : offset) * F.airChevronStep;
				const int32_t column = col / 2;
				Num block = static_cast<Num>(column) * F.airChevronColumnOffset;
				if (col % 2 == 1) block = -block;
				const Num y = static_cast<Num>(-offset + column * column) * F.airChevronRowFactor -
				              static_cast<Num>(length) * F.airChevronLengthFactor;
				Slot s;
				s.cat = bucket[start + j]->cat;
				s.id = bucket[start + j]->id;
				s.across = (intra + block) * slot;
				s.behind = -y * slot;
				out.push_back(s);
			}
			++chevron;
		}
	}
	return true;
}

// a land unit's size in block cells: ceil(footprint * separation / step - 1e-9), at least one (03-046)
int32_t LandCells(const Member& m, Num separation, Num step) {
	return static_cast<int32_t>(LuaMax(1, LuaCeil(RowFootprint(m) * separation / step - CEIL_EPS)));
}

// the land block builder (03-046; the original's BlockBuilderLand, simplified to our categories and anchors): rows
// front to back, columns centre out, each anchor taking the first unit its row prefers whose cells-by-cells block
// (down and right from the anchor) is free. A fresh row whose whole scan places nothing force-places the preferred
// head unit at column 0, so a unit wider than the row (or barred everywhere) still gets a place.
// MO4: each anchor asks for the kind its place has in the original's rows (BlockRows.h). Ships and submarines use the same
// builder with their own rows, sizes and line spacing (PARITY:formations.lua:650-651, 834-958).
size_t QueueOf(const Member& m, BlockLayer layer) {
	if (layer == BlockLayer::Subs) return SHIP_QUEUES.find('s');
	if (layer == BlockLayer::Ships) {
		const size_t at = m.ship != 0 ? SHIP_QUEUES.find(m.ship) : std::string_view::npos;
		return at != std::string_view::npos ? at : SHIP_QUEUES.find('x');
	}
	switch (m.cat) {
		case Category::Front: return LAND_QUEUES.find('F');
		case Category::Artillery:
		case Category::Missile: return LAND_QUEUES.find('R');
		case Category::AntiAir: return LAND_QUEUES.find('A');
		case Category::Shield: return LAND_QUEUES.find('S');
		case Category::Intel: return LAND_QUEUES.find('U');
		default: return LAND_QUEUES.find('C');
	}
}

struct BlockPlan {
	BlockLayer layer = BlockLayer::Land;
	bool compact = false;
	int32_t width = 0;
	Num step = 0, separation = 0;
	Num line = 0;   // between rows
};

Num BlockSlots(const std::vector<Member>& members, const BlockPlan& blk, std::vector<Slot>& out) {
	const int32_t W = blk.width;
	const Num step = blk.step;
	const std::span<const std::string_view> rows = BlockRows(blk.layer, blk.compact, W);
	const std::string_view letters = blk.layer == BlockLayer::Land ? LAND_QUEUES : SHIP_QUEUES;
	struct Queued {
		const Member* member;
		int32_t cells;
	};
	std::vector<std::vector<Queued>> queues(letters.size());
	for (const Member& m: members) queues[QueueOf(m, blk.layer)].push_back({&m, LandCells(m, blk.separation, step)});
	for (auto& q: queues) {
		std::sort(q.begin(), q.end(), [](const Queued& a, const Queued& b) {
			if (a.member->tier != b.member->tier) return a.member->tier > b.member->tier;   // PARITY:formations.lua:106-114
			if (a.cells != b.cells) return a.cells > b.cells;   // larger cells first, then the unit id
			return a.member->id < b.member->id;
		});
	}
	// the queue a letter of a place's list means; r: the artillery, lowest tier first
	const auto queueAt = [&letters](char letter) { return letters.find(letter == 'r' ? 'R' : letter); };
	std::vector<size_t> tries;   // the order in which a letter takes its queue's units
	const auto orderOf = [&queues, &tries](char letter, size_t cat) {
		tries.resize(queues[cat].size());
		for (size_t i = 0; i < tries.size(); ++i) tries[i] = i;
		if (letter == 'r')
			std::stable_sort(tries.begin(), tries.end(), [&q = queues[cat]](size_t a, size_t b) { return q[a].member->tier < q[b].member->tier; });
	};
	const auto remainingCount = [&queues]() {
		int32_t n = 0;
		for (const auto& q: queues) n += static_cast<int32_t>(q.size());
		return n;
	};
	const auto remainingCells = [&queues]() {
		int32_t n = 0;
		for (const auto& q: queues)
			for (const Queued& item: q) n += item.cells;
		return n;
	};
	std::vector<std::vector<char>> occupied;
	const auto occupiedAt = [&occupied](int32_t r, int32_t c) {
		return r >= 0 && r < static_cast<int32_t>(occupied.size()) && c >= 0 && c < static_cast<int32_t>(occupied[r].size()) && occupied[r][c] != 0;
	};
	const auto rowOccupied = [&occupied](int32_t r) {
		if (r < 0 || r >= static_cast<int32_t>(occupied.size())) return false;
		for (const char cell: occupied[r])
			if (cell != 0) return true;
		return false;
	};
	const auto placeAt = [&occupied, &queues, &out, &blk, step](size_t cat, size_t at, int32_t col, int32_t row, int32_t cells, int32_t rowLen) {
		const Queued item = queues[cat][at];
		Slot s;
		s.startRow = row;
		s.cat = item.member->cat;
		s.id = item.member->id;
		s.across = (static_cast<Num>(col) + static_cast<Num>(cells - 1) / TWO - static_cast<Num>(rowLen - 1) / TWO) * step;   // a shortened row stands on the centre line too (formations.lua:917-932)
		s.behind = (static_cast<Num>(row) + static_cast<Num>(cells - 1) / TWO) * blk.line;
		out.push_back(s);
		if (static_cast<int32_t>(occupied.size()) < row + cells) occupied.resize(static_cast<size_t>(row + cells));
		for (int32_t r = row; r < row + cells; ++r) {
			if (static_cast<int32_t>(occupied[r].size()) < col + cells) occupied[r].resize(static_cast<size_t>(col + cells), 0);
			for (int32_t c = col; c < col + cells; ++c) occupied[r][c] = 1;
		}
		queues[cat].erase(queues[cat].begin() + static_cast<std::ptrdiff_t>(at));
	};
	int32_t row = 0;
	while (remainingCount() > 0) {
		// the row-parity shortening, at a fresh row only (a row a large unit above already occupies keeps its full
		// length): drop one column while the remaining units are fewer than the row, of the other parity, and their
		// cells together still fit the row
		const bool fresh = !rowOccupied(row);
		int32_t rowLen = W;
		const int32_t remaining = remainingCount();
		if (fresh && remaining < rowLen && (remaining % 2) != (rowLen % 2) && remainingCells() < rowLen) --rowLen;
		if (rowLen < 1) rowLen = 1;
		const bool shortened = rowLen < W;
		std::vector<int32_t> cols;
		for (int32_t c = 0; c < rowLen; ++c) cols.push_back(c);
		const Num centre = static_cast<Num>(rowLen - 1) / TWO;
		std::sort(cols.begin(), cols.end(), [centre](int32_t a, int32_t b) {
			const Num da = std::fabs(static_cast<Num>(a) - centre);
			const Num db = std::fabs(static_cast<Num>(b) - centre);
			if (da != db) return da < db;
			return a < b;   // centre out, ties to the lower column
		});
		bool placed = false;
		for (size_t vi = 0; vi < cols.size(); ++vi) {
			const int32_t col = cols[vi];
			if (occupiedAt(row, col)) continue;
			bool anchorPlaced = false;
			const std::string_view pref = PlaceTakes(PlaceAt(blk.layer, rows, row, rowLen, shortened, static_cast<int32_t>(vi)));
			for (size_t pi = 0; pi < pref.size() && !anchorPlaced; ++pi) {
				const size_t cat = queueAt(pref[pi]);
				if (cat == std::string_view::npos) continue;
				const auto& q = queues[cat];
				orderOf(pref[pi], cat);
				for (const size_t qi: tries) {
					const int32_t cells = q[qi].cells;
					if (cells > W || col + cells > rowLen) continue;   // wider than the row: the force below takes it
					if ((rowLen % 2) != 0 && col == (rowLen - 1) / 2 && (cells % 2) == 0 && remainingCount() > 1) continue;   // an even size is barred from the centre of an odd row, unless it is the last unit
					const int32_t whichCol = static_cast<int32_t>(vi) + 1;   // centre-out place, as the original's
					if (whichCol > rowLen - (cells / 2) * 2 && cells <= rowLen / 2) continue;   // a large unit is barred near the row's ends
					bool blocked = false;
					for (int32_t r = row; r < row + cells && !blocked; ++r)
						for (int32_t c = col; c < col + cells; ++c)
							if (occupiedAt(r, c)) blocked = true;
					if (blocked) continue;
					placeAt(cat, qi, col, row, cells, rowLen);
					anchorPlaced = true;
					placed = true;
					break;
				}
			}
		}
		if (!placed && fresh) {
			bool forced = false;
			const std::string_view pref = PlaceTakes(PlaceAt(blk.layer, rows, row, rowLen, shortened, 0));
			for (size_t pi = 0; pi < pref.size() && !forced; ++pi) {
				const size_t cat = queueAt(pref[pi]);
				if (cat == std::string_view::npos || queues[cat].empty()) continue;
				orderOf(pref[pi], cat);
				placeAt(cat, tries[0], 0, row, queues[cat][tries[0]].cells, rowLen);
				forced = true;
			}
			if (!forced) break;   // nothing left (the loop condition says otherwise)
		}
		++row;
	}
	return step;
}

} // namespace

// frm_values.lua V.rankWidth, table form
int32_t RankWidthTable(std::span<const RankPoint> t, int32_t n) {
	const Num nn = static_cast<Num>(n);
	if (t.empty()) return n;
	if (nn <= t[0].n) return static_cast<int32_t>(LuaMin(nn, t[0].width));
	for (size_t i = 1; i < t.size(); ++i) {
		const RankPoint& a = t[i - 1];
		const RankPoint& b = t[i];
		if (nn <= b.n)
			return static_cast<int32_t>(LuaMin(nn, DetMath::RoundHalfUp(a.width + (b.width - a.width) * (nn - a.n) / (b.n - a.n))));
	}
	if (t.size() < 2) return static_cast<int32_t>(LuaMin(nn, t[0].width));   // DESIGN: one row of the rank-width table means its width for every size (frm_layout.lua)
	const RankPoint& a = t[t.size() - 2];
	const RankPoint& b = t[t.size() - 1];
	return static_cast<int32_t>(LuaMin(nn, DetMath::RoundHalfUp(b.width + (b.width - a.width) * (nn - b.n) / (b.n - a.n))));
}

Kind KindOf(Num k) { return (k == 1) ? Kind::Compact : Kind::Line; }

bool Travel(bool present, Num v) { return !present || v != 0; }

void Facing(Num fx, Num fz, Num& outX, Num& outZ) {
	const Num l = std::sqrt(fx * fx + fz * fz);
	if (!(l > FACING_MIN) || l == std::numeric_limits<Num>::infinity()) {
		outX = 0;
		outZ = 1;
		return;
	}
	outX = fx / l;
	outZ = fz / l;
}

Category CategoryOf(const Member& m) {
	// FRM-001 v10 (categorizeUnits.lua, exclusive): shield, anti-air, intel, then artillery, front, missile, support
	if (m.shield) return Category::Shield;
	if (m.antiAir) return Category::AntiAir;
	if (m.intel) return Category::Intel;
	if (m.role == Role::Artillery) return Category::Artillery;
	if (m.role == Role::Front) return Category::Front;
	if (m.missile) return Category::Missile;
	return Category::Support;
}

Num RowFootprint(const Member& m) { return LuaMax(1, std::floor(m.footprint + DetMath::HALF)); }

// FRM-001 v10 (blueprints-units.lua PostProcessUnit): bombers 4, gunships 3, other air 2, capped by tech
// (T1 2, T2 3, T3 4); an excluded unit (experimental, structure/pod, transport that is no gunship) keeps its own.
Num AirFootprint(bool bomber, bool gunship, int32_t tech, bool excluded, Num fallback) {
	if (excluded) return fallback;
	const Num base = bomber ? AIR_LARGE : gunship ? AIR_MEDIUM : AIR_SMALL;
	switch (tech) {
		case 1: return LuaMin(base, AIR_SMALL);
		case 2: return LuaMin(base, AIR_MEDIUM);
		case 3: return LuaMin(base, AIR_LARGE);
		default: return base;
	}
}

Num RowStep(std::span<const StepPoint> t, Num f) {
	if (f <= t[0].footprint) return t[0].step;
	for (size_t i = 1; i < t.size(); ++i) {
		const StepPoint& a = t[i - 1];
		const StepPoint& b = t[i];
		if (f <= b.footprint) return a.step + (b.step - a.step) * (f - a.footprint) / (b.footprint - a.footprint);
	}
	return t[t.size() - 1].step;
}

// GetChevronPosition: offset = floor(pos/2), column = floor(col/2); x = signed offset by halfStep plus signed
// column by blockStep (negative on an even pos, negative on an odd col); y = (column^2 - offset) by rowStep less
// len by depthStep, and behind is -y
void ChevronPoint(int32_t pos, int32_t col, int32_t len, const AirValues& A, Num& across, Num& behind) {
	const int32_t offset = pos / 2;
	const int32_t column = col / 2;
	const Num posTerm = static_cast<Num>(offset) * A.halfStep;
	const Num colTerm = static_cast<Num>(column) * A.blockStep;
	across = (pos % 2 == 0 ? -posTerm : posTerm) + (col % 2 == 1 ? -colTerm : colTerm);
	behind = (static_cast<Num>(offset) - static_cast<Num>(column * column)) * A.rowStep + static_cast<Num>(len) * A.depthStep;
}

void ChevronPoint(int32_t pos, int32_t col, int32_t len, const LayoutValues& F, Num& across, Num& behind) {
	ChevronPoint(pos, col, len, F.air, across, behind);
}

Num Slowest(std::span<const Member> members) {
	bool has = false;
	Num v = 0;
	for (const Member& m: members)
		if (m.speed > 0 && (!has || m.speed < v)) {
			v = m.speed;
			has = true;
		}
	return v;
}

Layer LayerOf(const Member& m) { return m.fly ? Layer::Air : Layer::Ground; }

void SplitByLayer(std::span<const Member> members, std::vector<Member>& ground, std::vector<Member>& air) {
	ground.clear();
	air.clear();
	for (const Member& m: members) (LayerOf(m) == Layer::Air ? air : ground).push_back(m);
}

UnitId LeaderOf(std::span<const Slot> slots) {
	UnitId best = -1;
	int32_t bestPriority = 0;
	for (const Slot& s: slots) {
		if (s.leaderPriority <= 0 || s.id < 0) continue;
		if (s.leaderPriority > bestPriority || (s.leaderPriority == bestPriority && s.id < best)) {
			bestPriority = s.leaderPriority;
			best = s.id;
		}
	}
	return best;
}

Kind Shape(std::span<const Member> members, int32_t pick) {
	if (pick == static_cast<int32_t>(Kind::Line)) return Kind::Line;
	if (pick == static_cast<int32_t>(Kind::Compact)) return Kind::Compact;
	bool single = !members.empty() && members[0].def >= 0;   // the Lua's `kind` stays truthy
	const int32_t kind = single ? members[0].def : -1;
	for (const Member& m: members) {
		if (CategoryOf(m) == Category::Front) return Kind::Line;
		if (m.def < 0 || m.def != kind) single = false;
	}
	return single ? Kind::Line : Kind::Compact;
}

FormationType TypeOf(std::span<const Member> members) {
	bool fly = false, rest = false;
	for (const Member& m: members) {
		if (m.fly) fly = true;
		else rest = true;
	}
	if (fly && rest) return FormationType::Mixed;
	if (fly) return FormationType::Air;
	return FormationType::Surface;
}

bool BlockOf(std::span<const Member> members, Kind kind, const LayoutValues& F, Block& out) {
	if (!F.hasBlocks || members.empty()) return false;
	bool land = true, naval = true, subs = true;
	for (const Member& m: members) {
		if (m.fly) return false;
		if (m.water) land = false;
		else naval = false;
		if (!m.sub) subs = false;
	}
	if (land == naval) return false;   // mixed (or neither): the older layouts
	std::vector<Num> fps;
	fps.reserve(members.size());
	for (const Member& m: members) fps.push_back(RowFootprint(m));
	std::sort(fps.begin(), fps.end());
	const Num f = fps[(fps.size() + 1) / 2 - 1];   // median: fps[math.floor((#fps + 1) / 2)]
	Num step = 0;
	Num area = 0;
	if (land) {
		if (!F.landSteps.empty()) step = RowStep(F.landSteps, f);
		if (!(step > 0)) step = LuaMax(f * LAND_STEP_FRACTION, f + LAND_STEP_ABSOLUTE);   // DESIGN (03-046): no step table (the median-sized step)
		for (const Member& m: members) {
			const Num cells = static_cast<Num>(LandCells(m, F.separation, step));
			area = area + cells * cells;
		}
	} else {
		if (!F.hasNaval) return false;
		step = LuaMax(F.navalStepFraction * f, f + F.navalStepAbsolute);
	}
	out = {};
	out.step = step;
	out.gap = step;
	out.land = land;
	if (land) {
		const std::vector<LandBlockRow>& chosen = (kind == Kind::Compact) ? F.landB : F.landA;
		std::span<const LandBlockRow> t;
		if (!chosen.empty()) t = std::span<const LandBlockRow>(chosen.data(), chosen.size());
		else if (kind == Kind::Compact) t = std::span<const LandBlockRow>(LAND_COMPACT_DEFAULTS);
		else t = std::span<const LandBlockRow>(LAND_LINE_DEFAULTS);
		for (const LandBlockRow& row: t)
			if (row.areaUpTo < 0 || area <= row.areaUpTo) { out.width = row.width; break; }
	} else {
		// PARITY:formations.lua:637-651: one row of the table for both blocks, by the ships' area and the submarines'
		Num seaArea = 0, subArea = 0;
		for (const Member& m: members) {
			const Num cells = static_cast<Num>(LandCells(m, F.navalSeparation, step));
			(m.sub ? subArea : seaArea) += cells * cells;
		}
		const std::vector<NavalBlockRow>& t = (kind == Kind::Compact) ? F.navalB : F.navalA;
		for (const NavalBlockRow& row: t)
			if ((row.seaUpTo < 0 || seaArea <= row.seaUpTo) && (row.subUpTo < 0 || subArea <= row.subUpTo)) {
				out.width = subs ? row.subWidth : row.shipWidth;
				out.subWidth = row.subWidth;
				break;
			}
		out.gap = step * (1 + F.navalLineBreak);
	}
	return true;
}

namespace {
// MO4: the ground layer in the original's blocks: land units, ships and submarines each in their own, all with the front row at
// the order's point. False: a flier among them, or a table missing; the older layouts then
bool GroundBlocks(const std::vector<Member>& members, Kind kind, const LayoutValues& F, std::vector<Slot>& out, Num& slot) {
	std::vector<Member> land, water, ships, subs;
	for (const Member& m: members) {
		if (m.fly) return false;
		(m.water ? water : land).push_back(m);
		if (m.water) (m.sub ? subs : ships).push_back(m);
	}
	Block landBlk, seaBlk;
	if (!land.empty() && (!BlockOf(land, kind, F, landBlk) || landBlk.width <= 0 || !(landBlk.step > 0))) return false;
	if (!water.empty() && (!BlockOf(water, kind, F, seaBlk) || seaBlk.width <= 0 || seaBlk.subWidth <= 0 || !(seaBlk.step > 0))) return false;
	const bool compact = kind == Kind::Compact;
	if (!land.empty()) BlockSlots(land, {BlockLayer::Land, compact, landBlk.width, landBlk.step, F.separation, landBlk.step}, out);
	if (!ships.empty()) BlockSlots(ships, {BlockLayer::Ships, compact, seaBlk.width, seaBlk.step, F.navalSeparation, seaBlk.gap}, out);
	if (!subs.empty()) BlockSlots(subs, {BlockLayer::Subs, compact, seaBlk.subWidth, seaBlk.step, F.navalSeparation, seaBlk.gap}, out);
	slot = land.empty() ? seaBlk.step : landBlk.step;
	return true;
}
} // namespace

Num Slots(std::vector<Member>& members, Kind kind, const LayoutValues& F, const RankWidthFn& rankWidth,
          std::vector<Slot>& out) {
	out.clear();
	const int32_t n = static_cast<int32_t>(members.size());
	Num slot = 0;
	for (const Member& m: members) slot = LuaMax(slot, m.footprint);
	slot = slot + F.spacingExtra;
	if (n == 0) return slot;
	if (F.air.hasAir) {
		bool allFly = true;
		for (const Member& m: members) allFly = allFly && m.fly;
		const std::vector<int32_t>& widths = (kind == Kind::Compact) ? F.air.growthWidths : F.air.attackWidths;
		bool anyStrat = false;
		if (kind == Kind::Compact)
			for (const Member& m: members) anyStrat = anyStrat || m.stratBomber;
		bool hasRest = false;
		if (anyStrat)
			for (const Member& m: members) hasRest = hasRest || !m.stratBomber;
		if (allFly && (!widths.empty() || (anyStrat && !hasRest))) {
			slot = AirStep(members, F.air);
			for (Member& m: members) m.cat = Category::Front;   // as RowSlots: the slots are all of the front category, so Assign keeps the layout
			std::vector<const Member*> pool;
			pool.reserve(members.size());
			for (const Member& m: members) pool.push_back(&m);
			std::sort(pool.begin(), pool.end(), [](const Member* a, const Member* b) { return a->id < b->id; });
			if (anyStrat) {
				std::vector<const Member*> strat, rest;
				for (const Member* m: pool) (m->stratBomber ? strat : rest).push_back(m);
				StratSlots(strat, F.air, slot, out);
				if (!rest.empty()) AirChevronFill(members, rest, widths, F.air, slot, out);
			} else {
				AirChevronFill(members, pool, widths, F.air, slot, out);
			}
			return slot;
		}
	}
	Num rowStep = 0;
	if (RowSlots(members, F, out, rowStep)) return rowStep;   // PTH-006 v5: four land units of one size end in a row
	if (ChevronSlots(members, kind, F, slot, out)) return slot;   // FRM-001 v10: an all-fly group flies in chevrons
	if (F.hasBlocks && GroundBlocks(members, kind, F, out, slot)) return slot;   // 03-046, PTH-006 v7 R6, R7; MO4: the ships too
	Block blk;
	const bool hasBlk = BlockOf(members, kind, F, blk);
	if (hasBlk) slot = blk.step;
	const Num gap = hasBlk ? blk.gap : (F.hasRankGap ? F.rankGap : slot);
	std::vector<const Member*> row;
	row.reserve(members.size());
	if (kind == Kind::Compact) {   // REQ FRM-003 v1 R2; FRM-001 v10: front first, then the rank spread
		const int32_t w = std::max(1, (hasBlk && blk.width > 0) ? blk.width : F.blockWidth);
		std::vector<const Member*> fronts, arts, missiles, supports, shields, antiAirs, intels;
		for (const Member& m: members) {
			if (m.cat == Category::Artillery) arts.push_back(&m);
			else if (m.cat == Category::Front) fronts.push_back(&m);
			else if (m.cat == Category::Missile) missiles.push_back(&m);
			else if (m.cat == Category::Shield) shields.push_back(&m);
			else if (m.cat == Category::AntiAir) antiAirs.push_back(&m);
			else if (m.cat == Category::Intel) intels.push_back(&m);
			else supports.push_back(&m);
		}
		SpreadPools pools;
		pools.missile = missiles;
		pools.rest = arts;
		pools.intel = intels;
		pools.antiAir = antiAirs;
		pools.shield = shields;
		pools.support = supports;
		int32_t r = 0;
		if (!fronts.empty()) {   // the first row is all front; spare fronts spread behind it
			const int32_t first = std::min(w, static_cast<int32_t>(fronts.size()));
			row.clear();
			for (int32_t i = 0; i < first; ++i) row.push_back(fronts[static_cast<size_t>(i)]);
			Row(row, 0, slot, out);
			for (int32_t i = first; i < static_cast<int32_t>(fronts.size()); ++i) pools.spare.push_back(fronts[static_cast<size_t>(i)]);
			r = 1;
		}
		while (pools.Remaining() > 0) {
			std::vector<const Member*> spread;
			SpreadRank(pools, std::min(w, pools.Remaining()), spread);
			Row(spread, static_cast<Num>(r) * (hasBlk ? blk.gap : slot), slot, out);
			++r;
		}
		return slot;
	}
	bool one = !hasBlk && n <= F.singleKindRankMax;   // REQ FRM-001 v4 R8
	for (const Member& m: members)
		if (m.def < 0 || m.def != members[0].def || m.cat == Category::Front) { one = false; break; }
	if (one) {
		for (const Member& m: members) row.push_back(&m);
		Row(row, 0, slot, out);
		return slot;
	}
	// W: blk.width when the table matched (min with n); a block without a width is the Lua's error, here the rank width
	const int32_t W = (hasBlk && blk.width > 0) ? std::min(n, blk.width) : rankWidth(n);
	std::vector<const Member*> fronts, arts, supports, missiles, shields, antiAirs, intels;
	for (const Member& m: members) {
		if (m.cat == Category::Artillery) arts.push_back(&m);
		else if (m.cat == Category::Front) fronts.push_back(&m);
		else if (m.cat == Category::Missile) missiles.push_back(&m);
		else if (m.cat == Category::Shield) shields.push_back(&m);   // FRM-001 v10: bucketed apart from supports
		else if (m.cat == Category::AntiAir) antiAirs.push_back(&m);
		else if (m.cat == Category::Intel) intels.push_back(&m);
		else supports.push_back(&m);
	}
	// front rank: direct fire, artillery at the ends (REQ FRM-002 v2 R1, R2)
	std::vector<const Member*> front, spare, rest;
	for (int32_t i = 0; i < std::min(static_cast<int32_t>(fronts.size()), W); ++i) front.push_back(fronts[i]);
	for (int32_t i = W; i < static_cast<int32_t>(fronts.size()); ++i) spare.push_back(fronts[i]);
	const Member* artLeft = arts.size() > 0 ? arts[0] : nullptr;
	const Member* artCentre = arts.size() > 1 ? arts[1] : nullptr;
	const Member* artRight = arts.size() > 2 ? arts[2] : nullptr;   // DESIGN: the third artillery member goes right of the centre (frm_layout.lua slot order)
	for (size_t i = 3; i < arts.size(); ++i) rest.push_back(arts[i]);   // DESIGN: members after the first three artillery go to the back (frm_layout.lua)
	if (artLeft != nullptr) {
		if (static_cast<int32_t>(front.size()) < W) front.insert(front.begin(), artLeft);
		else rest.insert(rest.begin(), artLeft);
	}
	if (artRight != nullptr) {
		if (static_cast<int32_t>(front.size()) < W) front.push_back(artRight);
		else rest.push_back(artRight);
	}
	if (fronts.empty() && front.empty()) {   // no direct fire: support fills the front
		const int32_t k = std::min(W, static_cast<int32_t>(supports.size()));
		for (int32_t i = 0; i < k; ++i) front.push_back(supports[i]);
		supports.erase(supports.begin(), supports.begin() + k);
	}
	if (front.empty()) {                     // missile units only: they hold the front
		const int32_t k = std::min(W, static_cast<int32_t>(missiles.size()));
		for (int32_t i = 0; i < k; ++i) front.push_back(missiles[i]);
		missiles.erase(missiles.begin(), missiles.begin() + k);
	}
	if (front.empty()) {                     // FRM-001 v10: only the spread categories left, in template fallback order
		for (std::vector<const Member*>* pool: {&antiAirs, &shields, &intels}) {
			if (!front.empty()) break;
			const int32_t k = std::min(W, static_cast<int32_t>(pool->size()));
			for (int32_t i = 0; i < k; ++i) front.push_back((*pool)[static_cast<size_t>(i)]);
			pool->erase(pool->begin(), pool->begin() + k);
		}
	}
	Row(front, 0, slot, out);
	// ranks behind (REQ FRM-002 v2 R2, R3; FRM-001 v10 spread): ends anti-air/intel, quarters shields, centre
	// artillery/missiles/spare fronts, the rest centre-out in the old fallback order
	SpreadPools pools;
	if (artCentre != nullptr) pools.centre.push_back(artCentre);
	pools.missile = missiles;
	pools.spare = spare;
	pools.rest = rest;
	pools.intel = intels;
	pools.antiAir = antiAirs;
	pools.shield = shields;
	pools.support = supports;
	for (int32_t r = 1; pools.Remaining() > 0; ++r) {
		std::vector<const Member*> spread;
		SpreadRank(pools, std::min(W, pools.Remaining()), spread);
		Row(spread, static_cast<Num>(r) * gap, slot, out);
	}
	return slot;
}

// a re-plan on the way: units and slots paired again from left to right
static void AssignSlots(std::vector<Slot>& slots, std::span<const Member> members, Num x, Num z, Num rx, Num rz) {
	// 03-032, 03-046: a slot was built for its original occupant's size and chevron.
	// Only exchange compatible slots. Visit pools in first-slot order.
	struct Unit {
		Num a;
		UnitId id;
	};
	struct Pool {
		std::vector<Unit> units;
		std::vector<Slot*> places;
	};
	// FORM-SPACE: lateral drift in a column says nothing about which member belongs in front.
	// Once moving, only trade left/right within the same rank.
	std::map<UnitId, Num> ranks;
	for (const Slot& s: slots) ranks[s.id] = s.behind;
	using Key = std::tuple<Category, int32_t, Num, bool, int32_t, bool, Num>;
	std::map<Key, Pool> pools;
	std::map<UnitId, Pool*> byId;
	for (const Member& m: members) {
		Pool& pool = pools[{m.cat, m.tier, RowFootprint(m), m.fly, m.fly ? m.airPriority : 0, m.fly && m.stratBomber, ranks[m.id]}];
		pool.units.push_back({(m.x - x) * rx + (m.z - z) * rz, m.id});
		byId[m.id] = &pool;
	}
	std::vector<Pool*> order;
	for (Slot& s: slots) {
		const auto it = byId.find(s.id);
		if (it == byId.end()) continue;
		Pool* pool = it->second;
		if (pool->places.empty()) order.push_back(pool);
		pool->places.push_back(&s);
	}
	int32_t nextPriority = 1;   // FRM-002 v2: per successful pairing, across the categories of this Assign
	for (Pool* pool: order) {
		auto& us = pool->units;
		auto& ss = pool->places;
		// ties across (a column): the unit id (DESIGN 2026-10-27, Q115 F5)
		std::sort(us.begin(), us.end(), [](const Unit& a, const Unit& b) {
			if (a.a != b.a) return a.a < b.a;
			return a.id < b.id;
		});
		std::sort(ss.begin(), ss.end(), [](const Slot* a, const Slot* b) {
			if (a->across != b->across) return a->across < b->across;
			if (a->behind != b->behind) return a->behind < b->behind;
			return a->id < b->id;
		});
		for (size_t k = 0; k < ss.size() && k < us.size(); ++k) {
			ss[k]->id = us[k].id;
			ss[k]->leaderPriority = nextPriority++;   // FRM-002 v2: 1, 2, ... in pairing order (per layer: one Assign a plan)
		}
	}
}

// the front row runs from its left end to its right (Row, RowSlots); the blocks and the aircraft lay theirs from the middle out
static bool LaidFromLeft(const std::vector<Slot>& slots) {
	size_t n = 1;
	for (; n < slots.size() && slots[n].behind == slots[0].behind; ++n)
		if (slots[n].across <= slots[n - 1].across) return false;
	if (n < slots.size() && slots[n].startRow == slots[0].startRow) return false;   // aircraft, or a large unit in a block
	return n > 1;
}

// the slots, by index, in the order Assign fills them: farthest first from a point well ahead of the front row's middle; of two
// as far, the one the original lays first. `largest`: the largest footprint of the group, map units
// PARITY: lua.nx2 formations.lua:918-932: a row's first place is its middle, the left one of two, then right and left by turns
static std::vector<size_t> FillOrder(const std::vector<Slot>& slots, Num largest) {
	constexpr Num EXTENT_LEAST = 2;   // PARITY:CAiFormationInstance.cpp:3014
	constexpr Num SPAN_MORE = 2;      // PARITY:CAiFormationInstance.cpp:2831
	Num left = slots[0].across, right = left, front = slots[0].behind, rear = front;
	for (const Slot& s: slots) {
		left = std::min(left, s.across);
		right = std::max(right, s.across);
		front = std::min(front, s.behind);
		rear = std::max(rear, s.behind);
	}
	const bool fromLeft = LaidFromLeft(slots);
	size_t middle = 0;
	for (size_t i = 1; fromLeft && i < slots.size() && slots[i].behind == slots[0].behind; ++i)
		if (std::fabs(slots[i].across) < std::fabs(slots[middle].across)) middle = i;
	const Num extent = std::max({EXTENT_LEAST, right - left, rear - front});
	const Num pointAhead = extent * (largest + SPAN_MORE) - slots[middle].behind;
	std::vector<Num> away;   // squared
	std::vector<size_t> order;
	for (const Slot& s: slots) {
		const Num da = s.across - slots[middle].across, db = s.behind + pointAhead;
		order.push_back(order.size());
		away.push_back(da * da + db * db);
	}
	std::sort(order.begin(), order.end(), [&away, &slots, fromLeft](size_t a, size_t b) {
		if (away[a] != away[b]) return away[a] > away[b];
		if (fromLeft && slots[a].behind != slots[b].behind) return slots[a].behind < slots[b].behind;
		if (fromLeft && slots[a].across != slots[b].across) return slots[a].across > slots[b].across;
		return a < b;
	});
	return order;
}

void Assign(std::vector<Slot>& slots, std::span<const Member> members, const Pairing& o) {
	constexpr Num OWN_FACING_COS = static_cast<Num>(-0.30901699);   // PARITY:CAiFormationInstance.cpp:3196 the cosine of 1.8849558 rad
	if (slots.empty() || members.empty()) return;
	// A group that faces less than 108 degrees away from the formation's facing is turned to it for the pairing: its places are
	// taken along its own facing. Else as it stands.
	Num fx = o.fx, fz = o.fz;
	if (o.headX != 0 || o.headZ != 0) {
		Num hx = 0, hz = 1;
		Facing(o.headX, o.headZ, hx, hz);
		if (hx * fx + hz * fz > OWN_FACING_COS) {
			fx = hx;
			fz = hz;
		}
	}
	const Num rx = fz, rz = -fx;
	struct Free {
		Num across, ahead;   // map units from the units' mean place
		UnitId id;
	};
	using Key = std::tuple<Category, int32_t, Num, bool, int32_t, bool>;   // 03-032, 03-046: a slot was built for its original occupant's tier, size and chevron
	std::map<Key, std::vector<Free>> pools;
	std::map<UnitId, std::vector<Free>*> poolOf;
	Num cx = 0, cz = 0, largest = 0;
	for (const Member& m: members) {
		cx = cx + m.x;
		cz = cz + m.z;
		largest = std::max(largest, RowFootprint(m));
	}
	cx = cx / static_cast<Num>(members.size());
	cz = cz / static_cast<Num>(members.size());
	for (const Member& m: members) {
		std::vector<Free>& pool = pools[{m.cat, m.tier, RowFootprint(m), m.fly, m.fly ? m.airPriority : 0, m.fly && m.stratBomber}];
		const Num dx = (m.x - cx) / o.mu, dz = (m.z - cz) / o.mu;
		pool.push_back({dx * rx + dz * rz, dx * fx + dz * fz, m.id});
		poolOf[m.id] = &pool;
	}
	Num meanAcross = 0, meanBehind = 0;
	for (const Slot& s: slots) {
		meanAcross = meanAcross + s.across;
		meanBehind = meanBehind + s.behind;
	}
	meanAcross = meanAcross / static_cast<Num>(slots.size());
	meanBehind = meanBehind / static_cast<Num>(slots.size());
	int32_t nextPriority = 1;   // FRM-002 v2: per successful pairing, across the categories of this Assign
	for (const size_t at: FillOrder(slots, largest)) {
		Slot& s = slots[at];
		const auto it = poolOf.find(s.id);
		if (it == poolOf.end() || it->second->empty()) continue;
		std::vector<Free>& pool = *it->second;
		const Num across = s.across - meanAcross, ahead = meanBehind - s.behind;
		size_t best = 0;
		Num bestGap = 0;
		for (size_t i = 0; i < pool.size(); ++i) {
			const Num da = across - pool[i].across, db = ahead - pool[i].ahead;
			const Num gap = da * da + db * db;
			if (i > 0 && (gap > bestGap || (gap == bestGap && pool[i].id > pool[best].id))) continue;
			best = i;
			bestGap = gap;
		}
		s.id = pool[best].id;
		s.leaderPriority = nextPriority++;
		pool[best] = pool.back();
		pool.pop_back();
	}
}

void SlotWorld(Num cx, Num cz, Num fx, Num fz, Num rx, Num rz, Num across, Num behind, Num mu, Num& x, Num& z) {
	x = cx + (rx * across - fx * behind) * mu;
	z = cz + (rz * across - fz * behind) * mu;
}

bool PosIsFree(std::span<const AssignedSlot> assigned, Num x, Num z, Num sizeMu, Num mu, bool fly) {
	for (const AssignedSlot& s: assigned) {
		if (s.fly != fly) continue;   // another layer (air against ground) never blocks
		const Num spacing = LuaMax(s.sizeMu, sizeMu) * mu;
		if (spacing > std::fabs(x - s.x)) {
			if (spacing > std::fabs(z - s.z)) return false;
		}
	}
	return true;
}

AssignedGrid::AssignedGrid(Num cell) : cell_(std::isfinite(cell) && cell > 0 ? static_cast<double>(cell) : 1.0) {}

int64_t AssignedGrid::Key(int32_t cx, int32_t cz) const {
	return (static_cast<int64_t>(cx) << 32) ^ static_cast<int64_t>(static_cast<uint32_t>(cz));
}

int32_t AssignedGrid::Cell(double v) const {
	const double c = std::floor(v / cell_);
	if (c > 1e9) return 1000000000;
	if (c < -1e9) return -1000000000;
	return static_cast<int32_t>(c);
}

void AssignedGrid::Add(const AssignedSlot& s) {
	const uint32_t at = static_cast<uint32_t>(all_.size());
	all_.push_back(s);
	if (!std::isfinite(s.x) || !std::isfinite(s.z) || !std::isfinite(s.sizeMu)) {
		loose_.push_back(at);
		return;
	}
	widest_ = LuaMax(widest_, s.sizeMu);
	cells_[Key(Cell(static_cast<double>(s.x)), Cell(static_cast<double>(s.z)))].push_back(at);
}

bool AssignedGrid::IsFree(Num x, Num z, Num sizeMu, Num mu, bool fly) const {
	// the exact test of PosIsFree for one entry; a blocker is order-independent, so the visiting order does not matter
	const auto blocks = [&](const AssignedSlot& s) {
		if (s.fly != fly) return false;
		const Num spacing = LuaMax(s.sizeMu, sizeMu) * mu;
		return spacing > std::fabs(x - s.x) && spacing > std::fabs(z - s.z);
	};
	const Num reach = LuaMax(widest_, sizeMu) * mu;   // no finite entry's spacing is above this
	const auto linear = [&]() {
		for (const AssignedSlot& s: all_)
			if (blocks(s)) return false;
		return true;
	};
	if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(reach) || !(mu > 0) || !(reach >= 0)) return linear();
	for (const uint32_t i: loose_)
		if (blocks(all_[i])) return false;
	const double rx = static_cast<double>(reach), dx = static_cast<double>(x), dz = static_cast<double>(z);
	const int32_t x0 = Cell(dx - rx) - 1, x1 = Cell(dx + rx) + 1, z0 = Cell(dz - rx) - 1, z1 = Cell(dz + rx) + 1;
	const int64_t rect = static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(z1 - z0 + 1);
	if (rect > static_cast<int64_t>(all_.size()) + 1) return linear();   // a wide probe over few slots: the scan is cheaper
	for (int32_t cx = x0; cx <= x1; ++cx) {
		for (int32_t cz = z0; cz <= z1; ++cz) {
			const auto it = cells_.find(Key(cx, cz));
			if (it == cells_.end()) continue;
			for (const uint32_t i: it->second)
				if (blocks(all_[i])) return false;
		}
	}
	return true;
}

bool AssignedGrid::SpiralTaken(Num reqX, Num reqZ, Num sizeMu, Num mu, bool fly, SpiralRows& rows) const {
	constexpr int32_t SPOTS = static_cast<int32_t>(std::tuple_size_v<SpiralRows>);
	const Num reach = LuaMax(widest_, sizeMu) * mu;
	if (!std::isfinite(reqX) || !std::isfinite(reqZ) || !std::isfinite(reach) || !(mu > 0) || !(reach >= 0)) return false;
	std::array<Num, SPOTS> xs, zs;   // the spiral's own places, to the bit
	for (int32_t i = 0; i < SPOTS; ++i) {
		xs[i] = reqX + static_cast<Num>(i - SPIRAL_RINGS) * mu;
		zs[i] = reqZ + static_cast<Num>(i - SPIRAL_RINGS) * mu;
	}
	rows.fill(0);
	const auto mark = [&](const AssignedSlot& s) {   // IsFree's test of one entry, for all the spots
		if (s.fly != fly) return;
		const Num spacing = LuaMax(s.sizeMu, sizeMu) * mu;
		uint64_t column = 0;
		for (int32_t i = 0; i < SPOTS; ++i) column |= static_cast<uint64_t>(spacing > std::fabs(zs[i] - s.z)) << i;
		if (column == 0) return;
		for (int32_t i = 0; i < SPOTS; ++i)
			if (spacing > std::fabs(xs[i] - s.x)) rows[i] |= column;
	};
	const double rx = static_cast<double>(reach);
	const int32_t x0 = Cell(static_cast<double>(xs.front()) - rx) - 1, x1 = Cell(static_cast<double>(xs.back()) + rx) + 1;
	const int32_t z0 = Cell(static_cast<double>(zs.front()) - rx) - 1, z1 = Cell(static_cast<double>(zs.back()) + rx) + 1;
	const int64_t rect = static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(z1 - z0 + 1);
	if (rect > static_cast<int64_t>(all_.size())) {   // few places given: all of them
		for (const AssignedSlot& s: all_) mark(s);
		return true;
	}
	for (const uint32_t i: loose_) mark(all_[i]);
	for (int32_t cx = x0; cx <= x1; ++cx) {
		for (int32_t cz = z0; cz <= z1; ++cz) {
			const auto it = cells_.find(Key(cx, cz));
			if (it == cells_.end()) continue;
			for (const uint32_t i: it->second) mark(all_[i]);
		}
	}
	return true;
}

namespace {

constexpr int32_t LastRing() {   // the ring in which the probe cap is reached; ring r has 8 r spots
	int32_t attempts = 0, ring = 0;
	while (attempts < MAX_PROBES) attempts += 8 * ++ring;   // DESIGN: the spots of a square ring
	return ring;
}
static_assert(LastRing() == SPIRAL_RINGS && std::tuple_size_v<SpiralRows> <= 64, "a row of the spiral is one word");   // DESIGN: its bits

// the spiral's rings first..last, isFree(dx, dz, x, z)
template<class IsFree> bool Rings(int32_t first, int32_t last, Num reqX, Num reqZ, Num mu, const IsFree& isFree, Num& outX, Num& outZ) {
	for (int32_t radius = first; radius <= last; ++radius) {
		for (int32_t dx = -radius; dx <= radius; ++dx) {
			const int32_t step = (dx == -radius || dx == radius) ? 1 : radius * 2;   // inner rows probed only at their ends
			for (int32_t dz = -radius; dz <= radius; dz += step) {
				const Num x = reqX + static_cast<Num>(dx) * mu;
				const Num z = reqZ + static_cast<Num>(dz) * mu;
				if (!isFree(dx, dz, x, z)) continue;
				outX = x;
				outZ = z;
				return true;
			}
		}
	}
	return false;
}

} // namespace

bool FindFreeSlot(Num reqX, Num reqZ, Num mu, const FreeSlotFn& isFree, Num& outX, Num& outZ) {
	return Rings(1, SPIRAL_RINGS, reqX, reqZ, mu, [&](int32_t, int32_t, Num x, Num z) { return isFree(x, z); }, outX, outZ);
}

bool TakeSlot(Num reqX, Num reqZ, Num sizeMu, Num mu, const FreeSlotFn& canStand, AssignedGrid& assigned, Num& outX, Num& outZ, bool inOneGo) {
	const FreeSlotFn isFree = [&](Num x, Num z) { return assigned.IsFree(x, z, sizeMu, mu, false) && canStand(x, z); };
	Num x = reqX, z = reqZ;
	const auto search = [&] {
		if (!inOneGo) return FindFreeSlot(reqX, reqZ, mu, isFree, x, z);
		constexpr int32_t CLOSE_BY = 2;   // DESIGN: most units find a place this near; one by one is cheaper there
		const auto one = [&](int32_t, int32_t, Num px, Num pz) { return isFree(px, pz); };
		if (Rings(1, CLOSE_BY, reqX, reqZ, mu, one, x, z)) return true;
		SpiralRows taken;
		if (!assigned.SpiralTaken(reqX, reqZ, sizeMu, mu, false, taken)) return Rings(CLOSE_BY + 1, SPIRAL_RINGS, reqX, reqZ, mu, one, x, z);
		return Rings(CLOSE_BY + 1, SPIRAL_RINGS, reqX, reqZ, mu, [&](int32_t dx, int32_t dz, Num px, Num pz) {
			return ((taken[dx + SPIRAL_RINGS] >> (dz + SPIRAL_RINGS)) & 1u) == 0 && canStand(px, pz);
		}, x, z);
	};
	if (!isFree(x, z) && !search()) return false;
	assigned.Add({x, z, sizeMu, false});
	outX = x;
	outZ = z;
	return true;
}

void MakePlan(std::span<const Member> members, const PlanOrder& o, const LayoutValues& F, const RankWidthFn& rankWidth,
              Plan& out) {
	Num fx = 0, fz = 1;
	Facing(o.fx, o.fz, fx, fz);
	const Num rx = fz, rz = -fx;   // across, to the right of the facing
	const Kind kind = KindOf(o.kind);
	std::vector<Member> list;
	list.reserve(members.size());
	std::unordered_set<int32_t> seen;   // first occurrence of an id wins, as the scan of `list` did
	seen.reserve(members.size());
	for (const Member& m: members) {
		if (!seen.insert(static_cast<int32_t>(m.id)).second) continue;
		Member c = m;
		c.cat = CategoryOf(m);
		list.push_back(c);
	}
	std::sort(list.begin(), list.end(), ById);
	out.type = TypeOf(list);
	out.slots.clear();
	out.slot = Slots(list, kind, F, rankWidth, out.slots);
	for (Slot& s: out.slots) {   // MO2b: before the pairing, by the member the slot was built for
		const auto m = std::lower_bound(list.begin(), list.end(), s.id, [](const Member& a, UnitId id) { return a.id < id; });
		s.startRow = (m == list.end() || m->fly) ? 0 : StartRow(s.startRow, m->water);
	}
	Assign(out.slots, list, {fx, fz, o.headX, o.headZ, o.mu});
	for (Slot& s: out.slots) {
		SlotWorld(o.x, o.z, fx, fz, rx, rz, s.across, s.behind, o.mu, s.x, s.z);
		s.front = s.behind == 0;
	}
	std::sort(out.slots.begin(), out.slots.end(), [](const Slot& a, const Slot& b) { return a.id < b.id; });
	out.kind = kind;
	out.fx = fx;
	out.fz = fz;
	out.rx = rx;
	out.rz = rz;
}

LayerInfo InfoOfPlan(Layer layer, const Plan& plan, Num slowest) {
	LayerInfo info;
	info.layer = layer;
	info.slowest = slowest;
	info.leader = LeaderOf(plan.slots);
	if (plan.slots.empty()) {
		info.extentX = EXTENT_MIN;
		info.extentZ = EXTENT_MIN;
		return info;
	}
	Num minX = plan.slots[0].x, maxX = minX, minZ = plan.slots[0].z, maxZ = minZ;
	for (const Slot& s: plan.slots) {
		info.cx = info.cx + s.x;
		info.cz = info.cz + s.z;
		minX = LuaMin(minX, s.x);
		maxX = LuaMax(maxX, s.x);
		minZ = LuaMin(minZ, s.z);
		maxZ = LuaMax(maxZ, s.z);
	}
	const Num n = static_cast<Num>(plan.slots.size());
	info.cx = info.cx / n;
	info.cz = info.cz / n;
	info.extentX = LuaMax(EXTENT_MIN, maxX - minX);
	info.extentZ = LuaMax(EXTENT_MIN, maxZ - minZ);
	return info;
}

LayerInfo InfoOfPlan(Layer layer, const Plan& plan, std::span<const Member> members) {
	return InfoOfPlan(layer, plan, Slowest(members));
}

bool Overlap(const LayerInfo& a, const LayerInfo& b) {
	return std::fabs(a.cx - b.cx) <= a.extentX + b.extentX && std::fabs(a.cz - b.cz) <= a.extentZ + b.extentZ;
}

static void JoinLayers(LayerInfo& ground, LayerInfo& air) {
	const Num slowest = LuaMin(ground.slowest, air.slowest);
	const Num extentX = LuaMax(LuaMax(ground.extentX, air.extentX), MERGED_EXTENT_MIN);
	const Num extentZ = LuaMax(LuaMax(ground.extentZ, air.extentZ), MERGED_EXTENT_MIN);
	ground.slowest = slowest;
	air.slowest = slowest;
	air.leader = ground.leader;
	ground.extentX = extentX;
	air.extentX = extentX;
	ground.extentZ = extentZ;
	air.extentZ = extentZ;
	air.cx = ground.cx;
	air.cz = ground.cz;
}

void MergeLayers(LayerInfo& ground, LayerInfo& air) {
	if (Overlap(ground, air)) JoinLayers(ground, air);
}

bool StartTogether(std::span<const Member> ground, std::span<const Member> air, const LayerInfo& g, const LayerInfo& a, Num mu) {
	if (ground.empty() || air.empty()) return false;
	const auto box = [mu](std::span<const Member> list, const LayerInfo& laid) {
		LayerInfo b;
		for (const Member& m: list) {
			b.cx = b.cx + m.x;
			b.cz = b.cz + m.z;
		}
		b.cx = b.cx / static_cast<Num>(list.size());
		b.cz = b.cz / static_cast<Num>(list.size());
		b.extentX = LuaMax(laid.extentX, START_EXTENT_MIN * mu);
		b.extentZ = LuaMax(laid.extentZ, START_EXTENT_MIN * mu);
		return b;
	};
	return Overlap(box(ground, g), box(air, a));
}

bool PlanLayers(std::span<const Member> members, const PlanOrder& o, const LayoutValues& F, const RankWidthFn& rankWidth,
                LayerPlans& out) {
	std::vector<Member> ground, air;
	SplitByLayer(members, ground, air);
	out = LayerPlans{};
	const auto leaderOr = [](const Plan& p) {
		UnitId l = LeaderOf(p.slots);
		if (l < 0 && !p.slots.empty()) l = p.slots.front().id;   // slots are in id order: the lowest id
		return l;
	};
	if (!ground.empty()) {
		MakePlan(ground, o, F, rankWidth, out.ground);
		out.groundInfo = InfoOfPlan(Layer::Ground, out.ground, std::span<const Member>(ground));
		out.groundInfo.leader = leaderOr(out.ground);
		out.hasGround = !out.ground.slots.empty();
	}
	if (!air.empty()) {
		MakePlan(air, o, F, rankWidth, out.air);
		out.airInfo = InfoOfPlan(Layer::Air, out.air, std::span<const Member>(air));
		out.airInfo.leader = leaderOr(out.air);
		out.hasAir = !out.air.slots.empty();
	}
	if (out.hasGround && out.hasAir && StartTogether(ground, air, out.groundInfo, out.airInfo, o.mu)) {
		JoinLayers(out.groundInfo, out.airInfo);
		out.merged = true;
	}
	return out.merged;
}

std::vector<UnitId> Replan(std::vector<Slot>& slots, std::span<const Member> members, Num cx, Num cz, Num rx, Num rz) {
	std::vector<std::pair<UnitId, std::pair<Num, Num>>> before;
	for (const Slot& s: slots) before.push_back({s.id, {s.across, s.behind}});
	AssignSlots(slots, members, cx, cz, rx, rz);
	std::vector<UnitId> changed;
	for (const Slot& s: slots) {
		if (s.id < 0) continue;
		const auto it = std::find_if(before.begin(), before.end(), [&s](const auto& b) { return b.first == s.id; });
		if (it == before.end() || it->second.first != s.across || it->second.second != s.behind) changed.push_back(s.id);
	}
	std::sort(changed.begin(), changed.end());
	return changed;
}

bool ReplanDue(int32_t frame, int32_t orderFrame, int32_t fps, int32_t visitSteps) {
	const int32_t every = std::max<int32_t>(1, static_cast<int32_t>(REPLAN_S * static_cast<Num>(fps)));
	// Lags runs on global frame multiples. An order can start between those visits.
	const int32_t elapsed = frame - orderFrame;
	return elapsed >= every && elapsed % every < visitSteps;
}

bool AntiAirByWeapons(std::span<const uint32_t> onlyTargetMasks, uint32_t airMask) {
	if (onlyTargetMasks.empty() || airMask == 0) return false;
	for (const uint32_t m: onlyTargetMasks)
		if (m == 0 || (m & ~airMask) != 0) return false;
	return true;
}

bool IntelByParams(std::string_view intel, std::string_view backup, bool fly) {
	return intel.empty() ? !fly && backup == "0" : intel == "1";
}

BatchKey KeyOf(int32_t team, const FormationParams& p, bool shift) {
	Num fx = 0, fz = 1;
	Facing(p.fx, p.fz, fx, fz);
	BatchKey k;
	k.team = team;
	k.shift = shift ? 1 : 0;
	k.x = DetMath::RoundHalfUp(p.x);
	k.z = DetMath::RoundHalfUp(p.z);
	k.fx = DetMath::RoundHalfUp(fx * KEY_FACING);
	k.fz = DetMath::RoundHalfUp(fz * KEY_FACING);
	k.kind = static_cast<int32_t>(KindOf(p.kind));
	k.travel = Travel(p.hasTravel, p.travel) ? 1 : 0;
	k.order = DetMath::RoundHalfUp(p.order);
	k.layX = DetMath::RoundHalfUp(p.LayX());
	k.layZ = DetMath::RoundHalfUp(p.LayZ());
	return k;
}

} // namespace KT1::Core::Formations
