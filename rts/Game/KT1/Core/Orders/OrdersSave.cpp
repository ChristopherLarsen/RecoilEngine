/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: what a saved game keeps of system Orders (OrdersSave.h). No engine include.

#include "Game/KT1/Core/Orders/OrdersSave.h"

#include <cstring>

namespace KT1::Core::Orders {

namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t MOST = 1u << 22;    // DESIGN: far above any list Orders keeps (units, defs, records)
constexpr size_t ID_BYTES = 4;       // DESIGN: an I32 or U32
constexpr size_t GIVEN_BYTES = 5;    // DESIGN: GivenWork as written below
constexpr size_t GOAL_BYTES = 20;    // DESIGN: GoalCellRecord as written below
constexpr size_t ARRIVAL_BYTES = 8;  // DESIGN: FerryArrival as written below
constexpr size_t VIA_BYTES = 4;      // DESIGN: one route-point coordinate
constexpr size_t FAILURE_BYTES = 9;  // DESIGN: Failure as written below
constexpr size_t RIDER_BYTES = 13;   // DESIGN: RiderOrders with no order, as written below
constexpr size_t SPOT_BYTES = 20;    // DESIGN: a FerrySpot, as written below
constexpr size_t MOVE_BYTES = 20;    // DESIGN: a FerryMove with no leg, as written below
constexpr size_t LEG_BYTES = 8;      // DESIGN: a FerryLeg, as written below
constexpr size_t HELD_BYTES = 12;    // DESIGN: a transport, a FerryHeld, as written below
constexpr size_t WIDE_BYTES = 49;    // DESIGN: a WideAreas::Area of no square, as written below
constexpr size_t LATER_BYTES = 9;    // DESIGN: LaterOrder with no parameter, as written below
constexpr size_t DEF_BYTES = 68;     // DESIGN: DefFacts as written below
constexpr size_t HAND_BYTES = 17;    // DESIGN: TransportHand as written below
constexpr size_t RING_BYTES = 17;    // DESIGN: RingEntry as written below
constexpr size_t LINK_BYTES = 8;     // DESIGN: LinkedOrder as written below
constexpr size_t LINKED_BYTES = 5;   // DESIGN: an empty LinkedCommand (its flag and its count)

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
// a count read back: false (the chunk is refused) past `most` or past what is left
bool GetCount(Reader& r, size_t& n, size_t most, size_t each) {
	n = r.U32();
	return r.Ok() && n <= most && r.Fits(n, each);
}

// an enum stored as a byte: false when past its last value
template<typename E> bool GetEnum(Reader& r, E& out, E last) {
	const uint8_t v = r.U8();
	if (v > static_cast<uint8_t>(last)) return false;
	out = static_cast<E>(v);
	return true;
}
template<typename E> void PutEnum(Writer& w, E v) { w.U8(static_cast<uint8_t>(v)); }

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool InUnits(int32_t id, size_t maxUnits) { return id >= 0 && static_cast<size_t>(id) < maxUnits; }

// ---- per-unit records -----------------------------------------------------------------------------------------------

void Put(Writer& w, const OwnStep& o) { w.U32(o.tag); PutEnum(w, o.kind); w.I32(o.target); }
bool Get(Reader& r, OwnStep& o) {
	o.tag = r.U32();
	if (!GetEnum(r, o.kind, OwnKind::Follow)) return false;
	o.target = r.I32();
	return r.Ok();
}

void Put(Writer& w, const std::vector<GivenWork>& v) {
	PutCount(w, v.size());
	for (const GivenWork& g : v) { PutEnum(w, g.kind); w.F32(g.target); }
}
bool Get(Reader& r, std::vector<GivenWork>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, GIVEN_BYTES)) return false;
	v.assign(n, {});
	for (GivenWork& g : v) {
		if (!GetEnum(r, g.kind, CommandKind::Pickup)) return false;
		g.target = r.F32();
	}
	return r.Ok();
}

void Put(Writer& w, const PatrolPicks& p) {
	w.Bool(p.set); w.F32(p.legX); w.F32(p.legZ); w.U32(p.fightTag); w.F32(p.fromX); w.F32(p.fromZ);
	PutCount(w, p.features.size());
	for (const int32_t f : p.features) w.I32(f);
}
bool Get(Reader& r, PatrolPicks& p) {
	p.set = r.Bool(); p.legX = r.F32(); p.legZ = r.F32(); p.fightTag = r.U32(); p.fromX = r.F32(); p.fromZ = r.F32();
	size_t n = 0;
	if (!GetCount(r, n, MOST, ID_BYTES)) return false;
	p.features.assign(n, 0);
	for (int32_t& f : p.features) f = r.I32();
	return r.Ok();
}

void Put(Writer& w, const PatrolPending& p) { w.Bool(p.active); PutEnum(w, p.kind); PutEnum(w, p.own); w.I32(p.param); }
bool Get(Reader& r, PatrolPending& p) {
	p.active = r.Bool();
	if (!GetEnum(r, p.kind, CommandKind::Pickup) || !GetEnum(r, p.own, OwnKind::Follow)) return false;
	p.param = r.I32();
	return r.Ok();
}

