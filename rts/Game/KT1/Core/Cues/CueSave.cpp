/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: what a saved game keeps of system Cues (CueSave.h). No engine include.

#include "Game/KT1/Core/Cues/CueSave.h"

#include <initializer_list>
#include <string>
#include <utility>

namespace KT1::Core::Cues {

namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t MOST = 1u << 22;     // DESIGN: far above any list Cues keeps (units, weapon defs, rows, names, log)
constexpr size_t STEP_BYTES = 4;      // DESIGN: an I32
constexpr size_t NAME_BYTES = 4;      // DESIGN: an empty Str
constexpr size_t UNIT_BYTES = 50;     // DESIGN: a unit slot as written below (id, flags incl. active, lane, barrel, charge, floats and steps)
constexpr size_t LOG_BYTES = 24;      // DESIGN: CueLogEntry as written below
constexpr size_t MOVE_BYTES = 29;     // DESIGN: MoveSave as written below
constexpr int AXES = 3;               // DESIGN: x, y, z
constexpr int32_t NEVER = -1;         // DESIGN: no step yet (CueState.cpp)
constexpr uint8_t CAPTURE_PHASES = 2;   // DESIGN: captureState 0 none, 1 growing, 2 stalled
constexpr int8_t LAYER_LOW = -1, LAYER_HIGH = 1;   // DESIGN: layer -1 not seen, 0 surface, 1 submerged

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
// a count read back: false (the chunk is refused) past MOST or past what is left
bool GetCount(Reader& r, size_t& n, size_t each) {
	n = r.U32();
	return r.Ok() && n <= MOST && r.Fits(n, each);
}

// a bool written by Writer::Bool: 0 or 1, anything else refused
bool GetBool(Reader& r, bool& out) {
	const uint8_t v = r.U8();
	out = v != 0;
	return v <= 1;
}

// a 0 / 1 flag column value
bool GetFlag(Reader& r, uint8_t& out) {
	out = r.U8();
	return out <= 1;
}

// a step a rule remembers: none yet, or one not after the state's step
bool StepOk(int32_t v, int32_t step) { return v >= NEVER && v <= step; }

void PutPos(Writer& w, const float (&p)[3]) { for (int i = 0; i < AXES; ++i) w.F32(p[i]); }
void GetPos(Reader& r, float (&p)[3]) { for (int i = 0; i < AXES; ++i) p[i] = r.F32(); }

// ---- the unit slots ------------------------------------------------------------------------------------------------

void PutSlot(Writer& w, const CueState& s, DenseIndex::Slot i) {
	for (const Column<uint8_t>* c : {&s.mobile, &s.fuelled, &s.builder, &s.moving, &s.loopOn, &s.fuelSeen, &s.fuelLow,
	                                 &s.fuelEmpty, &s.refuel, &s.repair, &s.healthSeen, &s.active})
		w.U8((*c)[i]);
	w.F32(s.fuelValue[i]);
	w.F32(s.healthValue[i]);
	w.U8(static_cast<uint8_t>(s.layer[i]));
	w.U8(static_cast<uint8_t>(s.shieldUp[i]));
	w.I32(s.shieldHitStep[i]);
	w.I32(s.captor[i]);
	w.F32(s.captureProgress[i]);
	w.I32(s.captureGrew[i]);
	w.U8(s.captureState[i]);
	w.U8(s.lane[i]);
	w.U8(s.barrelOn[i]);
	w.U8(s.chargeOn[i]);
	w.F32(s.chargeProgress[i]);
}

bool GetSlot(Reader& r, CueState& s, DenseIndex::Slot i) {
	for (Column<uint8_t>* c : {&s.mobile, &s.fuelled, &s.builder, &s.moving, &s.loopOn, &s.fuelSeen, &s.fuelLow,
	                           &s.fuelEmpty, &s.refuel, &s.repair, &s.healthSeen, &s.active})
		if (!GetFlag(r, (*c)[i])) return false;
	s.fuelValue[i] = r.F32();
	s.healthValue[i] = r.F32();
	s.layer[i] = static_cast<int8_t>(r.U8());
	s.shieldUp[i] = static_cast<int8_t>(r.U8());   // any value: ShieldStateStep keeps the int the caller gave
	s.shieldHitStep[i] = r.I32();
	s.captor[i] = r.I32();                          // any value: the caller's id, kept and never looked up
	s.captureProgress[i] = r.F32();
	s.captureGrew[i] = r.I32();
	s.captureState[i] = r.U8();
	s.lane[i] = r.U8();
	// loopOn and the lane's build bit are one flag kept in sync (CueState.cpp): a chunk that split them loads wedged
	if (!GetFlag(r, s.barrelOn[i]) || !GetFlag(r, s.chargeOn[i])) return false;
	s.chargeProgress[i] = r.F32();
	return r.Ok() && s.layer[i] >= LAYER_LOW && s.layer[i] <= LAYER_HIGH && StepOk(s.shieldHitStep[i], s.step) &&
		StepOk(s.captureGrew[i], s.step) && s.captureState[i] <= CAPTURE_PHASES && (s.lane[i] & ~LANE_ALL) == 0 &&
		((s.loopOn[i] != 0) == ((s.lane[i] & LANE_BUILD) != 0));
}

// a list of steps whose length Init set from the config: the same length, every step in range
void PutSteps(Writer& w, const std::vector<int32_t>& v) {
	PutCount(w, v.size());
	for (const int32_t x : v) w.I32(x);
}
bool GetSteps(Reader& r, std::vector<int32_t>& v, int32_t step) {
	size_t n = 0;
	if (!GetCount(r, n, STEP_BYTES) || n != v.size()) return false;
	for (int32_t& x : v) {
		x = r.I32();
		if (!r.Ok() || !StepOk(x, step)) return false;
	}
	return true;
}

} // namespace

