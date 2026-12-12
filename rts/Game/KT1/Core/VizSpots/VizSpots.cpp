/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/VizSpots/VizSpots.h"

#include <algorithm>

namespace KT1::Core::VizSpots {

int32_t SpotBook::Add(int32_t team, float x, float z, float radius, int32_t step, int32_t lifeSteps) {
	Spot s;
	s.id = nextId++;
	s.team = team; s.x = x; s.z = z; s.radius = radius;
	s.endStep = lifeSteps > 0 ? step + lifeSteps : FOREVER;
	spots.push_back(s);
	return s.id;
}

bool SpotBook::Remove(int32_t id) {
	const auto it = std::find_if(spots.begin(), spots.end(), [id](const Spot& s) { return s.id == id; });
	if (it == spots.end()) return false;
	spots.erase(it);
	return true;
}

const Spot* SpotBook::Find(int32_t id) const {
	const auto it = std::find_if(spots.begin(), spots.end(), [id](const Spot& s) { return s.id == id; });
	return it == spots.end() ? nullptr : &*it;
}

bool SpotBook::Move(int32_t id, float x, float z) {
	const Spot* c = Find(id);
	if (!c) return false;
	Spot* s = const_cast<Spot*>(c);
	s->x = x; s->z = z;
	return true;
}

bool SpotBook::SetEnabled(int32_t id, bool on) {
	const Spot* c = Find(id);
	if (!c) return false;
	const_cast<Spot*>(c)->enabled = on;
	return true;
}

void SpotBook::Expire(int32_t step) {
	spots.erase(std::remove_if(spots.begin(), spots.end(),
		[step](const Spot& s) { return s.endStep != FOREVER && step >= s.endStep; }), spots.end());
}

int32_t SpotBook::CountEnabled() const {
	return static_cast<int32_t>(std::count_if(spots.begin(), spots.end(), [](const Spot& s) { return s.enabled; }));
}

int32_t SpotBook::OnUnitDeath(int32_t team, float x, float z, float radius, int32_t step, int32_t durationSteps) {
	if (durationSteps <= 0 || radius <= 0) return NO_SPOT;
	return Add(team, x, z, radius, step, durationSteps);
}

void SpotBook::Save(Registry::Writer& w) const {
	w.I32(nextId);
	w.U32(static_cast<uint32_t>(spots.size()));
	for (const Spot& s : spots) {
		w.I32(s.id); w.I32(s.team); w.F32(s.x); w.F32(s.z); w.F32(s.radius); w.I32(s.endStep); w.Bool(s.enabled);
	}
}

bool SpotBook::Load(Registry::Reader& r) {
	nextId = r.I32();
	const uint32_t n = r.U32();
	if (!r.Fits(n, 25)) return false;
	spots.assign(n, Spot());
	for (Spot& s : spots) {
		s.id = r.I32(); s.team = r.I32(); s.x = r.F32(); s.z = r.F32(); s.radius = r.F32(); s.endStep = r.I32();
		s.enabled = r.Bool();
	}
	return r.Ok();
}

void RemoteViewer::Show(SpotBook& book, const RemoteConfig& cfg, int32_t team, int32_t step) {
	vx = px; vz = pz; known = true;
	if (spot != NO_SPOT && book.Find(spot)) {
		book.Move(spot, vx, vz);
		book.SetEnabled(spot, true);
	} else {
		spot = book.Add(team, vx, vz, cfg.radius, step, FOREVER);
	}
	live = true;
}

RemoteWant RemoteViewer::Step(SpotBook& book, const RemoteConfig& cfg, int32_t team, int32_t step, const RemoteInput& in) {
	if (!in.alive) {                       // a dead structure takes its view with it
		if (spot != NO_SPOT) book.Remove(spot);
		spot = NO_SPOT; pending = live = known = false; rechargeLeft = 0;
		return RemoteWant::None;
	}
	if (in.hasRequest) { px = in.reqX; pz = in.reqZ; pending = true; }   // a second choice replaces the first
	if (pending && in.initialPaid) {
		pending = false;
		if (in.switchedOn && rechargeLeft == 0) Show(book, cfg, team, step);
		else known = true, vx = px, vz = pz;   // place kept; shown when the switch and recharge allow
	}
	if (!in.switchedOn) {
		if (spot != NO_SPOT) book.SetEnabled(spot, false);
		live = false;
	} else if (known && !live && rechargeLeft == 0) {
		Show(book, cfg, team, step);        // switched back on, place still known
	}
	if (live && !in.upkeepMet) {            // upkeep short: off until the recharge is over
		book.SetEnabled(spot, false);
		live = false;
		rechargeLeft = cfg.reactivateSteps;
	} else if (rechargeLeft > 0 && in.switchedOn && --rechargeLeft == 0 && known) {
		Show(book, cfg, team, step);
	}
	return pending ? RemoteWant::PayInitial : RemoteWant::None;
}

void RemoteViewer::Save(Registry::Writer& w) const {
	w.I32(spot); w.Bool(pending); w.Bool(live); w.Bool(known);
	w.F32(px); w.F32(pz); w.F32(vx); w.F32(vz); w.I32(rechargeLeft);
}

bool RemoteViewer::Load(Registry::Reader& r) {
	spot = r.I32(); pending = r.Bool(); live = r.Bool(); known = r.Bool();
	px = r.F32(); pz = r.F32(); vx = r.F32(); vz = r.F32(); rechargeLeft = r.I32();
	return r.Ok() && rechargeLeft >= 0;
}

} // namespace KT1::Core::VizSpots
