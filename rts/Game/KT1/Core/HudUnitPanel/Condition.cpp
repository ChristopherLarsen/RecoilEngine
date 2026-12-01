/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Condition.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::HudUnitPanel {
namespace {

constexpr float CRITICAL = 0.3f; // PLACEHOLDER (UI-SPEC §5.7, retained from hud_unitpanel.lua)
constexpr float MIN_BAND = 0.003f; // DESIGN (hud/d_logic.lua): a band below this fraction has no lit segments

float Fraction(float value, float maximum) {
	return maximum > 0.0f ? std::clamp(value / maximum, 0.0f, 1.0f) : 0.0f;
}

int Segments(float fraction, int segments) {
	if (fraction <= MIN_BAND) return 0;
	return static_cast<int>(std::clamp(std::floor(fraction * segments + 0.5f), 1.0f, static_cast<float>(segments))); // DESIGN: nearest segment from hud/d_logic.lua
}

std::string State(const Selection& selection, const Activity& activity) {
	if (selection.count > 1) {
		if (selection.types == 1) return {};
		return std::to_string(selection.types) + " types \xC2\xB7 " + std::to_string(selection.count) + " units";
	}
	// DESIGN (eco_readout.lua): the existing hold reason codes and their ordering.
	if (activity.hold == 1.0f) return "Held: unit leaving";
	if (activity.hold == 2.0f) return "Held: paused"; // DESIGN: eco_readout.lua hold code
	if (activity.hold == 3.0f) return "Held: tech locked"; // DESIGN: eco_readout.lua hold code
	if (activity.reclaimFull == 1.0f) return "Reclaim stopped: store full";
	if (activity.work && *activity.work < 100.0f) { // DESIGN: eco_readout.lua only shows a shortfall
		const float display = std::min(99.0f, std::floor(100.0f * (*activity.work / 100.0f) + 0.5f)); // DESIGN: existing WorkText rounding
		return "Stalled: work at " + std::to_string(static_cast<int>(display)) + " %";
	}
	if (activity.building) return "Building \xC2\xB7 " + std::string(*activity.building);
	return activity.active ? "Active" : "Idle";
}

} // namespace

void Selection::AddShield(float current, float capacity, bool up) {
	maxShield += capacity;
	if (up) shield += std::clamp(current, 0.0f, capacity);
	anyShieldUp |= up;
}

Condition Read(const Selection& selection, const Activity& activity, int segments) {
	const auto hp = Fraction(selection.hp, selection.maxHp);
	const bool hasShield = selection.maxShield > 0.0f;
	Condition result{
		{Segments(hp, segments), hasShield ? Segments(Fraction(selection.shield, selection.maxShield), segments) : -1,
			-1},
		hp < CRITICAL, hasShield && !selection.anyShieldUp, std::nullopt, State(selection, activity),
	};
	if (selection.count == 1 && activity.job.has_value()) {
		const float job = activity.job.value();
		result.lit[2] = Segments(job, segments);
		result.jobPercent = static_cast<int>(std::floor(job * 100.0f)); // DESIGN: whole percentage from hud_unitpanel.lua
	}
	return result;
}

} // namespace KT1::Core::HudUnitPanel