void SaveState(const CueState& s, Writer& w) {
	w.I32(s.units.Capacity());
	w.I32(s.step);
	w.I32(s.budget);
	w.U32(s.sent);
	w.U32(s.cut);
	const auto ids = s.units.SlotIds();                      // slot order: the load gives every id the same slot
	PutCount(w, ids.size());
	for (size_t i = 0; i < ids.size(); ++i) {
		w.I32(ids[i]);
		PutSlot(w, s, static_cast<DenseIndex::Slot>(i));
	}
	PutSteps(w, s.beamStep);
	PutCount(w, s.beamOn.size());
	for (const uint8_t on : s.beamOn) w.U8(on);
	PutCount(w, s.beamUnit.size());
	for (const int32_t unit : s.beamUnit) w.I32(unit);
	PutSteps(w, s.rowStep);
	PutCount(w, s.rowCount.size());
	for (const int32_t n : s.rowCount) w.I32(n);
	PutCount(w, s.cueNames.size());
	for (const std::string& name : s.cueNames) w.Str(name);
	PutCount(w, s.log.size());
	for (const CueLogEntry& e : s.log) { w.I32(e.step); w.I32(e.unit); w.I32(e.cue); PutPos(w, e.pos); }
}

bool LoadState(CueState& s, Reader& r, const SaveLimits& l) {
	if (s.units.Size() != 0 || !s.log.empty() || s.units.Capacity() != l.maxUnits) return false;   // not fresh from Init
	if (r.I32() != s.units.Capacity() || !r.Ok()) return false;
	s.step = r.I32();
	s.budget = r.I32();
	s.sent = r.U32();
	s.cut = r.U32();
	// Admit only lowers a budget above 0, and Refill sets it to the step's own
	if (!r.Ok() || s.step < 0 || (s.budget != l.cuesPerStep && (s.budget < 0 || s.budget > l.cuesPerStep))) return false;
	size_t n = 0;
	if (!GetCount(r, n, UNIT_BYTES)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !s.units.InRange(id) || s.units.Has(id)) return false;
		const DenseIndex::Slot slot = s.units.Add(id);
		if (slot != static_cast<DenseIndex::Slot>(i) || !GetSlot(r, s, slot)) return false;
	}
	if (!GetSteps(r, s.beamStep, s.step)) return false;
	if (!GetCount(r, n, 1) || n != s.beamOn.size()) return false;
	for (uint8_t& on : s.beamOn)
		if (!GetFlag(r, on)) return false;
	// DESIGN (review 23-001): a beam loop on with no admitted impact step wedges BeamLaneStep (it can never stop)
	for (size_t i = 0; i < s.beamOn.size(); ++i)
		if (s.beamOn[i] != 0 && s.beamStep[i] < 0) return false;
	if (!GetCount(r, n, STEP_BYTES) || n != s.beamUnit.size()) return false;
	for (int32_t& unit : s.beamUnit) {
		unit = r.I32();
		if (!r.Ok() || unit < NEVER || unit >= l.maxUnits) return false;
	}
	// DESIGN (review 23-001): a beam loop on with no unit to sound it has no lane event to stop it in Loops()
	for (size_t i = 0; i < s.beamOn.size(); ++i)
		if (s.beamOn[i] != 0 && s.beamUnit[i] < 0) return false;
	if (!GetSteps(r, s.rowStep, s.step)) return false;
	if (!GetCount(r, n, STEP_BYTES) || n != s.rowCount.size()) return false;
	for (int32_t& c : s.rowCount) {
		c = r.I32();
		if (!r.Ok() || c < 0) return false;
	}
	// the names Init made from the config rows come first: another config gives other ids
	const std::vector<std::string> fromRows = s.cueNames;
	if (!GetCount(r, n, NAME_BYTES) || n < fromRows.size()) return false;
	s.cueNames.clear();
	for (size_t i = 0; i < n; ++i) {
		std::string name = r.Str();
		if (!r.Ok() || (i < fromRows.size() && name != fromRows[i])) return false;
		for (const std::string& seen : s.cueNames)
			if (seen == name) return false;              // CueId gives each name one id
		s.cueNames.push_back(std::move(name));
	}
	if (!GetCount(r, n, LOG_BYTES)) return false;
	s.log.assign(n, CueLogEntry{});
	for (CueLogEntry& e : s.log) {
		e.step = r.I32(); e.unit = r.I32(); e.cue = r.I32();
		GetPos(r, e.pos);
		// the log holds one step; its unit is a live unit's, or 0 for a cue at a point
		if (!r.Ok() || e.step != s.step || e.unit < 0 || e.unit >= l.maxUnits || e.cue < 0 ||
		    e.cue >= static_cast<int32_t>(s.cueNames.size()))
			return false;
	}
	return r.Ok();
}

