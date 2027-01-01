/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the settle state a saved game keeps (EconomySave.h). No engine include.

#include "Game/KT1/Core/Economy/EconomySave.h"

namespace KT1::Core::Economy {

namespace {

using Registry::Reader;
using Registry::Writer;

void Put(Writer& w, const Amounts& a) { w.F32(a.m); w.F32(a.e); }
void Get(Reader& r, Amounts& a) { a.m = r.F32(); a.e = r.F32(); }

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
// a count read back: false (the chunk is refused) past what is left, so a corrupt count cannot allocate without end
bool GetCount(Reader& r, size_t& n, size_t most, size_t each = 1) {
	n = r.U32();
	return r.Ok() && n <= most && r.Fits(n, each);
}
constexpr size_t MOST = 1u << 22;   // DESIGN: far above any list a settle keeps (units, requests, grants)

void Put(Writer& w, const DefEconomy& d) {
	Put(w, d.production); Put(w, d.engineMake); Put(w, d.upkeep);
	w.F32(d.radar); w.F32(d.sonar); w.F32(d.restartDelay);
	// The former converter boolean in v2 is 0 or 1, leaving bit 1 clear.
	w.U8((d.converter ? 1 : 0) | (d.natural ? 2 : 0));
	w.Bool(d.infinite); Put(w, d.productionCap);
}
void Get(Reader& r, DefEconomy& d) {
	Get(r, d.production); Get(r, d.engineMake); Get(r, d.upkeep);
	d.radar = r.F32(); d.sonar = r.F32(); d.restartDelay = r.F32();
	const auto flags = r.U8();
	d.converter = (flags & 1) != 0;
	d.natural = (flags & 2) != 0;
	d.infinite = r.Bool(); Get(r, d.productionCap);
}

void Put(Writer& w, const Upkeep& k) {
	Put(w, k.perSecond); w.Bool(k.on); w.Bool(k.pay); w.Bool(k.stalled); w.Bool(k.hasShare); w.F32(k.share); w.I32(k.restartAt);
}
void Get(Reader& r, Upkeep& k) {
	Get(r, k.perSecond); k.on = r.Bool(); k.pay = r.Bool(); k.stalled = r.Bool(); k.hasShare = r.Bool(); k.share = r.F32();
	k.restartAt = r.I32();
}

void Put(Writer& w, const UnitEconomy& u) {
	Put(w, u.def); Put(w, u.upkeep); Put(w, u.extra); Put(w, u.dynamicProduction);
	w.F32(u.adjacency.energy); w.F32(u.adjacency.mass); w.F32(u.adjacency.upkeep); w.F32(u.adjacency.buildEnergy); w.F32(u.adjacency.buildMass);
	w.F32(u.rate); w.F32(u.fraction); w.F32(u.radar); w.F32(u.sonar); w.I32(u.team); w.I32(u.booked);
	w.Bool(u.producer); w.Bool(u.hasUpkeep); w.Bool(u.hasExtra); w.Bool(u.hasRate); w.Bool(u.productionOff);
	w.Bool(u.workSuspended); w.Bool(u.hasFraction); w.Bool(u.hasRadar); w.Bool(u.hasSonar); w.Bool(u.idled);
}
void Get(Reader& r, UnitEconomy& u) {
	Get(r, u.def); Get(r, u.upkeep); Get(r, u.extra); Get(r, u.dynamicProduction);
	u.adjacency.energy = r.F32(); u.adjacency.mass = r.F32(); u.adjacency.upkeep = r.F32(); u.adjacency.buildEnergy = r.F32(); u.adjacency.buildMass = r.F32();
	u.rate = r.F32(); u.fraction = r.F32(); u.radar = r.F32(); u.sonar = r.F32(); u.team = r.I32(); u.booked = r.I32();
	u.producer = r.Bool(); u.hasUpkeep = r.Bool(); u.hasExtra = r.Bool(); u.hasRate = r.Bool(); u.productionOff = r.Bool();
	u.workSuspended = r.Bool(); u.hasFraction = r.Bool(); u.hasRadar = r.Bool(); u.hasSonar = r.Bool(); u.idled = r.Bool();
}

void Put(Writer& w, const SortedIdList& list) {
	PutCount(w, static_cast<size_t>(list.Size()));
	for (const SortedIdList::Id id : list) w.I32(id);
}
bool Get(Reader& r, SortedIdList& list) {
	size_t n = 0;
	if (!GetCount(r, n, MOST)) return false;
	list.Clear();
	for (size_t i = 0; i < n && r.Ok(); ++i) list.Insert(r.I32());
	return r.Ok() && static_cast<size_t>(list.Size()) == n;   // a repeated id would shrink the list: refused
}

void Put(Writer& w, const Request& q) {
	w.I32(q.team); Put(w, q.amount); w.I32(q.unit); w.U32(q.consumer); w.U32(q.tag); w.F32(q.granted);
}
void Get(Reader& r, Request& q) {
	q.team = r.I32(); Get(r, q.amount); q.unit = r.I32(); q.consumer = r.U32(); q.tag = r.U32(); q.granted = r.F32();
}

void Put(Writer& w, const Army& a) {
	w.Bool(a.active); Put(w, a.stored); Put(w, a.max); Put(w, a.income); Put(w, a.request); Put(w, a.available);
	for (const float s : a.share) w.F32(s);
	Put(w, a.drawn); Put(w, a.standingSum); w.Bool(a.standingFull); Put(w, a.after); Put(w, a.given); w.Bool(a.gave);
}
void Get(Reader& r, Army& a) {
	a.active = r.Bool(); Get(r, a.stored); Get(r, a.max); Get(r, a.income); Get(r, a.request); Get(r, a.available);
	for (float& s : a.share) s = r.F32();
	Get(r, a.drawn); Get(r, a.standingSum); a.standingFull = r.Bool(); Get(r, a.after); Get(r, a.given); a.gave = r.Bool();
}

void Put(Writer& w, const StepValues& v) {
	w.F32(v.settlesPerSecond); w.I32(v.stepsPerSettle); w.F32(v.stepsPerSecond); w.F32(v.powerWindowSeconds);
	w.F32(v.fieldRestartSeconds); w.F32(v.stallRestartSeconds); w.F32(v.spendSeconds); w.F32(v.fieldStep);
	w.F32(v.accountingUnit);
	w.F32(v.energyReturn.ratio); w.F32(v.energyReturn.largeStore); w.F32(v.energyReturn.amount);
}
void Get(Reader& r, StepValues& v) {
	v.settlesPerSecond = r.F32(); v.stepsPerSettle = r.I32(); v.stepsPerSecond = r.F32(); v.powerWindowSeconds = r.F32();
	v.fieldRestartSeconds = r.F32(); v.stallRestartSeconds = r.F32(); v.spendSeconds = r.F32(); v.fieldStep = r.F32();
	v.accountingUnit = r.F32();
	v.energyReturn.ratio = r.F32(); v.energyReturn.largeStore = r.F32(); v.energyReturn.amount = r.F32();
}

void Put(Writer& w, const std::vector<float>& v) { PutCount(w, v.size()); for (const float f : v) w.F32(f); }
bool Get(Reader& r, std::vector<float>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST)) return false;
	v.assign(n, 0);
	for (float& f : v) f = r.F32();
	return r.Ok();
}

} // namespace

