/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: see ProjectileSave.h.

#include "Game/KT1/Core/Projectiles/ProjectileSave.h"

namespace KT1::Core::Projectiles {

namespace {

using Registry::Reader;
using Registry::Writer;

void PutV(Writer& w, const V3& v) { w.F32(v.x); w.F32(v.y); w.F32(v.z); }
V3 GetV(Reader& r) {
	V3 v;
	for (float* c : {&v.x, &v.y, &v.z}) *c = r.F32();
	return v;
}
void PutOptV(Writer& w, const std::optional<V3>& v) { w.Bool(v.has_value()); if (v) PutV(w, *v); }
std::optional<V3> GetOptV(Reader& r) { return r.Bool() ? std::optional<V3>(GetV(r)) : std::nullopt; }
void PutOptI(Writer& w, const std::optional<int32_t>& v) { w.Bool(v.has_value()); if (v) w.I32(*v); }
std::optional<int32_t> GetOptI(Reader& r) { return r.Bool() ? std::optional<int32_t>(r.I32()) : std::nullopt; }

void PutFlight(Writer& w, const Flight& f) {
	for (const int32_t v : {f.def, f.created, f.unit, f.wetFrame, f.offsets, f.askAt, f.endAt, f.lostAt}) w.I32(v);
	for (const bool v : {f.wet, f.lost, f.dirOwn, f.terminal}) w.Bool(v);   // terminal: 07-018
	for (const float v : {f.y0, f.extraG, f.airSpeed, f.bx, f.bz, f.launchDist}) w.F32(v);
	for (const auto* v : {&f.aim, &f.point, &f.dir, &f.lastAim, &f.apex}) PutOptV(w, *v);
	PutV(w, f.off);
	PutV(w, f.lastOff);
	for (const auto* v : {&f.nextZig, &f.zigEvery, &f.backFrame}) PutOptI(w, *v);
	for (const auto* v : {&f.zig, &f.peak, &f.minClear, &f.maxDepth, &f.burstAt, &f.turn, &f.accel}) Registry::PutOptional(w, *v);
	for (const int32_t v : {static_cast<int32_t>(f.leg), f.legPart, f.legEnd}) w.I32(v);
	for (const float v : {f.glideTurn, f.glideLeft}) w.F32(v);
	Registry::PutOptional(w, f.top);
}

bool GetFlight(Reader& r, Flight& f, uint32_t version) {
	for (int32_t* v : {&f.def, &f.created, &f.unit, &f.wetFrame, &f.offsets, &f.askAt, &f.endAt, &f.lostAt}) *v = r.I32();
	for (bool* v : {&f.wet, &f.lost, &f.dirOwn, &f.terminal}) *v = r.Bool();
	for (float* v : {&f.y0, &f.extraG, &f.airSpeed, &f.bx, &f.bz, &f.launchDist}) *v = r.F32();
	for (auto* v : {&f.aim, &f.point, &f.dir, &f.lastAim, &f.apex}) *v = GetOptV(r);
	f.off = GetV(r);
	f.lastOff = GetV(r);
	for (auto* v : {&f.nextZig, &f.zigEvery, &f.backFrame}) *v = GetOptI(r);
	for (auto* v : {&f.zig, &f.peak, &f.minClear, &f.maxDepth, &f.burstAt, &f.turn}) *v = Registry::GetOptional(r);
	if (version >= 7) f.accel = Registry::GetOptional(r);
	if (version >= 8) {
		const int32_t leg = r.I32();
		if (leg < 0 || leg > static_cast<int32_t>(Leg::Slow)) return false;
		f.leg = static_cast<Leg>(leg);
		f.legPart = r.I32();
		if (f.legPart < 0) return false;
		f.legEnd = r.I32();
		f.glideTurn = r.F32();
		f.glideLeft = r.F32();
	}
	if (version >= 9) f.top = Registry::GetOptional(r);
	return r.Ok();
}

} // namespace

void SaveProjectiles(const ProjectileState& state, Writer& w) {
	Registry::PutMap(w, state.flights, [&w](const Flight& f) { PutFlight(w, f); });
	Registry::PutMap(w, state.passList, [&w](const Pass& p) {
		w.I32(p.target);
		Registry::PutCount(w, p.list.size());
		for (const int32_t u : p.list) w.I32(u);
	});
	for (const auto* counts : {&state.passes, &state.pins}) Registry::PutMap(w, *counts, [&w](int32_t n) { w.I32(n); });
	Registry::PutMap(w, state.origCollide, [&w](bool on) { w.Bool(on); });
}

bool LoadProjectiles(ProjectileState& state, Reader& r, uint32_t version) {
	// Keep the live maps together until all five have been decoded and validated.
	ProjectileState restored;
	const bool flights = Registry::GetMap(r, restored.flights, [&](int32_t id, Flight& f) {
		return id >= 0 && GetFlight(r, f, version) && Registry::InRange(f.def, state.specs.size()) && state.specs[f.def].flight;
	});
	if (!flights) return false;
	const bool lists = Registry::GetMap(r, restored.passList, [&](int32_t id, Pass& p) {
		p.target = r.I32();
		size_t n = 0;
		if (id < 0 || !Registry::GetCount(r, n)) return false;
		for (size_t i = 0; i < n; ++i) p.list.push_back(r.I32());
		return r.Ok();
	});
	if (!lists) return false;
	for (auto* counts : {&restored.passes, &restored.pins})
		if (!Registry::GetMap(r, *counts, [&](int32_t id, int32_t& n) { n = r.I32(); return id >= 0 && n >= 1; })) return false;
	if (!Registry::GetMap(r, restored.origCollide, [&](int32_t id, bool& on) { on = r.Bool(); return id >= 0; })) return false;
	if (!r.Ok() || !r.AtEnd()) return false;
	state.flights.swap(restored.flights);
	state.FollowedAll();
	state.passList.swap(restored.passList);
	state.passes.swap(restored.passes);
	state.pins.swap(restored.pins);
	state.origCollide.swap(restored.origCollide);
	return true;
}

} // namespace KT1::Core::Projectiles
