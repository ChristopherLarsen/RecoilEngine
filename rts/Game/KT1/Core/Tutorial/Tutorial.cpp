/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: see Tutorial.h.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Tutorial/Tutorial.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Tutorial {

namespace {
constexpr float EDGE = 64;                // DESIGN: elmos kept from the map's edge
constexpr float ANGLE = 0.5236f;          // DESIGN: 30 degrees
constexpr float NEAR_ANGLE = 1.0f;        // DESIGN: where the extractor's ring goes on a map without points
constexpr int TRIES = 12;                 // DESIGN: directions tried for a dry place
constexpr float UNIT_GAP = 56, TARGET_GAP = 70;   // DESIGN: elmos between units placed in a row
constexpr float ARRIVE = 70;              // DESIGN: the default radius of "arrive"
constexpr int32_t QUIT_AFTER = 2;         // DESIGN: seconds after the end
constexpr int32_t RESTART = 1, RESTORED = 2, SKIPPED = 3;   // DESIGN: the interface's texts

float Length(float x, float z) { return std::sqrt(x * x + z * z); }
std::string Join(const std::vector<std::string>& list) {
	std::string out;
	for (const std::string& v : list) out += (out.empty() ? "" : ",") + v;
	return out;
}
std::string N(int32_t v) { return std::to_string(v); }
} // namespace

const Step* Director::Current() const {
	return st.step >= 1 && st.step <= static_cast<int32_t>(s.steps.size()) ? &s.steps[static_cast<size_t>(st.step) - 1] : nullptr;
}

void Director::Notify(int32_t code) {
	st.notices = st.notices + 1;
	w.Param("tut_msg", static_cast<float>(code));
	w.Param("tut_msg_rev", static_cast<float>(st.notices));
}

Pos Director::Clamp(float x, float z) const {
	return {std::max(EDGE, std::min(s.mapX - EDGE, x)), std::max(EDGE, std::min(s.mapZ - EDGE, z))};
}

Pos Director::Toward() const {   // from the start towards the middle of the map, length 1
	const float dx = s.mapX / 2 - st.startX, dz = s.mapZ / 2 - st.startZ;   // DESIGN: the middle
	const float d = Length(dx, dz);
	if (d < 1) return {1, 0};
	return {dx / d, dz / d};
}

// a land place at `dist` from the start, `angle` off the way to the middle; other angles when wet
Pos Director::Spot(float dist, float angle) const {
	const Pos u = Toward();
	for (int k = 0; k < TRIES; ++k) {
		const float side = k % 2 == 0 ? 1.0f : -1.0f;   // DESIGN: both sides in turn
		const float a = angle + side * static_cast<float>((k + 1) / 2) * ANGLE;   // DESIGN: both sides in turn
		float c = 1, n = 0;
		w.Turn(a, c, n);
		const Pos p = Clamp(st.startX + (u.x * c - u.z * n) * dist, st.startZ + (u.x * n + u.z * c) * dist);
		if (w.Height(p.x, p.z) > 0) return p;
	}
	return Clamp(st.startX + u.x * dist, st.startZ + u.z * dist);
}

std::optional<Pos> Director::Mex() const {
	std::optional<Pos> best;
	float bestD = 0;
	for (const Pos& p : w.MexPoints()) {
		const float d = Length(p.x - st.startX, p.z - st.startZ);
		if (d < s.values.mexMinDist || (best && !(d < bestD))) continue;
		best = p;
		bestD = d;
	}
	return best;
}

void Director::KillTargets() {
	const std::vector<int32_t> ids = st.targets;
	for (const int32_t u : ids)
		if (std::binary_search(st.targets.begin(), st.targets.end(), u)) w.Kill(u);
}

void Director::SpawnTargets() {
	KillTargets();
	st.targets.clear();
	const Pos p = Spot(s.values.targetDist, 0);
	for (int32_t i = 0; i < s.values.targetCount; ++i) {
		const Pos at = Clamp(p.x + static_cast<float>(i) * TARGET_GAP, p.z);
		const int32_t u = w.Create(s.values.targetUnit, at.x, at.z, st.enemy);
		if (u == NONE) continue;
		st.targets.insert(std::upper_bound(st.targets.begin(), st.targets.end(), u), u);
		w.HoldFire(u);   // a lesson, not a threat
	}
	w.Log("practice targets: " + N(static_cast<int32_t>(st.targets.size())) + " for team " + N(st.enemy));
}

void Director::Publish() {
	const float gone = NONE;
	w.Param("tut_wx", st.ring.on ? st.ring.x : gone);
	w.Param("tut_wz", st.ring.on ? st.ring.z : gone);
	w.Param("tut_wr", st.ring.on ? st.ring.r : 0);
}

void Director::PlaceRing(const Step& step) {
	const float radius = s.values.ringRadius;
	if (step.ring == "marker") {
		const Pos p = Spot(s.values.markerDist, ANGLE);
		SetRing(p.x, p.z, step.radius.value_or(radius));
		st.at = st.ring;
	} else if (step.ring == "mex") {
		std::optional<Pos> p = Mex();
		if (!p) p = Spot(s.values.nearDist, NEAR_ANGLE);
		SetRing(p->x, p->z, radius);
	} else if (step.ring == "targets") {
		SpawnTargets();
		float x = 0, z = 0, n = 0;
		for (const int32_t u : st.targets) {
			Pos p;
			if (!w.Place(u, p)) continue;
			x = x + p.x;
			z = z + p.z;
			n = n + 1;
		}
		if (n > 0) SetRing(x / n, z / n, radius * 2);   // DESIGN: twice as wide
	}
}

void Director::Finish() {
	st.protect = false;
	w.Param("tut_done", 1);
	st.ring = {};
	Publish();
	const int32_t steps = static_cast<int32_t>(s.steps.size()), done = static_cast<int32_t>(st.order.size());
	w.Log("tutorial finished: " + N(steps) + " steps, " + N(st.skips) + " skipped, order=" + Join(st.order));
	std::vector<std::string> ids;
	for (const Step& step : s.steps) ids.push_back(step.id);
	w.Log(std::string("ACCEPT ") + (st.order == ids ? "PASS" : "FAIL") + ": " + N(done) + " of " + N(steps) + " steps in order, " + N(st.skips) +
		" skipped, " + N(done - st.skips) + " completed by play");
	st.quitAt = st.stepFrame + QUIT_AFTER * s.fps;
}

void Director::Enter(int32_t i) {
	st.step = i;
	st.stepFrame = w.Frame();
	st.seen.clear();
	w.Param("tut_step", static_cast<float>(i));
	const Step* step = Current();
	if (step == nullptr) {
		Finish();
		return;
	}
	st.ring = {};
	PlaceRing(*step);
	Publish();
	if (step->metal) w.Grant(st.team, true, *step->metal);
	if (step->energy) w.Grant(st.team, false, *step->energy);
	w.Log("step " + N(i) + " " + step->id + " enter f=" + N(st.stepFrame));
}

void Director::Complete(How how) {
	const Step& step = *Current();
	if (how == How::Skip) st.skips = st.skips + 1;
	st.order.push_back(step.id);
	w.Log("step " + N(st.step) + " " + step.id + " " + (how == How::Skip ? "SKIPPED" : "complete") + " f=" + N(w.Frame()));
	Enter(st.step + 1);
}

void Director::Skip(const Step& step) {
	for (const Give& g : step.gives) {
		if (w.Built(st.team, g.unit) >= g.count) continue;
		Pos p = Clamp(st.startX + g.dx.value_or(s.values.nearDist), st.startZ + g.dz);
		if (g.mex && st.ring.on) p = {st.ring.x, st.ring.z};
		for (int32_t i = 0; i < g.count; ++i) {
			const Pos at = Clamp(p.x + static_cast<float>(i) * UNIT_GAP, p.z);
			w.Create(g.unit, at.x, at.z, st.team);
		}
	}
	if (step.kind == "kill") KillTargets();
}

void Director::Back(const Need& need) {
	int32_t j = 0;
	for (size_t i = 0; i < s.steps.size() && j == 0; ++i) if (s.steps[i].id == need.back) j = static_cast<int32_t>(i) + 1;
	if (j == 0 || j >= st.step) return;
	w.Log("restart: back to step " + N(j) + " " + need.back + " (" + need.unit + " lost)");
	if (static_cast<int32_t>(st.order.size()) >= j) st.order.resize(static_cast<size_t>(j) - 1);
	Notify(RESTART);
	Enter(j);
}

bool Director::Seen(const std::string& event) const { return std::find(st.seen.begin(), st.seen.end(), event) != st.seen.end(); }

bool Director::Satisfied(const Step& step) const {
	if (step.kind == "ack") return Seen("ack");
	if (step.kind == "client") return std::all_of(step.events.begin(), step.events.end(), [this](const std::string& e) { return Seen(e); });
	if (step.kind == "arrive") {
		const int32_t c = w.Command(st.team);
		Pos p;
		if (c == NONE || step.ring != "marker" || !w.Place(c, p)) return false;
		const float dx = p.x - st.at.x, dz = p.z - st.at.z, r = step.radius.value_or(ARRIVE);
		return dx * dx + dz * dz <= r * r;
	}
	if (step.kind == "built") return w.Built(st.team, step.unit) >= step.n;
	return step.kind == "kill" && st.targets.empty();
}

void Director::Ready(int32_t team, int32_t enemy) {
	st = {};
	st.team = team;
	st.enemy = enemy;
	w.Param("tut_total", static_cast<float>(s.steps.size()));
	w.Param("tut_step", 0);
	w.Param("tut_active", 1);
	w.Param("tut_done", 0);
	w.Param("tut_msg_rev", 0);
	Publish();
	w.Log("director ready: team " + N(team) + ", enemy team " + N(enemy) + ", " + N(static_cast<int32_t>(s.steps.size())) + " steps");
}

void Director::Begin(float x, float z) {
	st.startX = x;
	st.startZ = z;
	Enter(1);
}

const Step* Director::Checked(int32_t f) const { return st.active && f % s.values.checkEvery == 0 ? Current() : nullptr; }

bool Director::Frame(int32_t f) {
	if (!st.active) return false;
	const bool over = st.quitAt != NONE && f >= st.quitAt;
	if (over) st.quitAt = NONE;
	const Step* step = Checked(f);
	if (step == nullptr) return over;
	for (const Need& need : step->needs)
		if (w.Built(st.team, need.unit) < need.n) {
			Back(need);
			return over;
		}
	if (Satisfied(*step)) Complete(How::Done);
	return over;
}

void Director::Destroyed(int32_t unit, int32_t team, const std::string& command) {
	st.targets.erase(std::remove(st.targets.begin(), st.targets.end(), unit), st.targets.end());
	if (!Shields(team, !command.empty())) return;
	// at once: a lost command unit ends the match at the next test of its end
	w.Create(command, st.startX, st.startZ, st.team);
	w.Log("command unit restored f=" + N(w.Frame()));
	Notify(RESTORED);
}

void Director::Message(const std::string& what) {
	constexpr size_t EVENT = 3;   // DESIGN: "ev:"
	if (!st.active) return;
	if (what == "ack" || what.compare(0, EVENT, "ev:") == 0) {
		const std::string event = what == "ack" ? what : what.substr(EVENT);
		if (!Seen(event)) st.seen.push_back(event);
	} else if (what == "skip") {
		const Step* step = Current();
		if (step == nullptr) return;
		Skip(*step);
		Notify(SKIPPED);
		Complete(How::Skip);
	} else if (what == "end") {
		st.active = false;
		st.protect = false;
		w.Param("tut_active", 0);
		st.ring = {};
		Publish();
		w.Log("tutorial left at step " + N(st.step) + " f=" + N(w.Frame()));
	}
}

} // namespace KT1::Core::Tutorial
