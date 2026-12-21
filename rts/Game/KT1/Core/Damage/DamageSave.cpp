/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core: what a saved game keeps of system Damage (DamageSave.h). No engine include.

#include "Game/KT1/Core/Damage/DamageSave.h"

namespace KT1::Core::Damage {

namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t MOST = 1u << 22;     // DESIGN: far above any list Damage keeps (units, projectiles, pulses)
constexpr size_t ID_BYTES = 4;        // DESIGN: an I32
constexpr size_t HURT_BYTES = 27;     // DESIGN: a hurt slot as written below (id, HitResult, KillRecord)
constexpr size_t SHOT_BYTES = 11;     // DESIGN: ShotMemory with no units hit
constexpr size_t DOT_BYTES = 33;      // DESIGN: DotPulse as written below
constexpr size_t STAGE_BYTES = 34;    // DESIGN: PatternPulse as written below
constexpr size_t PARENT_BYTES = 20;   // DESIGN: SplitParent as written below (incl. stage, seenStep)
constexpr size_t CHILD_BYTES = 16;    // DESIGN: SplitChild (with its share)
constexpr size_t MARK_BYTES = 72;     // DESIGN: a marked slot as written below
constexpr size_t QUEUED_BYTES = 29;   // DESIGN: QueuedBlast as written below
constexpr size_t RECORD_BYTES = 41;   // DESIGN: BlastRecord with no hits
constexpr size_t VICTIM_BYTES = 16;   // DESIGN: BlastVictim
constexpr size_t DEAD_BYTES = 8;      // DESIGN: a deadDef pair
constexpr int AXES = 3;               // DESIGN: x, y, z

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

bool InUnits(int32_t id, const SaveLimits& l) { return id >= 0 && id < l.maxUnits; }
bool UnitOrNone(int32_t id, const SaveLimits& l) { return id == NONE || InUnits(id, l); }
bool InWeapons(int32_t id, const SaveLimits& l) { return id >= 0 && id < l.weaponDefs; }
bool DefOrNone(int32_t id, const SaveLimits& l) { return id == NONE || (id >= 0 && id < l.unitDefs); }

void PutPos(Writer& w, const float (&p)[3]) { for (int i = 0; i < AXES; ++i) w.F32(p[i]); }
void GetPos(Reader& r, float (&p)[3]) { for (int i = 0; i < AXES; ++i) p[i] = r.F32(); }

void PutKind(Writer& w, BlastKind k) { w.U8(static_cast<uint8_t>(k)); }
bool GetKind(Reader& r, BlastKind& k) {
	const uint8_t v = r.U8();
	if (v > static_cast<uint8_t>(BlastKind::Landed)) return false;
	k = static_cast<BlastKind>(v);
	return true;
}

void PutEnd(Writer& w, Projectiles::HitEnd e) { w.U8(static_cast<uint8_t>(e.struck)); w.U8(static_cast<uint8_t>(e.cause)); }
bool GetEnd(Reader& r, Projectiles::HitEnd& e) {
	const uint8_t struck = r.U8(), cause = r.U8();
	if (struck > static_cast<uint8_t>(Projectiles::Struck::Shot) || cause > static_cast<uint8_t>(Projectiles::EndCause::Removed)) return false;
	e.struck = static_cast<Projectiles::Struck>(struck);
	e.cause = static_cast<Projectiles::EndCause>(cause);
	return true;
}

// ---- DamageState ----------------------------------------------------------------------------------------------------

void Put(Writer& w, const HitResult& h) { w.F32(h.damage); w.F32(h.impulse); w.Bool(h.paralyzer); w.U8(h.rules); }
bool Get(Reader& r, HitResult& h) {
	h.damage = r.F32(); h.impulse = r.F32();
	if (!GetBool(r, h.paralyzer)) return false;
	h.rules = r.U8();
	return r.Ok();
}

void Put(Writer& w, const KillRecord& k) { w.Bool(k.set); w.F32(k.amount); w.F32(k.before); w.F32(k.max); }
bool Get(Reader& r, KillRecord& k) {
	if (!GetBool(r, k.set)) return false;
	k.amount = r.F32(); k.before = r.F32(); k.max = r.F32();
	return r.Ok();
}

// a list kept in ascending projectile id: each id at least 0 and above the one before
bool Ascending(int32_t id, int32_t& last) {
	if (id < 0 || id <= last) return false;
	last = id;
	return true;
}

void Put(Writer& w, const DotPulse& p) {
	w.I32(p.atStep); w.I32(p.unit); w.I32(p.weaponDef); w.I32(p.attacker); w.Bool(p.area); PutPos(w, p.pos); w.F32(p.amount);
}
bool Get(Reader& r, DotPulse& p, const SaveLimits& l) {
	p.atStep = r.I32(); p.unit = r.I32(); p.weaponDef = r.I32(); p.attacker = r.I32();
	if (!GetBool(r, p.area)) return false;
	GetPos(r, p.pos);
	p.amount = r.F32();
	return r.Ok() && InUnits(p.unit, l) && InWeapons(p.weaponDef, l) && UnitOrNone(p.attacker, l);
}

void Put(Writer& w, const PatternPulse& p) {
	w.I32(p.atStep); w.I32(p.weaponDef); w.I32(p.attacker); PutPos(w, p.pos); w.F32(p.radius); w.F32(p.amount);
	PutEnd(w, p.end);
}
bool Get(Reader& r, PatternPulse& p, const SaveLimits& l) {
	p.atStep = r.I32(); p.weaponDef = r.I32(); p.attacker = r.I32();
	GetPos(r, p.pos);
	p.radius = r.F32(); p.amount = r.F32();
	if (!GetEnd(r, p.end)) return false;
	return r.Ok() && InWeapons(p.weaponDef, l) && UnitOrNone(p.attacker, l);
}

// ---- BlastState -----------------------------------------------------------------------------------------------------

void Put(Writer& w, const QueuedBlast& q) {
	w.I32(q.atStep); w.I32(q.unit); w.I32(q.unitDef); w.I32(q.team); PutPos(w, q.pos); PutKind(w, q.kind);
}
bool Get(Reader& r, QueuedBlast& q, const SaveLimits& l) {
	q.atStep = r.I32(); q.unit = r.I32(); q.unitDef = r.I32(); q.team = r.I32();
	GetPos(r, q.pos);
	if (!GetKind(r, q.kind)) return false;
	return r.Ok() && InUnits(q.unit, l) && DefOrNone(q.unitDef, l) && q.team >= NONE;
}

void Put(Writer& w, const BlastRecord& b) {
	w.I32(b.step); w.I32(b.unit); w.I32(b.unitDef); w.I32(b.team); PutKind(w, b.kind); PutPos(w, b.pos);
	w.F32(b.radius); w.F32(b.damage);
	PutCount(w, b.hits.size());
	for (const BlastVictim& v : b.hits) { w.I32(v.unit); w.I32(v.team); w.F32(v.distance); w.F32(v.amount); }
}
bool Get(Reader& r, BlastRecord& b, const SaveLimits& l) {
	b.step = r.I32(); b.unit = r.I32(); b.unitDef = r.I32(); b.team = r.I32();
	if (!GetKind(r, b.kind)) return false;
	GetPos(r, b.pos);
	b.radius = r.F32(); b.damage = r.F32();
	if (!r.Ok() || !UnitOrNone(b.unit, l) || !DefOrNone(b.unitDef, l) || b.team < NONE) return false;
	size_t n = 0;
	if (!GetCount(r, n, VICTIM_BYTES)) return false;
	b.hits.assign(n, {});
	for (BlastVictim& v : b.hits) {
		v.unit = r.I32(); v.team = r.I32(); v.distance = r.F32(); v.amount = r.F32();
		if (!r.Ok() || !InUnits(v.unit, l) || v.team < NONE) return false;
	}
	return r.Ok();
}

template<typename T, typename F>
bool GetList(Reader& r, std::vector<T>& out, size_t each, F&& get) {
	size_t n = 0;
	if (!GetCount(r, n, each)) return false;
	out.assign(n, T{});
	for (T& x : out)
		if (!get(x)) return false;
	return r.Ok();
}

} // namespace