void Put(Writer& w, const ReachStall& s) {
	w.Bool(s.active); PutEnum(w, s.kind); w.F32(s.target); w.F32(s.best); w.I32(s.since); w.I32(s.tries); w.I32(s.tried);
	for (const auto& spot : s.spots) { w.F32(spot[0]); w.F32(spot[1]); }
	w.Bool(s.walked); w.I32(s.walkFrom); w.F32(s.walkFor);
}
bool Get(Reader& r, ReachStall& s) {
	s.active = r.Bool();
	if (!GetEnum(r, s.kind, CommandKind::Pickup)) return false;
	s.target = r.F32(); s.best = r.F32(); s.since = r.I32(); s.tries = r.I32(); s.tried = r.I32();
	for (auto& spot : s.spots) { spot[0] = r.F32(); spot[1] = r.F32(); }
	s.walked = r.Bool(); s.walkFrom = r.I32(); s.walkFor = r.F32();
	return r.Ok() && s.tried >= 0 && s.tried <= static_cast<int32_t>(REACH_TRIED);
}

void Put(Writer& w, const ReachWalk& k) {
	w.Bool(k.active); w.I32(k.count);
	for (const uint32_t t : k.tags) w.U32(t);
}
bool Get(Reader& r, ReachWalk& k) {
	k.active = r.Bool(); k.count = r.I32();
	for (uint32_t& t : k.tags) t = r.U32();
	return r.Ok() && k.count >= 0 && k.count <= static_cast<int32_t>(WALK_ORDERS);
}

void Put(Writer& w, const MoveTrack& m) {
	w.Bool(m.active); w.U32(m.tag); w.F32(m.gx); w.F32(m.gz); w.I32(m.start);
	w.Bool(m.hasStartPos); w.F32(m.sx); w.F32(m.sz);
	w.Bool(m.hasBest); w.F32(m.best); w.I32(m.bestAt); w.I32(m.still); w.I32(m.nextReach); w.I32(m.reachAt);
	PutEnum(w, m.lastReach); w.F32(m.rx); w.F32(m.rz);
	w.Bool(m.unreach); w.Bool(m.skipped); w.Bool(m.failOnEnd);
	w.Bool(m.hasAim); w.F32(m.aimX); w.F32(m.aimZ); w.I32(m.tries);
	w.Bool(m.hasAnchor); w.F32(m.ax); w.F32(m.az); w.I32(m.axAt);
}
bool Get(Reader& r, MoveTrack& m) {
	m.active = r.Bool(); m.tag = r.U32(); m.gx = r.F32(); m.gz = r.F32(); m.start = r.I32();
	m.hasStartPos = r.Bool(); m.sx = r.F32(); m.sz = r.F32();
	m.hasBest = r.Bool(); m.best = r.F32(); m.bestAt = r.I32(); m.still = r.I32(); m.nextReach = r.I32(); m.reachAt = r.I32();
	if (!GetEnum(r, m.lastReach, Reach::Unreachable)) return false;
	m.rx = r.F32(); m.rz = r.F32();
	m.unreach = r.Bool(); m.skipped = r.Bool(); m.failOnEnd = r.Bool();
	m.hasAim = r.Bool(); m.aimX = r.F32(); m.aimZ = r.F32(); m.tries = r.I32();
	m.hasAnchor = r.Bool(); m.ax = r.F32(); m.az = r.F32(); m.axAt = r.I32();
	return r.Ok();
}

void Put(Writer& w, const StopPoint& p) { w.Bool(p.set); w.F32(p.x); w.F32(p.z); }
void Get(Reader& r, StopPoint& p) { p.set = r.Bool(); p.x = r.F32(); p.z = r.F32(); }

void Put(Writer& w, const WaypointDue& d) { w.Bool(d.active); w.F32(d.x); w.F32(d.y); w.F32(d.z); }
void Get(Reader& r, WaypointDue& d) { d.active = r.Bool(); d.x = r.F32(); d.y = r.F32(); d.z = r.F32(); }

void Put(Writer& w, const WaypointStep& s) {
	w.Bool(s.active); w.F32(s.x); w.F32(s.z); w.I32(s.since); w.Bool(s.hasBest); w.F32(s.best); w.I32(s.bestAt); w.I32(s.still);
}
void Get(Reader& r, WaypointStep& s) {
	s.active = r.Bool(); s.x = r.F32(); s.z = r.F32(); s.since = r.I32(); s.hasBest = r.Bool(); s.best = r.F32();
	s.bestAt = r.I32(); s.still = r.I32();
}

void Put(Writer& w, const std::vector<GoalCellRecord>& v) {
	PutCount(w, v.size());
	for (const GoalCellRecord& g : v) { w.F32(g.restX); w.F32(g.restZ); w.F32(g.x); w.F32(g.y); w.F32(g.z); }
}
bool Get(Reader& r, std::vector<GoalCellRecord>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, GOAL_BYTES)) return false;
	v.assign(n, {});
	for (GoalCellRecord& g : v) { g.restX = r.F32(); g.restZ = r.F32(); g.x = r.F32(); g.y = r.F32(); g.z = r.F32(); }
	return r.Ok();
}