void SaveSim(const SimSave& sim, Writer& w) {
	w.Bool(sim.movesDue);
	w.Bool(sim.loopsDue);
	w.Bool(sim.refilledByGadget);
	PutCount(w, sim.moves.size());
	for (const MoveSave& m : sim.moves) {
		w.I32(m.unit); w.I32(m.def); w.I32(m.team); w.I32(m.weapon); PutPos(w, m.pos); w.Bool(m.moving);
	}
}

bool LoadSim(SimSave& sim, Reader& r, const SaveLimits& l) {
	if (!GetBool(r, sim.movesDue) || !GetBool(r, sim.loopsDue) || !GetBool(r, sim.refilledByGadget)) return false;
	size_t n = 0;
	if (!GetCount(r, n, MOVE_BYTES)) return false;
	sim.moves.assign(n, MoveSave{});
	for (MoveSave& m : sim.moves) {
		m.unit = r.I32(); m.def = r.I32(); m.team = r.I32(); m.weapon = r.I32();
		GetPos(r, m.pos);
		// a live unit's own subject (CueSim's Of): its id, def and team, no weapon
		if (!GetBool(r, m.moving) || !r.Ok() || m.unit < 0 || m.unit >= l.maxUnits || m.def < 0 || m.team < 0 || m.weapon != 0)
			return false;
	}
	return r.Ok();
}

void SaveAll(const CueState& state, const SimSave& sim, Writer& out) {
	SaveState(state, out);
	SaveSim(sim, out);
}

bool LoadAll(CueState& state, SimSave& sim, Reader& in, const SaveLimits& limits) {
	return LoadState(state, in, limits) && LoadSim(sim, in, limits) && in.Ok() && in.AtEnd();
}

} // namespace KT1::Core::Cues