void SaveDamage(const DamageState& s, Writer& w) {
	w.I32(s.hurt.Capacity());
	PutCount(w, static_cast<size_t>(s.hurt.Size()));
	const auto ids = s.hurt.SlotIds();                       // slot order: the load gives every id the same slot
	for (size_t i = 0; i < ids.size(); ++i) {
		const DenseIndex::Slot slot = static_cast<DenseIndex::Slot>(i);
		w.I32(ids[i]);
		Put(w, s.lastHit[slot]);
		Put(w, s.lastKill[slot]);
	}
	PutCount(w, s.shots.size());
	for (const ShotMemory& m : s.shots) {
		w.I32(m.projectile); w.Bool(m.first); w.Bool(m.dot);
		PutCount(w, m.hit.size());
		for (const int32_t u : m.hit) w.I32(u);
		w.Bool(m.impact);
		if (m.impact) { w.F32(m.at[0]); w.F32(m.at[1]); w.F32(m.at[2]); }
	}
	PutCount(w, s.dots.size());
	for (const DotPulse& p : s.dots) Put(w, p);
	PutCount(w, s.stages.size());
	for (const PatternPulse& p : s.stages) Put(w, p);
	PutCount(w, s.parents.size());
	for (const SplitParent& p : s.parents) { w.I32(p.projectile); w.I32(p.weaponDef); w.I32(p.owner); w.I32(p.stage); w.I32(p.seenStep); }
	PutCount(w, s.children.size());
	for (const SplitChild& c : s.children) { w.I32(c.projectile); w.I32(c.weaponDef); w.I32(c.bornStep); w.F32(c.share); }
	w.I32(s.splits);
}

