/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the rule's part of a saved game (UnitAnimSave.h). No engine include.

#include "Game/KT1/Core/UnitAnim/Transform.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"

#include <cassert>
#include <utility>

namespace KT1::Core::UnitAnim {

namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t MOST = 1u << 22;   // DESIGN: far above any list the rule keeps (units, pieces, weapons)

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
// a count read back: false (the chunk is refused) past what is left, so a corrupt count cannot allocate without end
bool GetCount(Reader& r, size_t& n, size_t most, size_t each) {
	n = r.U32();
	return r.Ok() && n <= most && r.Fits(n, each);
}

void Put(Writer& w, const std::vector<int>& v) { PutCount(w, v.size()); for (const int x : v) w.I32(x); }
bool Get(Reader& r, std::vector<int>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, 4)) return false;   // DESIGN: bytes of an I32
	v.assign(n, 0);
	for (int& x : v) x = r.I32();
	return r.Ok();
}
void Put(Writer& w, const std::vector<float>& v) { PutCount(w, v.size()); for (const float x : v) w.F32(x); }
bool Get(Reader& r, std::vector<float>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, 4)) return false;   // DESIGN: bytes of an F32
	v.assign(n, 0);
	for (float& x : v) x = r.F32();
	return r.Ok();
}
void Put(Writer& w, const std::vector<char>& v) { PutCount(w, v.size()); for (const char x : v) w.U8(static_cast<uint8_t>(x)); }
bool Get(Reader& r, std::vector<char>& v) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, 1)) return false;
	v.assign(n, 0);
	for (char& x : v) x = static_cast<char>(r.U8());
	return r.Ok();
}

void Put(Writer& w, const Weapon& x) {
	w.I32(x.yaw); w.I32(x.pit); w.I32(x.turret); w.I32(x.barrel); w.I32(x.barrelb);
	w.F32(x.rest); w.F32(x.yawRate); w.F32(x.pitchRate); w.F32(x.tol);
	w.I32(x.aimFrame); w.Bool(x.rested); w.I32(x.glow); w.Bool(x.charging);
}
void Get(Reader& r, Weapon& x) {
	x.yaw = r.I32(); x.pit = r.I32(); x.turret = r.I32(); x.barrel = r.I32(); x.barrelb = r.I32();
	x.rest = r.F32(); x.yawRate = r.F32(); x.pitchRate = r.F32(); x.tol = r.F32();
	x.aimFrame = r.I32(); x.rested = r.Bool(); x.glow = r.I32(); x.charging = r.Bool();
}
constexpr size_t WEAPON_BYTES = 11 * 4 + 2;   // DESIGN: what Put(Weapon) writes: eleven 4-byte numbers and two flags

