/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Condition.h"
#include "Game/KT1/Core/HudKit/UnitInfo.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::HudUnitPanel {
namespace {

constexpr float CRITICAL = 0.25f; // PARITY ui/game/unitview.lua:529-531 (green above 0.75, red at 0.25 or below)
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
	if (activity.hold == 1.0f && !activity.upgrading) return "Held: unit leaving";
	if (activity.hold == 2.0f) return "Held: paused"; // DESIGN: eco_readout.lua hold code
	if (activity.hold == 3.0f) return "Held: tech locked"; // DESIGN: eco_readout.lua hold code
	if (activity.reclaimFull == 1.0f) return "Reclaim stopped: store full";
	if (activity.work && *activity.work < 100.0f) { // DESIGN: eco_readout.lua only shows a shortfall
		const float display = std::min(99.0f, std::floor(100.0f * (*activity.work / 100.0f) + 0.5f)); // DESIGN: existing WorkText rounding
		return "Stalled: work at " + std::to_string(static_cast<int>(display)) + "%";
	}
	if (activity.building) return (activity.repairing ? "Repairing \xC2\xB7 " : "Building \xC2\xB7 ") + *activity.building;
	if (activity.constructing) return "Under construction";
	if (activity.upgrading) return "Upgrading";
	return activity.active ? "Active" : activity.canIdle ? "Idle" : "";
}

} // namespace

Job TargetJob(float progress, float hp, float maximum) {
	if (progress >= 1.0f && maximum > 0.0f && hp < maximum) return {Fraction(hp, maximum), true};
	return {Fraction(progress, 1.0f), false};
}

std::optional<float> UpgradeProgress(bool factory, std::optional<float> factoryPart, bool commander, std::optional<float> commanderPart) {
	if (factory && factoryPart) return Fraction(*factoryPart, 1.0f);
	if (commander && commanderPart) return Fraction(*commanderPart, 1.0f);
	return std::nullopt;
}

std::string ReclaimLine(bool own, bool observer, std::optional<float> metal, std::optional<float> energy) {
	if ((!own && !observer) || (!metal && !energy)) return {};
	return HudKit::CardFigure(metal.value_or(0.0f)) + " Material, " + HudKit::CardFigure(energy.value_or(0.0f)) + " Power";
}

void Selection::AddShield(float current, float capacity, bool up) {
	maxShield += capacity;
	if (up) shield += std::clamp(current, 0.0f, capacity);
	anyShieldUp |= up;
}

std::string ShortName(std::string_view name, size_t characters) {
	size_t end = 0;
	while (end < name.size() && characters > 0) {
		--characters;
		++end;
		while (end < name.size() && (static_cast<unsigned char>(name[end]) & 0xc0) == 0x80) ++end;
	}
	return std::string(name.substr(0, end));
}

Condition Read(const Selection& selection, const Activity& activity, int segments) {
	const auto hp = Fraction(selection.hp, selection.maxHp);
	const bool hasShield = selection.maxShield > 0.0f;
	Condition result{
		{Segments(hp, segments), hasShield ? Segments(Fraction(selection.shield, selection.maxShield), segments) : -1,
			-1},
		hp <= CRITICAL, hasShield && !selection.anyShieldUp, std::nullopt, State(selection, activity),
	};
	if (selection.count == 1 && activity.job.has_value()) {
		const float job = Fraction(*activity.job, 1.0f);
		result.lit[2] = Segments(job, segments);
		result.jobPercent = static_cast<int>(std::floor(job * 100.0f)); // DESIGN: whole percentage from hud_unitpanel.lua
	}
	return result;
}

} // namespace KT1::Core::HudUnitPanel