void PowerWindow::Save(Registry::Writer& w) const {
	Put(w, fed); Put(w, plain);
	w.F32(sum); w.F32(plainSum); w.F32(last); w.I32(at); w.I32(waitUntil); w.F32(fraction); w.F32(raw); w.F32(scale);
}
bool PowerWindow::Load(Registry::Reader& r) {
	if (!Get(r, fed) || !Get(r, plain)) return false;
	sum = r.F32(); plainSum = r.F32(); last = r.F32(); at = r.I32(); waitUntil = r.I32(); fraction = r.F32(); raw = r.F32();
	scale = r.F32();
	return r.Ok() && at >= 0 && static_cast<size_t>(at) <= fed.size() && plain.size() == fed.size();   // at is 1-based, 0: none yet
}

void Ledger::Save(Registry::Writer& w) const {
	PutCount(w, units.size());
	for (const UnitEconomy& u : units) Put(w, u);
	Put(w, producers);
	Put(w, upkeeps);
}
bool Ledger::Load(Registry::Reader& r) {
	size_t n = 0;
	if (!GetCount(r, n, MOST) || n != units.size()) return false;   // another unit limit: refused
	for (UnitEconomy& u : units) Get(r, u);
	if (!Get(r, producers) || !Get(r, upkeeps)) return false;
	for (const SortedIdList* list : {&producers, &upkeeps})
		for (const SortedIdList::Id id : *list)
			if (!Valid(id)) return false;
	return true;
}

