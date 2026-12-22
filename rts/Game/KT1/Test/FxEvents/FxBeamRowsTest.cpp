/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// VFX-001 v2, the beam's ground marks of rows D and E, on the synthetic beam of fixture SF-VFX-1 (the requirement's lines
// under "Synthetic fixture"): scorch period 0.3 s, minimum move 0.3 map units. Original: requirement R8, from the reads
// WVFX-08 and WVFX-13 (a mark at a fixed period, and only when the beam's end has moved). The texture scroll of row D is
// drawn, not part of this library.

#include "../KT1Test.h"

#include <algorithm>
#include <vector>

#include "FxTestWorld.h"

using namespace KT1::Test::Fx;
using KT1::Core::Rate;

namespace {

constexpr float MU = 8.0f;
constexpr int WEAPON = 2;
constexpr int SHOOTER = 3;

// the marks of a beam held for `seconds`, its end moving along x at `speed` map units a second
std::vector<int> Marks(float seconds, float speed, int stepsPerSecond) {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(WEAPON + 1);
	SynWeapon& w = r.defs.weapons[WEAPON];
	w.beamScorch.on = true;
	w.beamScorch.everySteps = Rate::Every(3.0f / 10.0f);
	w.beamScorch.moveMin = 3.0f * MU / 10.0f;
	w.beamScorch.size = MU;
	w.beamScorch.lifeS = 20.0f;
	r.Init();
	std::vector<int> at;
	const int steps = Rate::Steps(seconds);
	for (int step = 0; step < steps; ++step) {
		const float x = 100.0f + speed * MU * static_cast<float>(step) / static_cast<float>(stepsPerSecond);
		const size_t before = static_cast<size_t>(r.Count<Scorch>());
		OnExplosion(r.Env(100 + step), {WEAPON, SHOOTER, {x, 10.0f, 200.0f}});
		if (static_cast<size_t>(r.Count<Scorch>()) != before) at.push_back(step);
	}
	return at;
}

} // namespace

KT1_RATE_CASE("VFX-001-D", "a beam on still ground for 1.0 s leaves one scorch mark") {
	KT1_CHECK((Marks(1.0f, 0.0f, testCase.StepsPerSecond()) == std::vector<int>{0}));
}

KT1_RATE_CASE("VFX-001-E", "a beam end sweeping 2 map units a second for 0.9 s leaves a mark every 0.3 s") {
	const int every = Rate::Every(3.0f / 10.0f);
	KT1_CHECK((Marks(9.0f / 10.0f, 2.0f, testCase.StepsPerSecond()) == std::vector<int>{0, every, 2 * every}));
}