// every field of UnitState, in its declaration order
void Put(Writer& w, const UnitState& u) {
	w.I32(u.loco); w.I32(u.locoWater); w.I32(u.body);
	w.Bool(u.spin); w.Bool(u.dust); w.Bool(u.quiet); w.Bool(u.canIdle); w.Bool(u.slowIdle);
	w.Bool(u.air); w.Bool(u.pfwd); w.Bool(u.wings);
	w.I32(u.trails); w.I32(u.trailOn);
	Put(w, u.rotors); Put(w, u.jets);
	w.Bool(u.gear); w.Bool(u.gearDown);
	Put(w, u.gears);
	Put(w, u.rotSpun); Put(w, u.jetSpun); Put(w, u.rotSet); Put(w, u.jetSet);
	w.I32(u.wingL); w.I32(u.wingR);
	w.F32(u.vmax); w.F32(u.washAgl);
	Put(w, u.fans); Put(w, u.fanSpun); Put(w, u.fanSet);
	w.I32(u.prop); w.I32(u.wakeP);
	w.F32(u.propSpun); w.U8(static_cast<uint8_t>(u.propSet));
	w.F32(u.rockAmp); w.F32(u.hoverH);
	w.Bool(u.transWant); w.F32(u.transP); w.F32(u.transDeg); w.F32(u.transTime);
	w.Bool(u.tilt); w.F32(u.tiltWant); w.F32(u.tiltDeg); w.Bool(u.tiltDegSet); w.Bool(u.tiltStill);
	w.I32(u.layer); w.I32(u.wakes); w.I32(u.bubbles);
	w.I32(u.base);
	Put(w, u.wheels); Put(w, u.legs); Put(w, u.feet);
	Put(w, u.wside); Put(w, u.wang); Put(w, u.legOff); Put(w, u.legAng);
	w.F32(u.stride); w.F32(u.wr); w.F32(u.swing); w.F32(u.lift); w.F32(u.bob); w.F32(u.h); w.F32(u.bobMul); w.F32(u.cap);
	w.F32(u.bankRate);
	PutCount(w, u.W.size());
	for (const Weapon& x : u.W) Put(w, x);
	w.I32(u.lastFrame); w.I32(u.wakeAt); w.I32(u.idleTicks); w.I32(u.wakeTick);
	w.Bool(u.first); w.Bool(u.sensed); w.Bool(u.sleeping); w.Bool(u.rollSentSet);
	w.F32(u.px); w.F32(u.py); w.F32(u.pz); w.F32(u.hd); w.F32(u.vs); w.F32(u.speed); w.F32(u.turn); w.F32(u.gh); w.F32(u.dt);
	w.F32(u.t);
	w.Bool(u.ghSet); w.Bool(u.land); w.Bool(u.inAir);
	w.F32(u.vsPrev); w.F32(u.acc); w.F32(u.agl); w.F32(u.liftSpin);
	for (const float x : u.trailTk) w.F32(x);
	w.F32(u.phase); w.F32(u.cycle); w.F32(u.rate); w.F32(u.sl); w.F32(u.sr); w.F32(u.pitch); w.F32(u.roll); w.F32(u.rollSent);
	w.F32(u.pitchSent);
	w.Bool(u.tiltSet); w.F32(u.tiltX); w.F32(u.tiltZ); w.F32(u.tiltH); w.F32(u.tiltP); w.F32(u.tiltR);
	Put(w, u.plantHip); Put(w, u.kneeAng);   // version 9: appended at the record's end (03-051)
}