void Put(Writer& w, const OrderClock& c) { PutEnum(w, c.kind); w.I32(c.given); w.Bool(c.pickup); }
bool Get(Reader& r, OrderClock& c) {
	if (!GetEnum(r, c.kind, ClockKind::Unload)) return false;
	c.given = r.I32(); c.pickup = r.Bool();
	return r.Ok();
}

void Put(Writer& w, const GateClock& g) {
	w.Bool(g.active); w.I32(g.cargo); w.I32(g.start); w.I32(g.last); w.Bool(g.fromOrder); w.Bool(g.hasInterval);
	w.F32(g.intervalS); w.I32(g.setDown);
}
void Get(Reader& r, GateClock& g) {
	g.active = r.Bool(); g.cargo = r.I32(); g.start = r.I32(); g.last = r.I32(); g.fromOrder = r.Bool(); g.hasInterval = r.Bool();
	g.intervalS = r.F32(); g.setDown = r.I32();
}

void Put(Writer& w, const HoldClock& h) { w.Bool(h.active); w.I32(h.since); w.I32(h.last); }
void Get(Reader& r, HoldClock& h) { h.active = r.Bool(); h.since = r.I32(); h.last = r.I32(); }

void Put(Writer& w, const std::vector<UnitId>& v) {
	PutCount(w, v.size());
	for (const UnitId u : v) w.I32(u);
}
bool Get(Reader& r, std::vector<UnitId>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, ID_BYTES)) return false;
	v.assign(n, NO_UNIT);
	for (UnitId& u : v) u = r.I32();
	return r.Ok();
}

void Put(Writer& w, const FerryRoute& f) {
	w.Bool(f.active); w.I32(f.marker); w.F32(f.ex); w.F32(f.ey); w.F32(f.ez);
	PutCount(w, f.via.size());
	for (const float v : f.via) w.F32(v);
	PutCount(w, f.arrived.size());
	for (const FerryArrival& a : f.arrived) { w.I32(a.unit); w.I32(a.step); }
	Put(w, f.waiting);
	Put(w, f.trip);
	w.Bool(f.onTrip); w.I32(f.lastArrival); w.I32(f.leftAt);
	Put(w, f.riders); w.I32(f.loaded); w.I32(f.lastLoad); w.Bool(f.helper);
}
bool Get(Reader& r, FerryRoute& f) {
	f.active = r.Bool(); f.marker = r.I32(); f.ex = r.F32(); f.ey = r.F32(); f.ez = r.F32();
	size_t n = 0;
	if (!GetCount(r, n, MOST, VIA_BYTES)) return false;
	f.via.assign(n, 0.0f);
	for (float& v : f.via) v = r.F32();
	if (!GetCount(r, n, MOST, ARRIVAL_BYTES)) return false;
	f.arrived.assign(n, {});
	for (FerryArrival& a : f.arrived) { a.unit = r.I32(); a.step = r.I32(); }
	if (!Get(r, f.waiting) || !Get(r, f.trip)) return false;
	f.onTrip = r.Bool(); f.lastArrival = r.I32(); f.leftAt = r.I32();
	if (!Get(r, f.riders)) return false;
	f.loaded = r.I32(); f.lastLoad = r.I32(); f.helper = r.Bool();
	return r.Ok();
}

