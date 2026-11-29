/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: see Capture.h.

#include "Capture.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::BuildSteps {

namespace {

constexpr float NOTHING = 1e-9f;     // DESIGN: the Lua's bound for "complete" and "none left"
constexpr float TIE = 1e-12f;        // DESIGN: the Lua's bound for equal work

} // namespace

void Capture::Init(int32_t maxUnits, int32_t graceSteps) {
	targets.clear();
	of.assign(static_cast<size_t>(maxUnits), -1);
	grace = graceSteps;
}

float Capture::Full() { return 1.0f - NOTHING; }

float Capture::Offer(UnitId captor, int32_t captorTeam, UnitId target, int32_t now, float wanted) {
	Target& t = targets[target];
	if (!t.hasRoom) {
		t.room = 1.0f - (t.hasProgress ? t.progress : 0.0f);
		t.hasRoom = true;
	}
	const float step = std::min(wanted, std::max(0.0f, t.room));
	t.room = t.room - step;
	t.seen = now;
	t.team = captorTeam;
	of[static_cast<size_t>(captor)] = target;
	return step;
}

void Capture::Grant(UnitId captor, UnitId target, float step, float share) {
	if (of[static_cast<size_t>(captor)] != target) return;
	Target& t = targets[target];
	const float added = step * share;
	t.progress = (t.hasProgress ? t.progress : 0.0f) + added;
	t.hasProgress = true;
	t.by[captor] = t.by[captor] + added;
}

void Capture::EndOffers() {
	for (auto& entry : targets) entry.second.hasRoom = false;
}

int32_t Capture::Best(const std::map<int32_t, float>& byTeam, int32_t fallback) {
	float best = -1;
	int32_t army = fallback;
	for (const auto& [team, work] : byTeam) {
		if (work > best + TIE || (std::fabs(work - best) <= TIE && team < army)) {
			best = work;
			army = team;
		}
	}
	return army;
}

void Capture::Release(const Target& t) {
	for (const auto& entry : t.by) of[static_cast<size_t>(entry.first)] = -1;
}

bool Capture::Drop(UnitId captor, UnitId target) {
	of[static_cast<size_t>(captor)] = -1;
	const auto it = targets.find(target);
	if (it == targets.end()) return false;
	Target& t = it->second;
	const auto mine = t.by.find(captor);
	if (mine == t.by.end()) return false;
	t.progress = std::max(0.0f, t.progress - mine->second);
	t.by.erase(mine);
	if (t.progress > NOTHING) return false;
	targets.erase(it);
	return true;
}

void Capture::Given(UnitId target) {
	const auto it = targets.find(target);
	if (it == targets.end()) return;
	it->second.hasProgress = false;
	it->second.progress = 0;
	it->second.by.clear();
	it->second.seen = -1;
}

void Capture::Destroyed(UnitId unit) {
	targets.erase(unit);
	of[static_cast<size_t>(unit)] = -1;
}

bool Capture::Progress(UnitId target, float& out) const {
	const auto it = targets.find(target);
	if (it == targets.end() || !it->second.hasProgress) return false;
	out = it->second.progress;
	return true;
}

} // namespace KT1::Core::BuildSteps