// version 10 added the transform pose fields (locoWater, transWant/transP/transDeg/transTime) to the unit record
bool Get(Reader& r, UnitState& u, uint32_t version) {
	u.loco = r.I32();
	if (version >= 10) u.locoWater = r.I32();
	u.body = r.I32();
	u.spin = r.Bool(); u.dust = r.Bool(); u.quiet = r.Bool(); u.canIdle = r.Bool(); u.slowIdle = r.Bool();
	u.air = r.Bool(); u.pfwd = r.Bool(); u.wings = r.Bool();
	u.trails = r.I32(); u.trailOn = r.I32();
	if (!Get(r, u.rotors) || !Get(r, u.jets)) return false;
	u.gear = r.Bool(); u.gearDown = r.Bool();
	if (!Get(r, u.gears)) return false;
	if (!Get(r, u.rotSpun) || !Get(r, u.jetSpun) || !Get(r, u.rotSet) || !Get(r, u.jetSet)) return false;
	u.wingL = r.I32(); u.wingR = r.I32();
	u.vmax = r.F32(); u.washAgl = r.F32();
	if (!Get(r, u.fans) || !Get(r, u.fanSpun) || !Get(r, u.fanSet)) return false;
	u.prop = r.I32(); u.wakeP = r.I32();
	u.propSpun = r.F32(); u.propSet = static_cast<char>(r.U8());
	u.rockAmp = r.F32(); u.hoverH = r.F32();
	if (version >= 10) { u.transWant = r.Bool(); u.transP = r.F32(); u.transDeg = r.F32(); u.transTime = r.F32(); }
	u.tilt = r.Bool(); u.tiltWant = r.F32(); u.tiltDeg = r.F32(); u.tiltDegSet = r.Bool(); u.tiltStill = r.Bool();
	u.layer = r.I32(); u.wakes = r.I32(); u.bubbles = r.I32();
	u.base = r.I32();
	if (!Get(r, u.wheels) || !Get(r, u.legs) || !Get(r, u.feet)) return false;
	if (!Get(r, u.wside) || !Get(r, u.wang) || !Get(r, u.legOff) || !Get(r, u.legAng)) return false;
	u.stride = r.F32(); u.wr = r.F32(); u.swing = r.F32(); u.lift = r.F32(); u.bob = r.F32(); u.h = r.F32(); u.bobMul = r.F32();
	u.cap = r.F32(); u.bankRate = r.F32();
	size_t n = 0;
	if (!GetCount(r, n, MOST, WEAPON_BYTES)) return false;
	u.W.assign(n, Weapon());
	for (Weapon& x : u.W) Get(r, x);
	u.lastFrame = r.I32(); u.wakeAt = r.I32(); u.idleTicks = r.I32(); u.wakeTick = r.I32();
	u.first = r.Bool(); u.sensed = r.Bool(); u.sleeping = r.Bool(); u.rollSentSet = r.Bool();
	u.px = r.F32(); u.py = r.F32(); u.pz = r.F32(); u.hd = r.F32(); u.vs = r.F32(); u.speed = r.F32(); u.turn = r.F32(); u.gh = r.F32();
	u.dt = r.F32(); u.t = r.F32();
	u.ghSet = r.Bool(); u.land = r.Bool(); u.inAir = r.Bool();
	u.vsPrev = r.F32(); u.acc = r.F32(); u.agl = r.F32(); u.liftSpin = r.F32();
	for (float& x : u.trailTk) x = r.F32();
	u.phase = r.F32(); u.cycle = r.F32(); u.rate = r.F32(); u.sl = r.F32(); u.sr = r.F32(); u.pitch = r.F32(); u.roll = r.F32();
	u.rollSent = r.F32(); u.pitchSent = r.F32();
	u.tiltSet = r.Bool(); u.tiltX = r.F32(); u.tiltZ = r.F32(); u.tiltH = r.F32(); u.tiltP = r.F32(); u.tiltR = r.F32();
	if (version >= 9) {   // the foot-plant rolls (03-051); older records restart them at rest
		if (!Get(r, u.plantHip) || !Get(r, u.kneeAng)) return false;
	} else {
		u.plantHip.assign(u.legs.size(), 0.0f); u.kneeAng.assign(u.legs.size(), 0.0f);
	}
	if (!r.Ok()) return false;
	if (version < 10) {   // before the transform pose fields: the water locomotion is the base one, wanted from the saved layer, the pose unfolded
		u.locoWater = u.loco;
		u.transWant = Transform::WantForLayer(u.layer);
		u.transP = 0; u.transDeg = 0; u.transTime = Transform::DEFAULT_TIME;
	}
	// what Add and the tick always make: kinds in range, one entry per piece in every per-piece list, counts not negative
	if (u.loco < 0 || u.loco >= N_LOCO || u.locoWater < 0 || u.locoWater >= N_LOCO || u.body < 0 || u.body >= N_BODY || u.layer < 0 || u.layer >= N_LAYER) return false;
	if (u.rotSpun.size() != u.rotors.size() || u.rotSet.size() != u.rotors.size()) return false;
	if (u.jetSpun.size() != u.jets.size() || u.jetSet.size() != u.jets.size()) return false;
	if (u.fanSpun.size() != u.fans.size() || u.fanSet.size() != u.fans.size()) return false;
	if (u.wside.size() != u.wheels.size() || u.wang.size() != u.wheels.size()) return false;
	if (u.legOff.size() != u.legs.size() || u.legAng.size() != u.legs.size()) return false;
	if (u.plantHip.size() != u.legs.size() || u.kneeAng.size() != u.legs.size()) return false;
	return u.idleTicks >= 0 && u.wakeTick >= 0 && u.wakes >= 0 && u.bubbles >= 0;
}