// every column of one slot, in the order State declares them
void PutUnit(Writer& w, const State& s, DenseIndex::Slot i) {
	w.I32(s.defId[i]);
	w.U8(s.frontClass[i]); w.I32(s.nextCheck[i]); Put(w, s.own[i]); w.I32(s.stripped[i]);
	w.I32(s.guardRepair[i]); w.I32(s.guardShield[i]);
	w.Bool(s.guardWork[i].seen); w.U32(s.guardWork[i].tag); w.Bool(s.guardWork[i].ends);
	w.Bool(s.guardWork[i].anchored); w.F32(s.guardWork[i].ax); w.F32(s.guardWork[i].az);
	Put(w, s.given[i]); Put(w, s.stall[i]); Put(w, s.picks[i]); Put(w, s.pending[i]); Put(w, s.walk[i]);
	Put(w, s.move[i]); w.I32(s.fresh[i]); Put(w, s.stop[i]); w.I32(s.failedAt[i]);
	Put(w, s.waypointDue[i]); Put(w, s.waypointStep[i]); Put(w, s.goalCells[i]);
	w.U8(s.fireState[i]); w.I32(s.selfDestruct[i]); w.I32(s.livingReclaim[i]);
	Put(w, s.orderClock[i]); Put(w, s.loading[i]); Put(w, s.unloading[i]); Put(w, s.dropHold[i]); Put(w, s.reverseHold[i]);
	Put(w, s.loadOrder[i]); Put(w, s.ferry[i]);
}
bool GetUnit(Reader& r, State& s, DenseIndex::Slot i) {
	s.defId[i] = r.I32();
	s.frontClass[i] = r.U8();
	if (s.frontClass[i] > static_cast<uint8_t>(FrontClass::EngineWork)) return false;
	s.nextCheck[i] = r.I32();
	if (!Get(r, s.own[i])) return false;
	s.stripped[i] = r.I32();
	s.guardRepair[i] = r.I32(); s.guardShield[i] = r.I32();
	s.guardWork[i].seen = r.Bool(); s.guardWork[i].tag = r.U32(); s.guardWork[i].ends = r.Bool();
	s.guardWork[i].anchored = r.Bool(); s.guardWork[i].ax = r.F32(); s.guardWork[i].az = r.F32();
	if (!Get(r, s.given[i]) || !Get(r, s.stall[i]) || !Get(r, s.picks[i]) || !Get(r, s.pending[i]) || !Get(r, s.walk[i]) || !Get(r, s.move[i])) return false;
	s.fresh[i] = r.I32(); Get(r, s.stop[i]); s.failedAt[i] = r.I32();
	Get(r, s.waypointDue[i]); Get(r, s.waypointStep[i]);
	if (!Get(r, s.goalCells[i])) return false;
	s.fireState[i] = r.U8();
	if (s.fireState[i] >= static_cast<uint8_t>(FireState::Count)) return false;
	s.selfDestruct[i] = r.I32(); s.livingReclaim[i] = r.I32();
	if (!Get(r, s.orderClock[i])) return false;
	Get(r, s.loading[i]); Get(r, s.unloading[i]); Get(r, s.dropHold[i]); Get(r, s.reverseHold[i]);
	return Get(r, s.loadOrder[i]) && Get(r, s.ferry[i]) && r.Ok();
}

// ---- lists and facts ------------------------------------------------------------------------------------------------

void Put(Writer& w, const SortedIdList& list) {
	PutCount(w, static_cast<size_t>(list.Size()));
	for (const SortedIdList::Id id : list) w.I32(id);
}
bool Get(Reader& r, SortedIdList& list, size_t maxUnits) {
	size_t n = 0;
	if (!GetCount(r, n, maxUnits, ID_BYTES)) return false;
	list.Clear();
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !InUnits(id, maxUnits) || !list.Insert(id)) return false;   // a repeated id is refused
	}
	return true;
}

void Put(Writer& w, const DefFacts& d) {
	w.F32(d.reach); w.F32(d.escortHalt); w.F32(d.amoveStrip); w.F32(d.primaryRange); w.F32(d.vision); w.F32(d.buildReach); w.F32(d.speed); w.F32(d.halfX);
	w.F32(d.halfZ); w.F32(d.waypointAdvance); w.F32(d.scanPeriodS); w.F32(d.landShortGap); w.F32(d.cargoShortGap);
	w.I32(d.tier); w.I32(d.transportRow); w.U32(d.accepts); w.U32(d.specAccepts); w.U32(d.flags);
}
void Get(Reader& r, DefFacts& d) {
	d.reach = r.F32(); d.escortHalt = r.F32(); d.amoveStrip = r.F32(); d.primaryRange = r.F32(); d.vision = r.F32(); d.buildReach = r.F32(); d.speed = r.F32();
	d.halfX = r.F32(); d.halfZ = r.F32(); d.waypointAdvance = r.F32(); d.scanPeriodS = r.F32(); d.landShortGap = r.F32();
	d.cargoShortGap = r.F32(); d.tier = r.I32(); d.transportRow = r.I32(); d.accepts = r.U32(); d.specAccepts = r.U32();
	d.flags = r.U32();
}

// the seven ascending lists, in the order State declares them
SortedIdList State::* const LISTS[] = {
	&State::moveUnits, &State::freshUnits, &State::shieldUnits, &State::waypointUnits, &State::selfDestructUnits,
	&State::reclaimUnits, &State::ferryUnits};

} // namespace

// ---- grids and the turn list ----------------------------------------------------------------------------------------

void ChangeGrid::Save(Writer& w) const {
	w.F32(cell); w.I32(first); w.I32(wide); w.I32(deep);
	size_t set = 0;
	for (const Step t : cells) set += (t != NO_STEP) ? 1 : 0;
	PutCount(w, set);
	for (size_t i = 0; i < cells.size(); ++i) {
		if (cells[i] == NO_STEP) continue;
		w.U32(static_cast<uint32_t>(i));
		w.I32(cells[i]);
	}
}

bool ChangeGrid::Load(Reader& r) {
	const float c = r.F32();
	const int32_t f = r.I32(), x = r.I32(), z = r.I32();
	if (!r.Ok() || !SameBits(c, cell) || f != first || x != wide || z != deep) return false;   // another map or cell size
	size_t n = 0;
	if (!GetCount(r, n, cells.size(), 2 * ID_BYTES)) return false;   // DESIGN: an entry is 2 ids (cell key, unit)
	cells.assign(cells.size(), NO_STEP);
	size_t next = 0;   // the indices ascend
	for (size_t k = 0; k < n; ++k) {
		const uint32_t i = r.U32();
		const Step t = r.I32();
		if (!r.Ok() || i < next || i >= cells.size() || t == NO_STEP) return false;
		cells[i] = t;
		next = static_cast<size_t>(i) + 1;
	}
	return true;
}

