/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the save of CarryState.h. One list of fields, written and read by the same walk.

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Carry {

namespace {

using Registry::Reader;
using Registry::Writer;

// the two walks: Out writes each value, In reads it back; In::ok turns false at a cut or bad value
struct Out {
	Writer& w;
	bool ok = true;
	void N(int32_t& v) { w.I32(v); }
	void N(float& v) { w.F32(v); }
	void N(bool& v) { w.Bool(v); }
	bool Count(size_t& n) { Registry::PutCount(w, n); return true; }
};
struct In {
	Reader& r;
	bool ok = true;
	void N(int32_t& v) { v = r.I32(); }
	void N(float& v) { v = r.F32(); }
	void N(bool& v) { v = r.Bool(); }
	bool Count(size_t& n) { ok = ok && Registry::GetCount(r, n, 1) && r.Ok(); return ok; }   // DESIGN: an entry is a byte or more
};

template<class A> void F(A& a, int32_t& v) { a.N(v); }
template<class A> void F(A& a, float& v) { a.N(v); }
template<class A> void F(A& a, bool& v) { a.N(v); }
template<class A> void F(A& a, Launching& v) { a.N(v.next); a.N(v.hasZ); a.N(v.x); a.N(v.y); a.N(v.z); }
template<class A> void F(A& a, LaunchRequest& v) { a.N(v.aircraft); a.N(v.hasZ); a.N(v.x); a.N(v.y); a.N(v.z); }
template<class A> void F(A& a, Note& v) { a.N(v.n); a.N(v.frame); }
template<class A> void F(A& a, Ask& v) { a.N(v.unit); a.N(v.rate); a.N(v.part); a.N(v.maxHealth); }
template<class A> void F(A& a, AirPhase& v) {
	int32_t x = static_cast<int32_t>(v);
	a.N(x);
	if (x < 0 || x > 3) { a.ok = false; return; }   // DESIGN: a phase outside the four is a cut or corrupt save
	v = static_cast<AirPhase>(x);
}
template<class A, class T> void F(A& a, std::optional<T>& v) {
	bool has = v.has_value();
	a.N(has);
	if (!has) { v.reset(); return; }
	if (!v) v.emplace();
	F(a, *v);
}
template<class A, class T, size_t N> void F(A& a, std::array<T, N>& v) { for (T& x : v) F(a, x); }
template<class A, class T> void F(A& a, std::vector<T>& v) {
	size_t n = v.size();
	if (!a.Count(n)) return;
	v.resize(n);
	for (T& x : v) F(a, x);
}
template<class A> void F(A& a, Def& d) {
	F(a, d.hasSlots); F(a, d.slots); F(a, d.unloadInterval); F(a, d.storage); F(a, d.naval); F(a, d.loadRate); F(a, d.launchInterval); F(a, d.size);
	F(a, d.spacing); F(a, d.loadTime); F(a, d.padSlots); F(a, d.refuel); F(a, d.repairAmount); F(a, d.repairEnergy); F(a, d.fuelCap);
	F(a, d.canDock); F(a, d.canCall); F(a, d.canTransport); F(a, d.winged); F(a, d.padSize); F(a, d.rise90); F(a, d.climbRate);
	F(a, d.combatTurn); F(a, d.idleLand); F(a, d.airSphere); F(a, d.transportHoverHeight); F(a, d.transportReduction); F(a, d.padEach);
}
void F(Out& a, std::set<int32_t>& v) { Registry::PutIds(a.w, v); }
void F(In& a, std::set<int32_t>& v) {
	v.clear();
	a.ok = a.ok && Registry::GetIds(a.r, [&v](int32_t id) { v.insert(id); return true; });
}
template<class T> void F(Out& a, std::map<int32_t, T>& v) {
	size_t n = v.size();
	a.Count(n);
	for (auto& [k, x] : v) { a.w.I32(k); F(a, x); }
}
template<class T> void F(In& a, std::map<int32_t, T>& v) {
	v.clear();
	size_t n = 0;
	if (!a.Count(n)) return;
	Registry::Ascending order;
	for (size_t i = 0; i < n && a.ok; ++i) {
		const int32_t k = a.r.I32();
		if (!a.r.Ok() || !order.Next(k)) { a.ok = false; return; }
		F(a, v[k]);
	}
}

template<class A> void All(A& a, State& s, uint32_t version) {
	F(a, s.defs); F(a, s.room.need); F(a, s.room.use); F(a, s.empty.speed); F(a, s.empty.accel); F(a, s.empty.turn);
	F(a, s.navalInterval); F(a, s.lowFuel); F(a, s.repairSteps); F(a, s.cargoCap); F(a, s.cargoDies); F(a, s.autoDock); F(a, s.fuelTold);
	F(a, s.idleLandFailures);
	F(a, s.stored); F(a, s.pending); F(a, s.loadSeq); F(a, s.carrierOf); F(a, s.nextNaval); F(a, s.runStart); F(a, s.runCount);
	F(a, s.dockOrdered); F(a, s.firstDue); F(a, s.lastRelease); F(a, s.unloading); F(a, s.alloc); F(a, s.launching); F(a, s.refused); F(a, s.notes);
	F(a, s.occupants); F(a, s.waiting); F(a, s.padOf); F(a, s.slotOf); F(a, s.dockSince); F(a, s.repPend); F(a, s.dockSent);
	F(a, s.repairDue); F(a, s.extraDue); F(a, s.idleFallback); F(a, s.callBusy); F(a, s.callDue); F(a, s.emptied);
	F(a, s.restoring); F(a, s.speedBase); F(a, s.cargoFactor); F(a, s.asks); F(a, s.nextAsk); F(a, s.airPhase);
	// V8 appends the per-carrier launch queues after the complete V7 payload.
	if (version >= 8) {
		for (auto& [carrier, launch] : s.launching) {
			a.N(launch.aircraft);
			F(a, launch.queued);
		}
	}
	// V9: the flight down to a pad slot and the patrol's low-fuel check
	if (version >= 9) { F(a, s.landing); F(a, s.patrolSince); F(a, s.lowDue); F(a, s.settle); }
	if (version >= 10) F(a, s.loadWaits);   // V10: Shift-loaded aircraft with orders left
	if (version >= 11) F(a, s.repairBank);  // V11 (DS-000204): the part of a repair step already paid for
}

} // namespace

void Save(const State& s, Writer& w) {
	Out a{w};
	All(a, const_cast<State&>(s), SAVE_VERSION);   // the walk is shared with Load; Out changes nothing
}

bool Load(State& s, size_t maxUnits, Reader& r, uint32_t version) {
	if (version < MIN_SAVE_VERSION || version > SAVE_VERSION) return false;
	In a{r};
	All(a, s, version);
	if (!a.ok || !r.Ok()) return false;
	const auto valid = [maxUnits](int32_t id) { return id == -1 || (id >= 0 && static_cast<size_t>(id) < maxUnits); };
	for (const auto& [carrier, launch] : s.launching) {
		if (!valid(launch.aircraft) || launch.queued.size() > maxUnits) return false;
		for (const auto& pending : launch.queued) if (!valid(pending.aircraft)) return false;
	}
	for (const auto& [aircraft, share] : s.repairBank)
		if (!valid(aircraft) || !(share >= 0.0f && share < 1.0f)) return false;   // a whole share is paid out at once
	return true;
}

} // namespace KT1::Core::Carry