constexpr size_t MIN_RAM_BYTES = 4 + 4 * N_RAM_PIECE + 4 * 11 + 1;   // DESIGN: an I32 id, the pieces, the thread's numbers and flag

void Put(Writer& w, const RamSaved& m) {
	for (const int32_t p : m.pieces) w.I32(p);
	const RamState& s = m.s;
	w.I32(s.at); w.I32(s.k); w.I32(s.wakeAt); w.F32(s.prev);
	w.I32(s.phase); w.F32(s.h); w.I32(s.cycles);
	w.I32(s.tLift); w.I32(s.tImpact); w.I32(s.tHotOn); w.I32(s.tHotOff); w.Bool(s.hot);
}
bool Get(Reader& r, RamSaved& m) {
	for (int32_t& p : m.pieces) { p = r.I32(); if (p < -1) return false; }
	RamState& s = m.s;
	s.at = r.I32(); s.k = r.I32(); s.wakeAt = r.I32(); s.prev = r.F32();
	s.phase = r.I32(); s.h = r.F32(); s.cycles = r.I32();
	s.tLift = r.I32(); s.tImpact = r.I32(); s.tHotOn = r.I32(); s.tHotOff = r.I32(); s.hot = r.Bool();
	return r.Ok() && s.at >= 0 && s.at < N_RAM_AT && s.phase >= 0 && s.phase < N_RAM_PHASE && s.k >= 1 && s.cycles >= 0;
}

constexpr size_t MIN_RADAR_BYTES = 4 + 4 * N_RADAR_PIECE + 4 * 17 + 1 + N_RADAR_PETAL;   // DESIGN: an I32 id, the pieces, the thread's numbers, flags

void Put(Writer& w, const RadarSaved& m) {
	for (const int32_t p : m.pieces) w.I32(p);
	const RadarState& s = m.s;
	w.I32(s.at); w.I32(s.wait); w.I32(s.wakeAt); w.I32(s.waitSlot); w.I32(s.k); w.I32(s.petal);
	w.I32(s.masts); w.I32(s.petals); w.Bool(s.sweeping);
	for (const bool o : s.open) w.Bool(o);
	w.I32(s.phase);
	w.I32(s.tDeploy); w.I32(s.tMasts); w.I32(s.tPetals); w.I32(s.tSweep); w.I32(s.tStow); w.I32(s.tFwd); w.I32(s.tClosed); w.I32(s.tStowed);
}
bool Get(Reader& r, RadarSaved& m) {
	for (int32_t& p : m.pieces) { p = r.I32(); if (p < -1) return false; }
	RadarState& s = m.s;
	s.at = r.I32(); s.wait = r.I32(); s.wakeAt = r.I32(); s.waitSlot = r.I32(); s.k = r.I32(); s.petal = r.I32();
	s.masts = r.I32(); s.petals = r.I32(); s.sweeping = r.Bool();
	for (bool& o : s.open) o = r.Bool();
	s.phase = r.I32();
	s.tDeploy = r.I32(); s.tMasts = r.I32(); s.tPetals = r.I32(); s.tSweep = r.I32(); s.tStow = r.I32(); s.tFwd = r.I32(); s.tClosed = r.I32(); s.tStowed = r.I32();
	return r.Ok() && s.at >= 0 && s.at < N_RADAR_AT && s.wait >= DW_SLEEP && s.wait <= DW_TURN && s.phase >= 0 && s.phase < N_RADAR_PHASE
		&& s.waitSlot >= 0 && s.waitSlot < N_RADAR_PIECE && s.petal >= 0 && s.petal < N_RADAR_PETAL
		&& s.masts >= 0 && s.masts <= N_RADAR_MAST && s.petals >= 0 && s.petals <= N_RADAR_PETAL && s.k >= 1;
}

