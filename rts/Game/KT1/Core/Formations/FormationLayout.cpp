/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: gamedata/frm_layout.lua and frm_values.lua V.rankWidth, function by function (FormationLayout.h).
// Each function names the Lua it replaces; the arithmetic is the Lua's, in float and in its order. No engine include.

#include "FormationLayout.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

// Lua 5.1 math.max(a, b) / math.min(a, b): the first unless the second is strictly beyond it
Num LuaMax(Num a, Num b) { return (b > a) ? b : a; }
Num LuaMin(Num a, Num b) { return (b < a) ? b : a; }
// Lua: math.ceil(x)
Num LuaCeil(Num x) { return std::ceil(x); }

bool ById(const Member& a, const Member& b) { return a.id < b.id; }

// L.Slots Row(list, depth): a centred rank, one slot apart
void Row(std::span<const Member* const> list, Num depth, Num slot, std::vector<Slot>& out) {
	const Num k = static_cast<Num>(list.size());
	for (size_t i = 0; i < list.size(); ++i) {
		Slot s;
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

// a land unit's size in block cells: ceil(footprint * separation / step - 1e-9), at least one (03-046)
int32_t LandCells(const Member& m, Num separation, Num step) {
	return static_cast<int32_t>(LuaMax(1, LuaCeil(RowFootprint(m) * separation / step - CEIL_EPS)));
}

// the land block builder (03-046; the original's BlockBuilderLand, simplified to our categories and anchors): rows
// front to back, columns centre out, each anchor taking the first unit its row prefers whose cells-by-cells block
// (down and right from the anchor) is free. A fresh row whose whole scan places nothing force-places the preferred
// head unit at column 0, so a unit wider than the row (or barred everywhere) still gets a place.
Num LandBlockSlots(const std::vector<Member>& members, const Block& blk, const LayoutValues& F, std::vector<Slot>& out) {
	const int32_t W = blk.width;
	const Num step = blk.step;
	struct Queued {
		const Member* member;
		int32_t cells;
	};
	std::vector<Queued> queues[4];   // by Category: Front, Artillery, Missile, Support
	for (const Member& m: members) queues[static_cast<size_t>(m.cat)].push_back({&m, LandCells(m, F.separation, step)});
	for (auto& q: queues) {
		std::sort(q.begin(), q.end(), [](const Queued& a, const Queued& b) {
			if (a.cells != b.cells) return a.cells > b.cells;   // larger cells first, then the unit id
			return a.member->id < b.member->id;
		});
	}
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
	const auto placeAt = [&occupied, &queues, &out, W, step, TWO](size_t cat, size_t at, int32_t col, int32_t row, int32_t cells) {
		const Queued item = queues[cat][at];
		Slot s;
		s.cat = item.member->cat;
		s.id = item.member->id;
		s.across = (static_cast<Num>(col) + static_cast<Num>(cells - 1) / TWO - static_cast<Num>(W - 1) / TWO) * step;
		s.behind = (static_cast<Num>(row) + static_cast<Num>(cells - 1) / TWO) * step;
		out.push_back(s);
		if (static_cast<int32_t>(occupied.size()) < row + cells) occupied.resize(static_cast<size_t>(row + cells));
		for (int32_t r = row; r < row + cells; ++r) {
			if (static_cast<int32_t>(occupied[r].size()) < col + cells) occupied[r].resize(static_cast<size_t>(col + cells), 0);
			for (int32_t c = col; c < col + cells; ++c) occupied[r][c] = 1;
		}
		queues[cat].erase(queues[cat].begin() + static_cast<std::ptrdiff_t>(at));
	};
	const Category frontFirst[4] = {Category::Front, Category::Artillery, Category::Missile, Category::Support};
	const Category behindFirst[4] = {Category::Artillery, Category::Missile, Category::Front, Category::Support};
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
		std::vector<int32_t> cols;
		for (int32_t c = 0; c < rowLen; ++c) cols.push_back(c);
		const Num centre = static_cast<Num>(rowLen - 1) / TWO;
		std::sort(cols.begin(), cols.end(), [centre](int32_t a, int32_t b) {
			const Num da = std::fabs(static_cast<Num>(a) - centre);
			const Num db = std::fabs(static_cast<Num>(b) - centre);
			if (da != db) return da < db;
			return a < b;   // centre out, ties to the lower column
		});
		const Category* const pref = (row == 0) ? frontFirst : behindFirst;
		bool placed = false;
		for (size_t vi = 0; vi < cols.size(); ++vi) {
			const int32_t col = cols[vi];
			if (occupiedAt(row, col)) continue;
			bool anchorPlaced = false;
			for (int32_t pi = 0; pi < 4 && !anchorPlaced; ++pi) {
				const size_t cat = static_cast<size_t>(pref[pi]);
				auto& q = queues[cat];
				for (size_t qi = 0; qi < q.size(); ++qi) {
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
					placeAt(cat, qi, col, row, cells);
					anchorPlaced = true;
					placed = true;
					break;
				}
			}
		}
		if (!placed && fresh) {
			bool forced = false;
			for (int32_t pi = 0; pi < 4 && !forced; ++pi) {
				const size_t cat = static_cast<size_t>(pref[pi]);
				if (queues[cat].empty()) continue;
				placeAt(cat, 0, 0, row, queues[cat][0].cells);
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
	if (m.role == Role::Artillery) return Category::Artillery;
	if (m.role == Role::Front) return Category::Front;
	if (m.missile) return Category::Missile;
	return Category::Support;
}

Num RowFootprint(const Member& m) { return LuaMax(1, std::floor(m.footprint + DetMath::HALF)); }

Num RowStep(std::span<const StepPoint> t, Num f) {
	if (f <= t[0].footprint) return t[0].step;
	for (size_t i = 1; i < t.size(); ++i) {
		const StepPoint& a = t[i - 1];
		const StepPoint& b = t[i];
		if (f <= b.footprint) return a.step + (b.step - a.step) * (f - a.footprint) / (b.footprint - a.footprint);
	}
	return t[t.size() - 1].step;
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
		const Num across = LuaMax(1, LuaCeil(f * F.separation / step - CEIL_EPS));
		for (size_t i = 0; i < members.size(); ++i) area = area + across * across;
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
		const std::vector<NavalBlockRow>& t = (kind == Kind::Compact) ? F.navalB : F.navalA;
		for (const NavalBlockRow& row: t)
			if (row.seaUpTo < 0 || area <= (subs ? row.subUpTo : row.seaUpTo)) { out.width = subs ? row.subWidth : row.shipWidth; break; }
		out.gap = step * (1 + F.navalLineBreak);
	}
	return true;
}

// the ranks behind the front, W wide, each filled from its centre outwards (frm_layout.lua Slots, the rank loop)
void RanksBehind(const std::vector<const Member*>& behind, int32_t W, Num gap, Num slot, std::vector<Slot>& out) {
	size_t next = 0;
	int32_t r = 1;
	std::vector<int32_t> idx;
	std::vector<const Member*> row;
	while (next < behind.size()) {
		const int32_t k = std::min(W, static_cast<int32_t>(behind.size() - next));
		const Num centre = static_cast<Num>(k + 1) / TWO;
		idx.clear();
		for (int32_t i = 1; i <= k; ++i) idx.push_back(i);
		std::sort(idx.begin(), idx.end(), [centre](int32_t a, int32_t b) {
			const Num da = std::fabs(static_cast<Num>(a) - centre);
			const Num db = std::fabs(static_cast<Num>(b) - centre);
			if (da != db) return da < db;
			return a < b;
		});
		row.assign(static_cast<size_t>(k), nullptr);
		for (int32_t j = 0; j < k; ++j) row[idx[j] - 1] = behind[next++];
		Row(row, static_cast<Num>(r) * gap, slot, out);
		++r;
	}
}

Num Slots(std::vector<Member>& members, Kind kind, const LayoutValues& F, const RankWidthFn& rankWidth,
          std::vector<Slot>& out) {
	out.clear();
	const int32_t n = static_cast<int32_t>(members.size());
	Num slot = 0;
	for (const Member& m: members) slot = LuaMax(slot, m.footprint);
	slot = slot + F.spacingExtra;
	if (n == 0) return slot;
	Num rowStep = 0;
	if (RowSlots(members, F, out, rowStep)) return rowStep;   // PTH-006 v5: four land units of one size end in a row
	Block blk;
	const bool hasBlk = BlockOf(members, kind, F, blk);         // PTH-006 v7 R6, R7
	if (hasBlk) slot = blk.step;
	if (hasBlk && blk.land && blk.width > 0 && blk.step > 0) return LandBlockSlots(members, blk, F, out);   // 03-046: the land block, both kinds
	const Num gap = hasBlk ? blk.gap : (F.hasRankGap ? F.rankGap : slot);
	std::vector<const Member*> row;
	row.reserve(members.size());
	if (kind == Kind::Compact) {   // REQ FRM-003 v1 R2
		const int32_t w = (hasBlk && blk.width > 0) ? blk.width : F.blockWidth;
		const int32_t rows = static_cast<int32_t>(LuaCeil(static_cast<Num>(n) / static_cast<Num>(w)));
		for (int32_t r = 0; r < rows; ++r) {
			row.clear();
			for (int32_t i = r * w; i < std::min(n, (r + 1) * w); ++i) row.push_back(&members[i]);
			Row(row, static_cast<Num>(r) * (hasBlk ? blk.gap : slot), slot, out);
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
	std::vector<const Member*> fronts, arts, supports, missiles;
	for (const Member& m: members) {
		if (m.cat == Category::Artillery) arts.push_back(&m);
		else if (m.cat == Category::Front) fronts.push_back(&m);
		else if (m.cat == Category::Missile) missiles.push_back(&m);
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
	Row(front, 0, slot, out);
	// ranks behind: centre first (artillery, missile units), then support outwards (REQ FRM-002 v2 R2, R3)
	std::vector<const Member*> behind;
	if (artCentre != nullptr) behind.push_back(artCentre);
	behind.insert(behind.end(), missiles.begin(), missiles.end());
	behind.insert(behind.end(), spare.begin(), spare.end());
	behind.insert(behind.end(), rest.begin(), rest.end());
	behind.insert(behind.end(), supports.begin(), supports.end());
	RanksBehind(behind, W, gap, slot, out);
	return slot;
}

void Assign(std::vector<Slot>& slots, std::span<const Member> members, Num x, Num z, Num rx, Num rz) {
	// categories in the order their first slot comes (the Lua's cats list)
	std::vector<Category> cats;
	for (const Slot& s: slots)
		if (std::find(cats.begin(), cats.end(), s.cat) == cats.end()) cats.push_back(s.cat);
	struct Unit {
		Num a;
		UnitId id;
	};
	std::vector<Unit> us;
	std::vector<Slot*> ss;
	for (const Category c: cats) {
		us.clear();
		ss.clear();
		for (const Member& m: members)
			if (m.cat == c) us.push_back({(m.x - x) * rx + (m.z - z) * rz, m.id});
		for (Slot& s: slots)
			if (s.cat == c) ss.push_back(&s);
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
		for (size_t k = 0; k < ss.size() && k < us.size(); ++k) ss[k]->id = us[k].id;
	}
}

void MakePlan(std::span<const Member> members, const PlanOrder& o, const LayoutValues& F, const RankWidthFn& rankWidth,
              Plan& out) {
	Num fx = 0, fz = 1;
	Facing(o.fx, o.fz, fx, fz);
	const Num rx = fz, rz = -fx;   // across, to the right of the facing
	const Kind kind = KindOf(o.kind);
	std::vector<Member> list;
	list.reserve(members.size());
	for (const Member& m: members) {
		bool seen = false;
		for (const Member& l: list) seen = seen || l.id == m.id;
		if (seen) continue;
		Member c = m;
		c.cat = CategoryOf(m);
		list.push_back(c);
	}
	std::sort(list.begin(), list.end(), ById);
	out.slots.clear();
	out.slot = Slots(list, kind, F, rankWidth, out.slots);
	Assign(out.slots, list, o.x, o.z, rx, rz);
	for (Slot& s: out.slots) {
		s.x = o.x + (rx * s.across - fx * s.behind) * o.mu;
		s.z = o.z + (rz * s.across - fz * s.behind) * o.mu;
		s.front = s.behind == 0;
	}
	std::sort(out.slots.begin(), out.slots.end(), [](const Slot& a, const Slot& b) { return a.id < b.id; });
	out.kind = kind;
	out.fx = fx;
	out.fz = fz;
	out.rx = rx;
	out.rz = rz;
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
	return k;
}

} // namespace KT1::Core::Formations