bool LoadDamage(DamageState& s, Reader& r, const SaveLimits& l) {
	if (s.hurt.Size() != 0 || !s.shots.empty() || !s.dots.empty() || !s.stages.empty() || !s.parents.empty() || !s.children.empty())
		return false;                                                                  // not fresh from Init
	if (r.I32() != s.hurt.Capacity() || !r.Ok() || s.hurt.Capacity() != l.maxUnits) return false;
	size_t n = 0;
	if (!GetCount(r, n, HURT_BYTES)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !s.hurt.InRange(id) || s.hurt.Has(id)) return false;
		const DenseIndex::Slot slot = s.hurt.Add(id);
		if (slot != static_cast<DenseIndex::Slot>(i)) return false;
		if (!Get(r, s.lastHit[slot]) || !Get(r, s.lastKill[slot])) return false;
	}
	int32_t last = NONE;
	if (!GetList(r, s.shots, SHOT_BYTES, [&](ShotMemory& m) {
		m.projectile = r.I32();
		if (!r.Ok() || !Ascending(m.projectile, last) || !GetBool(r, m.first) || !GetBool(r, m.dot)) return false;
		size_t k = 0;
		if (!GetCount(r, k, ID_BYTES)) return false;
		m.hit.assign(k, NONE);
		for (int32_t& u : m.hit) {
			u = r.I32();
			if (!r.Ok() || !InUnits(u, l)) return false;
		}
		if (!GetBool(r, m.impact)) return false;
		if (m.impact) { m.at[0] = r.F32(); m.at[1] = r.F32(); m.at[2] = r.F32(); }
		return r.Ok();
	})) return false;
	if (!GetList(r, s.dots, DOT_BYTES, [&](DotPulse& p) { return Get(r, p, l); })) return false;
	if (!GetList(r, s.stages, STAGE_BYTES, [&](PatternPulse& p) { return Get(r, p, l); })) return false;
	last = NONE;
	if (!GetList(r, s.parents, PARENT_BYTES, [&](SplitParent& p) {
		p.projectile = r.I32(); p.weaponDef = r.I32(); p.owner = r.I32(); p.stage = r.I32(); p.seenStep = r.I32();
		return r.Ok() && Ascending(p.projectile, last) && InWeapons(p.weaponDef, l) && UnitOrNone(p.owner, l) && (p.stage == 0 || p.stage == 1) && p.seenStep >= -1;
	})) return false;
	last = NONE;
	if (!GetList(r, s.children, CHILD_BYTES, [&](SplitChild& c) {
		c.projectile = r.I32(); c.weaponDef = r.I32(); c.bornStep = r.I32(); c.share = r.F32();
		return r.Ok() && Ascending(c.projectile, last) && InWeapons(c.weaponDef, l) && c.share >= -1.0f;
	})) return false;
	s.splits = r.I32();
	s.inDot = s.inSplash = s.inStage = false;                                         // within one call only
	return r.Ok() && s.splits >= 0;
}

void SaveBlast(const BlastState& s, Writer& w) {
	w.I32(s.marked.Capacity());
	PutCount(w, static_cast<size_t>(s.marked.Size()));
	const auto ids = s.marked.SlotIds();                     // slot order, as the hurt index
	for (size_t i = 0; i < ids.size(); ++i) {
		const DenseIndex::Slot slot = static_cast<DenseIndex::Slot>(i);
		w.I32(ids[i]);
		w.I32(s.crashingSince[slot]);
		const AirFallState& a = s.airFall[slot];
		w.I32(a.from); w.I32(a.team); w.I32(a.contact); w.F32(a.shielded); w.Bool(a.bounced); PutPos(w, a.prevPos);
		const CrashKill& k = s.crashKill[slot];
		w.Bool(k.set); w.I32(k.attacker); w.I32(k.team); w.I32(k.step);
		const CrashContact& c = s.crashContact[slot];
		w.Bool(c.set); w.I32(c.step); w.I32(c.from); PutPos(w, c.pos);
		w.U8(s.noBlast[slot]);
	}
	PutCount(w, static_cast<size_t>(s.falling.Size()));
	for (const int32_t u : s.falling) w.I32(u);
	PutCount(w, s.beats.size());
	for (const QueuedBlast& q : s.beats) Put(w, q);
	PutCount(w, s.falls.size());
	for (const QueuedBlast& q : s.falls) Put(w, q);
	Put(w, s.lastBlast);
	PutCount(w, s.log.size());
	for (const BlastRecord& b : s.log) Put(w, b);
	w.Bool(s.keepLog);
	w.I32(s.work);
}