constexpr size_t MIN_LINK_BYTES = 4 + 4 * N_LINK_PIECE + 4 + 1 + N_LINK_SIDE;   // DESIGN: an I32 id, the pieces, the cell, the flags

void Put(Writer& w, const LinkSaved& m) {
	for (const int32_t p : m.pieces) w.I32(p);
	w.F32(m.cell);
	w.Bool(m.s.started);
	for (const bool o : m.s.on) w.Bool(o);
}
bool Get(Reader& r, LinkSaved& m) {
	for (int32_t& p : m.pieces) { p = r.I32(); if (p < -1) return false; }
	m.cell = r.F32();
	m.s.started = r.Bool();
	for (bool& o : m.s.on) o = r.Bool();
	return r.Ok() && m.cell >= 0;
}

constexpr size_t MIN_STAGE_BYTES = 4 + 4 + 4 + 4 * 3;   // DESIGN: an I32 id, two empty lists, the state

void Put(Writer& w, const StageSaved& m) {
	Put(w, m.pieces); Put(w, m.groups);
	w.I32(m.s.stage); w.I32(m.s.probeStage); w.I32(m.s.hidden);
}
bool Get(Reader& r, StageSaved& m) {
	if (!Get(r, m.pieces) || !Get(r, m.groups)) return false;
	m.s.stage = r.I32(); m.s.probeStage = r.I32(); m.s.hidden = r.I32();
	if (!r.Ok() || m.pieces.size() != m.groups.size() || m.s.stage < -1 || m.s.stage > Stage::FINISHED || m.s.probeStage < 0 || m.s.probeStage > Stage::FINISHED) return false;
	for (size_t i = 0; i < m.pieces.size(); ++i) if (m.pieces[i] < 0 || m.groups[i] < 1 || m.groups[i] > Stage::LAST_GROUP) return false;
	return m.s.hidden >= 0 && m.s.hidden <= (int32_t)m.pieces.size();
}

constexpr size_t MIN_FUNC_BYTES = 4 + 4 * N_FUNC_PIECE + 4 + 8 + 4 + 4 * 3 + 1 + 4 * 3;   // DESIGN: an I32 id, the pieces, the spec, the state

void Put(Writer& w, const FuncSaved& m) {
	for (const int32_t p : m.pieces) w.I32(p);
	const FuncSpec& d = m.d;
	w.I32(d.open);
	w.Bool(d.actv); w.Bool(d.depl); w.Bool(d.lights); w.Bool(d.dock); w.Bool(d.wcyc); w.Bool(d.carrier); w.Bool(d.cpose); w.Bool(d.gear);
	w.F32(d.h);
	const FuncState& s = m.s;
	w.F32(s.doorOpen); w.F32(s.actv); w.F32(s.depl); w.Bool(s.lights); w.I32(s.cargo); w.I32(s.carried); w.I32(s.gearDown);
}
bool Get(Reader& r, FuncSaved& m) {
	for (int32_t& p : m.pieces) { p = r.I32(); if (p < -1) return false; }
	FuncSpec& d = m.d;
	d.open = r.I32();
	d.actv = r.Bool(); d.depl = r.Bool(); d.lights = r.Bool(); d.dock = r.Bool(); d.wcyc = r.Bool(); d.carrier = r.Bool(); d.cpose = r.Bool(); d.gear = r.Bool();
	d.h = r.F32();
	FuncState& s = m.s;
	s.doorOpen = r.F32(); s.actv = r.F32(); s.depl = r.F32(); s.lights = r.Bool(); s.cargo = r.I32(); s.carried = r.I32(); s.gearDown = r.I32();
	return r.Ok() && d.open >= FN_OPEN_NONE && d.open <= FN_OPEN_FUNCTION;
}