void Settlement::Save(Registry::Writer& w) const {
	PutCount(w, armies.size());
	for (const Army& a : armies) Put(w, a);
	for (const uint32_t t : turn) w.U32(t);
	w.F32(units.front());   // kept for the format: the units follow from the config and the scale (Init)
}
bool Settlement::Load(Registry::Reader& r) {
	size_t n = 0;
	if (!GetCount(r, n, MOST) || n != armies.size()) return false;   // another team count: refused
	for (Army& a : armies) Get(r, a);
	for (uint32_t& t : turn) t = r.U32();
	r.F32();   // Save's unit
	standing.clear();
	requests = nullptr;
	return r.Ok();
}

void SaveAccess::Save(const EconomyStep& s, Registry::Writer& w) {
	w.Bool(s.settling);   // the engine saves between frames, where a settle is closed; one left open is refused on load
	s.ledger.Save(w);
	s.settlement.Save(w);
	Put(w, s.values);
	PutCount(w, s.armies.size());
	for (const EconomyStep::Team& t : s.armies) {
		t.power.Save(w);
		Put(w, t.spend.requested); Put(w, t.spend.granted);
		Put(w, t.gain); Put(w, t.drawnTotal); Put(w, t.requested);
		w.Bool(t.hasPower); w.Bool(t.gainMass); w.Bool(t.gainEnergy); w.Bool(t.depleted);
	}
	PutCount(w, s.pending.size());
	for (const Request& q : s.pending) Put(w, q);
	PutCount(w, s.granted.size());
	for (const Grant& g : s.granted) { w.U32(g.consumer); w.U32(g.tag); w.I32(g.unit); w.F32(g.share); }
	PutCount(w, s.fields.size());
	for (const FieldWrite& f : s.fields) { w.I32(f.unit); w.Bool(f.sonar); w.F32(f.range); }
}

bool SaveAccess::Load(EconomyStep& s, Registry::Reader& r) {
	if (r.Bool() || s.settling || !s.ledger.Load(r) || !s.settlement.Load(r)) return false;   // saved inside a settle
	Get(r, s.values);
	size_t n = 0;
	if (!GetCount(r, n, MOST) || n != s.armies.size()) return false;
	for (EconomyStep::Team& t : s.armies) {
		if (!t.power.Load(r)) return false;
		Get(r, t.spend.requested); Get(r, t.spend.granted);
		Get(r, t.gain); Get(r, t.drawnTotal); Get(r, t.requested);
		t.hasPower = r.Bool(); t.gainMass = r.Bool(); t.gainEnergy = r.Bool(); t.depleted = r.Bool();
	}
	if (!GetCount(r, n, MOST)) return false;
	s.pending.assign(n, {});
	for (Request& q : s.pending) {
		Get(r, q);
		if (!s.ValidTeam(q.team)) return false;
	}
	if (!GetCount(r, n, MOST)) return false;
	s.granted.assign(n, {});
	for (Grant& g : s.granted) { g.consumer = r.U32(); g.tag = r.U32(); g.unit = r.I32(); g.share = r.F32(); }
	if (!GetCount(r, n, MOST)) return false;
	s.fields.assign(n, {});
	for (FieldWrite& f : s.fields) { f.unit = r.I32(); f.sonar = r.Bool(); f.range = r.F32(); }
	s.current.clear();
	s.cursor = 0;
	s.taken = false;
	return r.Ok();
}

} // namespace KT1::Core::Economy