bool LoadBlast(BlastState& s, Reader& r, const SaveLimits& l) {
	if (s.marked.Size() != 0 || !s.falling.Empty() || !s.giants.Empty() || !s.beats.empty() || !s.falls.empty() || !s.log.empty()) return false;
	if (r.I32() != s.marked.Capacity() || !r.Ok() || s.marked.Capacity() != l.maxUnits) return false;
	size_t n = 0;
	if (!GetCount(r, n, MARK_BYTES)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !s.marked.InRange(id) || s.marked.Has(id)) return false;
		const DenseIndex::Slot slot = s.marked.Add(id);
		if (slot != static_cast<DenseIndex::Slot>(i)) return false;
		s.crashingSince[slot] = r.I32();
		AirFallState& a = s.airFall[slot];
		a.from = r.I32(); a.team = r.I32(); a.contact = r.I32(); a.shielded = r.F32();
		if (!GetBool(r, a.bounced)) return false;
		GetPos(r, a.prevPos);
		CrashKill& k = s.crashKill[slot];
		if (!GetBool(r, k.set)) return false;
		k.attacker = r.I32(); k.team = r.I32(); k.step = r.I32();
		CrashContact& c = s.crashContact[slot];
		if (!GetBool(r, c.set)) return false;
		c.step = r.I32(); c.from = r.I32(); GetPos(r, c.pos);
		const uint8_t noBlast = r.U8();
		if (!r.Ok() || noBlast > 1 || !UnitOrNone(k.attacker, l)) return false;
		s.noBlast[slot] = noBlast;
	}
	if (!GetCount(r, n, ID_BYTES)) return false;
	int32_t last = NONE;
	for (size_t i = 0; i < n; ++i) {
		const int32_t u = r.I32();
		if (!r.Ok() || u <= last || !s.marked.Has(u)) return false;                  // ascending, and a falling unit is marked
		last = u;
		s.falling.Insert(u);
	}
	const auto marks = s.marked.SlotIds();
	for (size_t i = 0; i < marks.size(); ++i) {                                     // DS-000022: giants are derived, not saved
		const DenseIndex::Slot slot = static_cast<DenseIndex::Slot>(i);
		const int32_t id = marks[i];
		if (s.crashingSince[slot] != NONE && !s.falling.Contains(id)) s.giants.Insert(id);
	}
	if (!GetList(r, s.beats, QUEUED_BYTES, [&](QueuedBlast& q) { return Get(r, q, l); })) return false;
	if (!GetList(r, s.falls, QUEUED_BYTES, [&](QueuedBlast& q) { return Get(r, q, l); })) return false;
	if (!Get(r, s.lastBlast, l)) return false;
	if (!GetList(r, s.log, RECORD_BYTES, [&](BlastRecord& b) { return Get(r, b, l); })) return false;
	if (!GetBool(r, s.keepLog)) return false;
	s.work = r.I32();
	return r.Ok() && s.work >= 0;
}

void SaveAdapter(const AdapterSave& a, Writer& w) {
	w.Bool(a.driven); w.Bool(a.luaLog); w.Bool(a.hooked);
	for (const int32_t ref : a.hooks) w.I32(ref);
	PutCount(w, a.deadDef.size());
	for (const auto& [unit, def] : a.deadDef) { w.I32(unit); w.I32(def); }
	w.I32(a.asked);
}

bool LoadAdapter(AdapterSave& a, Reader& r, const SaveLimits& l) {
	if (!GetBool(r, a.driven) || !GetBool(r, a.luaLog) || !GetBool(r, a.hooked)) return false;
	for (int32_t& ref : a.hooks) ref = r.I32();
	size_t n = 0;
	if (!GetCount(r, n, DEAD_BYTES)) return false;
	a.deadDef.assign(n, {NONE, NONE});
	int32_t last = NONE;
	for (auto& [unit, def] : a.deadDef) {
		unit = r.I32(); def = r.I32();
		if (!r.Ok() || !InUnits(unit, l) || unit <= last || !DefOrNone(def, l)) return false;
		last = unit;
	}
	a.asked = r.I32();
	return r.Ok() && a.asked >= 0;
}

void SaveAll(const DamageState& damage, const BlastState& blast, const AdapterSave& adapter, Writer& out) {
	SaveDamage(damage, out);
	SaveBlast(blast, out);
	SaveAdapter(adapter, out);
}

bool LoadAll(DamageState& damage, BlastState& blast, AdapterSave& adapter, Reader& in, const SaveLimits& limits) {
	return LoadDamage(damage, in, limits) && LoadBlast(blast, in, limits) && LoadAdapter(adapter, in, limits) && in.Ok() && in.AtEnd();
}

} // namespace KT1::Core::Damage