constexpr size_t MIN_WORK_BYTES = 4 + 4 * 4 + 4 + 4 + 8 + 4 * 4 + 4 * 7;   // DESIGN: an I32 id, pieces and kind, flags and h, the track

void Put(Writer& w, const WorkSaved& m) {
	w.I32(m.armYaw); w.I32(m.arm); w.I32(m.act); w.I32(m.kind);
	w.Bool(m.armfix); w.Bool(m.prel); w.Bool(m.pspin); w.Bool(m.wcyc); w.F32(m.h);
	const WorkTrack& t = m.w;
	w.Bool(t.hasKey); w.F32(t.key); w.Bool(t.hasVal); w.F32(t.val); w.Bool(t.hasChange); w.F32(t.lastChange); w.Bool(t.armWas);
	w.Bool(t.hasProduct); w.I32(t.product); w.Bool(t.hasRel); w.F32(t.relT0); w.Bool(t.hasLastRel); w.F32(t.lastRel); w.F32(t.prodYaw);
	w.I32(t.state); w.Bool(t.hasTarget); w.I32(t.target); w.F32(t.visible); w.F32(t.yawDeg);
}
bool Get(Reader& r, WorkSaved& m) {
	m.armYaw = r.I32(); m.arm = r.I32(); m.act = r.I32(); m.kind = r.I32();
	m.armfix = r.Bool(); m.prel = r.Bool(); m.pspin = r.Bool(); m.wcyc = r.Bool(); m.h = r.F32();
	WorkTrack& t = m.w;
	t.hasKey = r.Bool(); t.key = r.F32(); t.hasVal = r.Bool(); t.val = r.F32(); t.hasChange = r.Bool(); t.lastChange = r.F32(); t.armWas = r.Bool();
	t.hasProduct = r.Bool(); t.product = r.I32(); t.hasRel = r.Bool(); t.relT0 = r.F32(); t.hasLastRel = r.Bool(); t.lastRel = r.F32(); t.prodYaw = r.F32();
	t.state = r.I32(); t.hasTarget = r.Bool(); t.target = r.I32(); t.visible = r.F32(); t.yawDeg = r.F32();
	return r.Ok() && m.armYaw >= -1 && m.arm >= -1 && m.act >= -1 && m.kind >= WKD_NONE && m.kind <= WKD_OTHER
		&& t.state >= 0 && t.state < N_WORK_STATE;
}

// a saved list of looks: the count, then each id (ascending, each once, below idLimit) and its record
template <typename T>
bool GetLooks(Reader& r, size_t minBytes, int32_t idLimit, std::vector<int32_t>& ids, std::vector<T>& items) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, minBytes)) return false;
	ids.assign(n, 0);
	items.assign(n, T());
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || id < 0 || id >= idLimit || (i > 0 && id <= ids[i - 1])) return false;   // ascending, each once
		ids[i] = id;
		if (!Get(r, items[i])) return false;
	}
	return true;
}

} // namespace