void StructureGrid::Save(Writer& w) const {
	w.F32(cell); w.I32(wide); w.I32(deep); PutCount(w, cellOf.size());
	size_t used = 0;
	for (const std::vector<UnitId>& in : cells) used += in.empty() ? 0 : 1;
	PutCount(w, used);
	for (size_t i = 0; i < cells.size(); ++i) {
		if (cells[i].empty()) continue;
		w.U32(static_cast<uint32_t>(i));
		Put(w, cells[i]);
	}
}

bool StructureGrid::Load(Reader& r) {
	const float c = r.F32();
	const int32_t x = r.I32(), z = r.I32();
	const uint32_t units = r.U32();
	if (!r.Ok() || !SameBits(c, cell) || x != wide || z != deep || units != cellOf.size()) return false;
	size_t n = 0;
	if (!GetCount(r, n, cells.size(), 2 * ID_BYTES)) return false;   // DESIGN: an entry is 2 ids (cell key, unit)
	for (std::vector<UnitId>& in : cells) in.clear();
	cellOf.assign(cellOf.size(), -1);   // DESIGN: -1, not in the grid
	size_t next = 0;
	for (size_t k = 0; k < n; ++k) {
		const uint32_t i = r.U32();
		if (!r.Ok() || i < next || i >= cells.size() || !Get(r, cells[i]) || cells[i].empty()) return false;
		for (const UnitId u : cells[i]) {
			if (!InUnits(u, cellOf.size()) || cellOf[u] >= 0) return false;   // out of range, or in two cells
			cellOf[u] = static_cast<int32_t>(i);
		}
		next = static_cast<size_t>(i) + 1;
	}
	return true;
}

void TurnList::Save(Writer& w) const {
	PutCount(w, at.size());
	Put(w, list);
}

bool TurnList::Load(Reader& r) {
	if (r.U32() != at.size() || !r.Ok() || !list.empty()) return false;   // another unit limit, or not a fresh list
	size_t n = 0;
	if (!GetCount(r, n, at.size(), ID_BYTES)) return false;
	for (size_t i = 0; i < n; ++i) {
		if (!Add(r.I32()) || !r.Ok()) return false;   // out of range or repeated
	}
	return true;
}

// ---- State ----------------------------------------------------------------------------------------------------------

void SaveState(const State& s, Writer& w) {
	const DenseIndex& index = s.units.index;
	PutCount(w, static_cast<size_t>(index.Capacity()));
	PutCount(w, static_cast<size_t>(index.Size()));
	for (DenseIndex::Slot i = 0; i < index.Size(); ++i) {   // slot order: a load gives each unit its old slot
		w.I32(index.IdOf(i));
		PutUnit(w, s, i);
	}
	s.turn.Save(w);
	for (SortedIdList State::* list : LISTS) Put(w, s.*list);
	s.changes.Save(w);
	s.structures.Save(w);
	PutCount(w, s.defs.size());
	for (const DefFacts& d : s.defs) Put(w, d);
	w.Bool(s.settingFire); w.Bool(s.givingFerryOrder); w.I32(s.fillSquaresUsed); w.I32(s.routeEngine);
	PutCount(w, s.failures.size());
	for (const Failure& f : s.failures) { w.I32(f.unit); w.I32(f.step); PutEnum(w, f.why); }
	PutCount(w, s.riderOrders.size());
	for (const RiderOrders& k : s.riderOrders) {
		w.I32(k.unit); w.I32(k.transport); w.Bool(k.down);
		PutCount(w, k.orders.size());
		for (const LaterOrder& o : k.orders) {
			w.I32(o.command); w.U8(o.options);
			PutCount(w, o.params.size());
			for (const float v : o.params) w.F32(v);
		}
	}
	w.I32(s.refillTurn);
	w.I32(s.lastArea);
	PutCount(w, s.areas.size());
	for (const ClosedArea& a : s.areas) {
		w.I32(a.id);
		PutCount(w, a.cells.size());
		for (const int32_t c : a.cells) w.I32(c);
	}
	for (DenseIndex::Slot i = 0; i < index.Size(); ++i) {
		const MoveTrack& m = s.move[i];
		w.I32(m.area); w.U8(m.shape); w.Bool(m.offGrid); w.Bool(m.pocket);
	}
	w.I32(s.fillTurn);
	PutCount(w, s.ferrySpots.size());
	for (const FerrySpot& k : s.ferrySpots) { w.I32(k.unit); w.I32(k.marker); w.F32(k.x); w.F32(k.y); w.F32(k.z); }
	std::vector<UnitId> single;
	for (const UnitId t : s.ferryUnits.Ids())
		if (const DenseIndex::Slot i = s.SlotOf(t); i != DenseIndex::NONE && s.ferry[i].single) single.push_back(t);
	Put(w, single);
	PutCount(w, s.ferryMoves.size());
	for (const FerryMove& k : s.ferryMoves) {
		w.I32(k.marker); w.F32(k.x); w.F32(k.y); w.F32(k.z);
		PutCount(w, k.legs.size());
		for (const FerryLeg& l : k.legs) { w.I32(l.transport); w.I32(l.leg); }
	}
	size_t held = 0;
	for (const UnitId t : s.ferryUnits.Ids())
		if (const DenseIndex::Slot i = s.SlotOf(t); i != DenseIndex::NONE) held += s.ferry[i].held.size();
	PutCount(w, held);
	for (const UnitId t : s.ferryUnits.Ids())
		if (const DenseIndex::Slot i = s.SlotOf(t); i != DenseIndex::NONE)
			for (const FerryHeld& h : s.ferry[i].held) { w.I32(t); w.I32(h.unit); w.I32(h.load); }
	PutCount(w, s.wide.areas.size());
	for (const Move::WideAreas::Area& a : s.wide.areas) {
		w.I32(a.key.moveClass); w.I32(a.key.spanX); w.I32(a.key.spanZ); w.F32(a.key.marginX); w.F32(a.key.marginZ); w.Bool(a.key.bounded);
		w.I32(a.since); w.I32(a.x0); w.I32(a.z0); w.I32(a.w); w.I32(a.h);
		PutCount(w, a.cells.size());
		for (const int32_t c : a.cells) w.I32(c);
		for (const uint32_t bits : a.in) w.U32(bits);
	}
}

