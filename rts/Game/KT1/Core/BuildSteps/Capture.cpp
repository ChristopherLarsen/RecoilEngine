/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: see Capture.h.

#include "Capture.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::BuildSteps {

void Capture::Init(int32_t maxUnits, int32_t graceSteps) {
	targets.clear();
	bank.clear();
	of.assign(static_cast<size_t>(maxUnits), -1);
	grace = graceSteps;
}

float Capture::Offer(UnitId captor, int32_t captorTeam, UnitId target, int32_t now, float count, float ticks, float& next) {
	if (Of(captor) >= 0 && Of(captor) != target) Drop(captor, Of(captor));
	Target& t = targets[target];
	const float current = t.by[captor];
	t.seen = now;
	t.team = captorTeam;
	t.hasProgress = true;
	of[static_cast<size_t>(captor)] = target;
	next = std::min(1.0f, (std::round(current * ticks) + count) / ticks);
	return next - current;
}

float Capture::Prepaid(UnitId target) const {
	const auto it = targets.find(target);
	return it != targets.end() ? it->second.prepaid : 0.0f;
}

bool Capture::Fund(UnitId target, float needed, float paid) {
	const auto it = targets.find(target);
	if (it == targets.end()) return false;
	Target& t = it->second;
	const float balance = needed - t.prepaid;
	if (paid < balance) {
		t.prepaid += paid;
		return false;
	}
	t.prepaid = paid - balance;
	return true;
}

float Capture::Banked(UnitId captor) const {
	const auto it = bank.find(captor);
	return it != bank.end() ? it->second : 0.0f;
}

bool Capture::FundOwn(UnitId captor, float needed, float paid) {
	float& held = bank[captor];
	if (paid < needed - held) {
		held += paid;
		return false;
	}
	held = std::max(0.0f, paid - (needed - held));
	return true;
}

void Capture::Grant(UnitId captor, UnitId target, float step) {
	if (of[static_cast<size_t>(captor)] != target) return;
	Target& t = targets[target];
	t.by[captor] += step;
	t.progress = std::max(t.progress, t.by[captor]);
}

void Capture::Release(UnitId target, const Target& t) {
	for (const auto& entry : t.by) {
		if (Of(entry.first) != target) continue;
		of[static_cast<size_t>(entry.first)] = -1;
		bank.erase(entry.first);
	}
}

bool Capture::Drop(UnitId captor, UnitId target) {
	if (Of(captor) != target) return false;
	of[static_cast<size_t>(captor)] = -1;
	bank.erase(captor);
	const auto it = targets.find(target);
	if (it == targets.end()) return false;
	Target& t = it->second;
	const auto mine = t.by.find(captor);
	if (mine == t.by.end()) return false;
	t.by.erase(mine);
	if (!t.by.empty()) {
		t.progress = 0;
		for (const auto& entry : t.by) t.progress = std::max(t.progress, entry.second);
		return false;
	}
	targets.erase(it);
	return true;
}

void Capture::Given(UnitId target) {
	if (Of(target) >= 0) Drop(target, Of(target));
	Protect(target);
}

void Capture::Protect(UnitId target) {
	const auto it = targets.find(target);
	if (it == targets.end()) return;
	Release(target, it->second);
	targets.erase(it);
}

void Capture::Destroyed(UnitId unit) {
	Given(unit);
}

bool Capture::Progress(UnitId target, float& out) const {
	const auto it = targets.find(target);
	if (it == targets.end() || !it->second.hasProgress) return false;
	out = it->second.progress;
	return true;
}

} // namespace KT1::Core::BuildSteps