void Save(const Saved& s, Writer& w) {
	assert(s.units.size() == s.ids.size());
	w.Bool(s.luaDriven);
	w.I32(s.tickMs);
	w.I32(s.unitCount);
	w.I64(s.ticks);
	Put(w, s.events);
	PutCount(w, s.ids.size());
	for (size_t i = 0; i < s.ids.size(); ++i) {
		w.I32(s.ids[i]);
		Put(w, s.units[i]);
	}
	assert(s.rams.size() == s.ramIds.size());
	PutCount(w, s.ramIds.size());
	for (size_t i = 0; i < s.ramIds.size(); ++i) {
		w.I32(s.ramIds[i]);
		Put(w, s.rams[i]);
	}
	assert(s.radars.size() == s.radarIds.size());
	PutCount(w, s.radarIds.size());
	for (size_t i = 0; i < s.radarIds.size(); ++i) {
		w.I32(s.radarIds[i]);
		Put(w, s.radars[i]);
	}
	assert(s.links.size() == s.linkIds.size());
	PutCount(w, s.linkIds.size());
	for (size_t i = 0; i < s.linkIds.size(); ++i) {
		w.I32(s.linkIds[i]);
		Put(w, s.links[i]);
	}
	assert(s.stages.size() == s.stageIds.size());
	PutCount(w, s.stageIds.size());
	for (size_t i = 0; i < s.stageIds.size(); ++i) {
		w.I32(s.stageIds[i]);
		Put(w, s.stages[i]);
	}
	assert(s.funcs.size() == s.funcIds.size());
	PutCount(w, s.funcIds.size());
	for (size_t i = 0; i < s.funcIds.size(); ++i) {
		w.I32(s.funcIds[i]);
		Put(w, s.funcs[i]);
	}
	assert(s.works.size() == s.workIds.size());
	PutCount(w, s.workIds.size());
	for (size_t i = 0; i < s.workIds.size(); ++i) {
		w.I32(s.workIds[i]);
		Put(w, s.works[i]);
	}
	for (const RamSaved& ram : s.rams) w.Bool(ram.orderedWake);
	for (const RadarSaved& radar : s.radars) w.Bool(radar.scriptWake);
	for (const FuncSaved& func : s.funcs) w.F32(func.d.openS);
}

bool Load(Saved& s, Reader& r, int32_t idLimit, uint32_t version) {
	s = Saved();
	Saved got;
	got.luaDriven = r.Bool();
	got.tickMs = r.I32();
	got.unitCount = r.I32();
	got.ticks = r.I64();
	if (!Get(r, got.events)) return false;
	if (got.events.size() % EVENT_SIZE != 0 || got.events.size() > MAX_EVENTS) return false;
	size_t n = 0;
	if (!GetCount(r, n, MOST, MIN_UNIT_BYTES)) return false;
	got.ids.assign(n, 0);
	got.units.assign(n, UnitState());
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || id < 0 || id >= idLimit || (i > 0 && id <= got.ids[i - 1])) return false;   // ascending, each once
		got.ids[i] = id;
		if (!Get(r, got.units[i], version)) return false;
	}
	if (version >= 2) {   // DESIGN: the save version that added the ram looks
		if (!GetLooks(r, MIN_RAM_BYTES, idLimit, got.ramIds, got.rams)) return false;
		if (!GetLooks(r, MIN_RADAR_BYTES, idLimit, got.radarIds, got.radars)) return false;
	}
	if (version >= 3) {   // DESIGN: the save version that added the link looks
		if (!GetLooks(r, MIN_LINK_BYTES, idLimit, got.linkIds, got.links)) return false;
	}
	if (version >= 4) {   // DESIGN: the save version that added the build stages
		if (!GetLooks(r, MIN_STAGE_BYTES, idLimit, got.stageIds, got.stages)) return false;
	}
	if (version >= 5) {   // DESIGN: the save version that added the function parts
		if (!GetLooks(r, MIN_FUNC_BYTES, idLimit, got.funcIds, got.funcs)) return false;
	}
	if (version >= 6) {   // DESIGN: the save version that added the work block
		if (!GetLooks(r, MIN_WORK_BYTES, idLimit, got.workIds, got.works)) return false;
	}
	if (version >= 7) {   // DESIGN: earlier native rams have no Lua wake ticket
		for (RamSaved& ram : got.rams) ram.orderedWake = r.Bool();
	}
	if (version >= 8) {   // DESIGN: earlier native radars have no Lua wake driver
		for (RadarSaved& radar : got.radars) radar.scriptWake = r.Bool();
	}
	if (version >= 11) {   // DESIGN: earlier doors open over the shared default
		for (FuncSaved& func : got.funcs) func.d.openS = r.F32();
	}
	if (!r.Ok()) return false;
	s = std::move(got);
	return true;
}

} // namespace KT1::Core::UnitAnim