bool LoadState(State& s, Reader& r, uint32_t version) {
	if (version < MIN_SAVE_VERSION || version > SAVE_VERSION) return false;
	DenseIndex& index = s.units.index;
	const size_t maxUnits = static_cast<size_t>(index.Capacity());
	if (r.U32() != maxUnits || !r.Ok() || index.Size() != 0 || s.turn.Size() != 0) return false;   // not a fresh Init
	size_t n = 0;
	if (!GetCount(r, n, maxUnits, ID_BYTES)) return false;
	for (size_t k = 0; k < n; ++k) {
		const int32_t id = r.I32();
		const DenseIndex::Slot slot = r.Ok() ? s.units.AddUnit(id) : DenseIndex::NONE;
		// out of range (NONE) or repeated (its first slot): refused
		if (slot != static_cast<DenseIndex::Slot>(k) || !GetUnit(r, s, slot)) return false;
		if (version < 12) s.waypointStep[slot].still = NO_STEP;   // it was a count of calls at rest; bestAt goes on
	}
	if (!s.turn.Load(r)) return false;
	for (SortedIdList State::* list : LISTS) {
		if (!Get(r, s.*list, maxUnits)) return false;
	}
	if (!s.changes.Load(r) || !s.structures.Load(r)) return false;
	if (!GetCount(r, n, MOST, DEF_BYTES) || n != s.defs.size()) return false;   // another def count
	for (DefFacts& d : s.defs) Get(r, d);
	s.settingFire = r.Bool(); s.givingFerryOrder = r.Bool(); s.fillSquaresUsed = r.I32();
	const int32_t route = r.I32();
	if (!r.Ok() || route < -1 || route > 1) return false;   // DESIGN: -1 not known, 0 no, 1 yes
	s.routeEngine = static_cast<int8_t>(route);
	if (!GetCount(r, n, MOST, FAILURE_BYTES)) return false;
	s.failures.assign(n, {});
	for (Failure& f : s.failures) {
		f.unit = r.I32(); f.step = r.I32();
		if (!GetEnum(r, f.why, FailReason::NoProgress)) return false;
	}
	if (!GetCount(r, n, maxUnits, RIDER_BYTES)) return false;
	s.riderOrders.assign(n, {});
	for (RiderOrders& k : s.riderOrders) {
		k.unit = r.I32(); k.transport = r.I32(); k.down = r.Bool();
		if (!InUnits(k.unit, maxUnits) || !InUnits(k.transport, maxUnits)) return false;
		if (!GetCount(r, n, MOST, LATER_BYTES)) return false;
		k.orders.assign(n, {});
		for (LaterOrder& o : k.orders) {
			o.command = r.I32(); o.options = r.U8();
			if (!GetCount(r, n, MOST, sizeof(float))) return false;
			o.params.assign(n, 0.0f);
			for (float& v : o.params) v = r.F32();
		}
	}
	s.refillTurn = (version >= 13) ? r.I32() : NO_STEP;
	if (version >= 13) {                                       // before: every area unknown, so each next refill is run
		s.lastArea = r.I32();
		if (!GetCount(r, n, MOST, 2 * ID_BYTES)) return false;   // DESIGN: an area is at least an id and a count
		s.areas.assign(n, {});
		for (ClosedArea& a : s.areas) {
			a.id = r.I32();
			if (!GetCount(r, n, MOST, ID_BYTES)) return false;
			a.cells.assign(n, 0);
			for (int32_t& c : a.cells) c = r.I32();
		}
		for (DenseIndex::Slot i = 0; i < index.Size(); ++i) {
			MoveTrack& m = s.move[i];
			m.area = r.I32(); m.shape = r.U8(); m.offGrid = r.Bool(); m.pocket = r.Bool();
		}
	}
	s.fillTurn = (version >= 14) ? r.I32() : NO_STEP;
	if (version >= 15) {                                       // before: no beacon was ever dragged
		if (!GetCount(r, n, maxUnits, SPOT_BYTES)) return false;
		s.ferrySpots.assign(n, {});
		for (FerrySpot& k : s.ferrySpots) {
			k.unit = r.I32(); k.marker = r.I32(); k.x = r.F32(); k.y = r.F32(); k.z = r.F32();
			if (!InUnits(k.unit, maxUnits) || !InUnits(k.marker, maxUnits)) return false;
		}
	}
	if (version >= 16) {                                       // before: every route had an end of its own, and no beacon waited to move
		std::vector<UnitId> single;
		if (!Get(r, single)) return false;
		for (const UnitId t : single) {
			const DenseIndex::Slot i = InUnits(t, maxUnits) ? s.SlotOf(t) : DenseIndex::NONE;
			if (i == DenseIndex::NONE || !s.ferry[i].active) return false;
			s.ferry[i].single = true;
		}
		if (!GetCount(r, n, maxUnits, MOVE_BYTES)) return false;
		s.ferryMoves.assign(n, {});
		for (FerryMove& k : s.ferryMoves) {
			k.marker = r.I32(); k.x = r.F32(); k.y = r.F32(); k.z = r.F32();
			if (!InUnits(k.marker, maxUnits) || !GetCount(r, n, maxUnits, LEG_BYTES)) return false;
			k.legs.assign(n, {});
			for (FerryLeg& l : k.legs) { l.transport = r.I32(); l.leg = r.I32(); }
		}
	}
	if (version >= 17) {                                       // before: a load behind a ferry order was not kept
		if (!GetCount(r, n, maxUnits, HELD_BYTES)) return false;
		for (size_t k = 0; k < n; ++k) {
			const int32_t t = r.I32();
			FerryHeld h;
			h.unit = r.I32();
			h.load = r.I32();
			const DenseIndex::Slot i = InUnits(t, maxUnits) ? s.SlotOf(t) : DenseIndex::NONE;
			if (i == DenseIndex::NONE || !s.ferry[i].active || !InUnits(h.unit, maxUnits)) return false;
			s.ferry[i].held.push_back(h);
		}
	}
	if (version >= 18) {                                       // before: no ground is known to be wide open, so each next fill is run
		if (!GetCount(r, n, Move::WideAreas::MOST, WIDE_BYTES)) return false;
		s.wide.areas.assign(n, {});
		for (Move::WideAreas::Area& a : s.wide.areas) {
			a.key.moveClass = r.I32(); a.key.spanX = r.I32(); a.key.spanZ = r.I32(); a.key.marginX = r.F32(); a.key.marginZ = r.F32(); a.key.bounded = r.Bool();
			a.since = r.I32(); a.x0 = r.I32(); a.z0 = r.I32(); a.w = r.I32(); a.h = r.I32();
			if (!GetCount(r, n, MOST, ID_BYTES)) return false;
			a.cells.assign(n, 0);
			for (int32_t& c : a.cells) c = r.I32();
			constexpr int32_t SIDE = 1 << 16;                  // DESIGN: squares along a map's side, more than any map has
			if (!r.Ok() || a.w < 1 || a.h < 1 || a.w > SIDE || a.h > SIDE) return false;
			const size_t words = Move::WideAreas::Area::Words(a.w, a.h);
			if (!r.Fits(words, sizeof(uint32_t))) return false;
			a.in.assign(words, 0);
			for (uint32_t& bits : a.in) bits = r.U32();
		}
	}
	s.turnThisStep.clear();
	s.issued.clear();
	s.fallbacks.clear();
	return r.Ok();
}

