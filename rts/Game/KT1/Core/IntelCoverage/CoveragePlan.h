/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: intel coverage's values (int_values.lua "int", as int_coverage.lua reads them) and the periods worked out of
// them each step. Times are seconds in the values and steps in the plan. Float maths in the Lua's order. No engine include.

#ifndef KT1_CORE_INTELCOVERAGE_PLAN_H
#define KT1_CORE_INTELCOVERAGE_PLAN_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace KT1::Core::IntelCoverage {

// The order of ValueName: the names Lua hands over. A switch is 0 or 1.
enum class V : uint8_t {
	Stagger, CellRule, ReqRaster, ExactVision, ReqWater, ArmyTurns, RedrawStamp, RestampOnCell, WaterSeesSub, SonarShips,
	Unfinished, ContactSnap, JamSpoof, JamNeedCover, JamHides, FineCell, CoarseCell, DetectGridTicks, FactsGridTicks, RefTick,
	StaggerFrames, RedrawFraction, RedrawInterval, RedrawPeriod, LagEnter, LagLeave, LagEnterTrail, LagLeaveTrail, HeightK,
	LandedHeight, LandedVision, SpoofDistance, LastKnownFade, DeadGhostDrop, ResetCountStart, ResetCountStep, ResetGap,
	CellVision, CellWaterVision, CellRadar, CellSonar, CellOmni, CellField, Count
};
constexpr size_t VALUES = static_cast<size_t>(V::Count);
const char* ValueName(size_t i);

struct Values {
	std::array<float, VALUES> v{};
	template<class Lookup> void Read(Lookup lookup) {
		for (size_t i = 0; i < VALUES; ++i) {
			const float fallback = i == static_cast<size_t>(V::LandedVision) ? 0.5f : 0.0f;
			v[i] = lookup(ValueName(i), fallback);
		}
	}
	float operator[](V k) const { return v[static_cast<size_t>(k)]; }
	bool On(V k) const { return (*this)[k] != 0.0f; }
};

int32_t Steps(float seconds, int32_t stepsPerSecond);   // the Lua's floor(x * FPS + 0.5)

// 12-032: a displaced contact must remain in a valid coarse cell.
float ContactCentre(float displaced, float cell, float extent);

// one fake's offset from its jammer in elmos {x, z}: the original's ComputeJamOffset (REQ SPC-006 v3).
// Trig comes from the caller (the engine's math::cos/math::sin): the C library's differs between builds.
std::array<float, 2> JamOffset(float minMu, float maxMu, float elmosPerMu, float uRadius, float uAngle, float uMagnitude,
                               float (*cos)(float), float (*sin)(float));

// does the jammer's own switching let it work? A jammer of its own follows the unit's activation, and its jamming switch when
// it has one. One an upgrade brings (gated) works only while the upgrade has given the unit the switch, and not off the unit's
// activation (PARITY: the original's RadarJammer upgrade turns the jammer on when fitted and off when removed).
constexpr bool JamSwitchedOn(bool gated, bool activated, bool hasSwitch, bool allowed, bool working) {
	if (gated) return allowed && working;
	return activated && (!hasSwitch || (allowed && working));
}

struct Plan {
	bool stagger = false;
	int32_t SG = 0;         // the detection slice period
	int32_t RT = 0;         // army turns: steps in a reference tick; 0: off
	int32_t FG = 0;         // the facts slice period
	float lagEnter = 0, lagLeave = 0;   // seconds (the R1 trail counted once)
	float redrawFraction = 0;
	bool production = false;            // the rule the engine's passes run under
	static Plan From(const Values& v, int32_t stepsPerSecond);
	// the circles were drawn under other rules: everything is taken again
	bool SameRules(const Plan& o) const { return stagger == o.stagger && FG == o.FG && RT == o.RT; }
};

} // namespace KT1::Core::IntelCoverage

#endif
