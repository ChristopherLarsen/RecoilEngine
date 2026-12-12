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
	if (land) {
		if (!F.hasLand || F.landSteps.empty()) return false;
		step = RowStep(F.landSteps, f);
	} else {
		if (!F.hasNaval) return false;
		step = LuaMax(F.navalStepFraction * f, f + F.navalStepAbsolute);
	}
	const Num across = LuaMax(1, LuaCeil(f * F.separation / step - CEIL_EPS));
	Num area = 0;
	for (size_t i = 0; i < members.size(); ++i) area = area + across * across;
	out = {};
	out.step = step;
	out.gap = step;
	if (land) {
		const std::vector<LandBlockRow>& t = (kind == Kind::Compact) ? F.landB : F.landA;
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
	if (ChevronSlots(members, kind, F, slot, out)) return slot;   // FRM-001 v10: an all-fly group flies in chevrons
	Block blk;
	const bool hasBlk = BlockOf(members, kind, F, blk);         // PTH-006 v7 R6, R7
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