// ---- the rule's part ------------------------------------------------------------------------------------------------

void SaveRule(const RuleSave& k, Writer& w) {
	w.Bool(k.hasHanded);
	const HandedSave& h = k.handed;
	w.F32(h.guardCheckS); w.F32(h.patrolCheckS); w.F32(h.fightCheckS); w.F32(h.repairThreshold); w.F32(h.arrivalMu);
	w.F32(h.selfDestructS); w.Bool(h.stepAll); w.F32(h.massGate); w.F32(h.energyGate); w.F32(h.pursuitMu);
	PutCount(w, k.accepts.size());
	for (const std::string& a : k.accepts) w.Str(a);
	PutCount(w, k.advance.size());
	for (const float a : k.advance) w.F32(a);
	PutCount(w, k.transport.size());
	for (const TransportHand& t : k.transport) {
		w.Bool(t.handed); w.F32(t.times.loadS); w.F32(t.times.unloadS); w.F32(t.times.dropAccuracy); w.F32(t.times.intervalS);
	}
	PutCount(w, k.rings.size());
	for (const RingEntry& e : k.rings) { w.I32(e.unit); w.I32(e.ring.guarded); w.F32(e.ring.dx); w.F32(e.ring.dz); w.Bool(e.ring.settled); }
	w.Bool(k.taken); w.Bool(k.paramsStale);
	w.F32(k.guardCheckS); w.F32(k.patrolCheckS); w.F32(k.fightCheckS); w.F32(k.guardRadius); w.F32(k.repairThreshold); w.F32(k.massGate); w.F32(k.energyGate);
	const TrackValuesSave& t = k.track;
	w.F32(t.arrivalMu); w.F32(t.giveUpS);
	w.Bool(t.schedule); w.Bool(t.skipFarOrderFill); w.Bool(t.skipFarRefill); w.Bool(t.fillBudget); w.Bool(t.routeFollow);
	w.Bool(t.terrainDeforms);
	PutCount(w, k.coordinated.size());
	for (const LinkedGroup& g : k.coordinated) {
		PutCount(w, g.size());
		for (const LinkedCommand& c : g) {
			w.Bool(c.started);
			PutCount(w, c.orders.size());
			for (const LinkedOrder& o : c.orders) { w.I32(o.unit); w.U32(o.tag); }
		}
	}
	w.Bool(k.hasState);
}

bool LoadRule(RuleSave& k, Reader& r, int32_t defCount, int32_t maxUnits) {
	const size_t defs = static_cast<size_t>(defCount < 0 ? 0 : defCount) + 1;   // def ids 1 .. defCount, 0 unused
	const size_t units = static_cast<size_t>(maxUnits < 0 ? 0 : maxUnits);
	k = RuleSave{};
	k.hasHanded = r.Bool();
	HandedSave& h = k.handed;
	h.guardCheckS = r.F32(); h.patrolCheckS = r.F32(); h.fightCheckS = r.F32(); h.repairThreshold = r.F32();
	h.arrivalMu = r.F32(); h.selfDestructS = r.F32(); h.stepAll = r.Bool(); h.massGate = r.F32(); h.energyGate = r.F32(); h.pursuitMu = r.F32();
	size_t n = 0;
	if (!GetCount(r, n, defs, ID_BYTES)) return false;   // a string is its length and its bytes
	k.accepts.assign(n, {});
	for (std::string& a : k.accepts) a = r.Str();
	if (!GetCount(r, n, defs, ID_BYTES)) return false;
	k.advance.assign(n, 0.0f);
	for (float& a : k.advance) a = r.F32();
	if (!GetCount(r, n, defs, HAND_BYTES)) return false;
	k.transport.assign(n, {});
	for (TransportHand& t : k.transport) {
		t.handed = r.Bool(); t.times.loadS = r.F32(); t.times.unloadS = r.F32(); t.times.dropAccuracy = r.F32();
		t.times.intervalS = r.F32();
	}
	if (!GetCount(r, n, units, RING_BYTES)) return false;
	k.rings.assign(n, {});
	UnitId last = NO_UNIT;
	for (RingEntry& e : k.rings) {
		e.unit = r.I32(); e.ring.guarded = r.I32(); e.ring.dx = r.F32(); e.ring.dz = r.F32(); e.ring.settled = r.Bool();
		// ascending and in the unit range; the guarded unit a unit id or none
		if (!r.Ok() || !InUnits(e.unit, units) || e.unit <= last) return false;
		if (e.ring.guarded != NO_UNIT && !InUnits(e.ring.guarded, units)) return false;
		last = e.unit;
	}
	k.taken = r.Bool(); k.paramsStale = r.Bool();
	k.guardCheckS = r.F32(); k.patrolCheckS = r.F32(); k.fightCheckS = r.F32(); k.guardRadius = r.F32();
	k.repairThreshold = r.F32();
	k.massGate = r.F32();
	k.energyGate = r.F32();
	TrackValuesSave& t = k.track;
	t.arrivalMu = r.F32(); t.giveUpS = r.F32();
	t.schedule = r.Bool(); t.skipFarOrderFill = r.Bool(); t.skipFarRefill = r.Bool(); t.fillBudget = r.Bool();
	t.routeFollow = r.Bool(); t.terrainDeforms = r.Bool();
	if (!GetCount(r, n, MOST, ID_BYTES)) return false;   // a group is at least its count
	k.coordinated.assign(n, {});
	for (LinkedGroup& g : k.coordinated) {
		if (!GetCount(r, n, MOST, LINKED_BYTES)) return false;
		g.assign(n, {});
		for (LinkedCommand& c : g) {
			c.started = r.Bool();
			if (!GetCount(r, n, MOST, LINK_BYTES)) return false;
			c.orders.assign(n, {});
			for (LinkedOrder& o : c.orders) {
				o.unit = r.I32(); o.tag = r.U32();
				if (!r.Ok() || !InUnits(o.unit, units)) return false;
			}
		}
	}
	k.hasState = r.Bool();
	return r.Ok();
}

} // namespace KT1::Core::Orders
