/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: see CoveragePlan.h.

#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/IntelCoverage/CoveragePlan.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace KT1::Core::IntelCoverage {

namespace {

constexpr float HALF = 0.5f;   // DESIGN: round half up, as the Lua's floor(x + 0.5)

const char* const NAMES[VALUES] = {
	"stagger", "cell_rule", "req_raster", "vision_exact", "req_water", "army_turns", "redraw_stamp", "restamp_on_cell",
	"water_sees_sub", "sonar_ships", "unfinished_vision", "contact_snap", "jam_spoof", "jam_need_cover", "jam_hides",
	"fine_cell", "coarse_cell", "detect_grid_ticks", "facts_grid_ticks", "ref_tick", "stagger_frames", "redraw_fraction",
	"redraw_interval", "redraw_period", "move_lag_enter", "move_lag_leave", "move_lag_enter_trail", "move_lag_leave_trail",
	"height_k", "landed_height", "landed_vision", "spoof_distance", "lastknown_fade", "dead_ghost_drop",
	"jam_reset_count_start", "jam_reset_count_step", "jam_reset_gap", "cell_vision", "cell_water_vision", "cell_radar",
	"cell_sonar", "cell_omni", "cell_counter_field"};

int32_t Round(float x) { return static_cast<int32_t>(std::floor(x + HALF)); }

} // namespace

const char* ValueName(size_t i) { return NAMES[i]; }

int32_t Steps(float seconds, int32_t stepsPerSecond) { return Round(seconds * static_cast<float>(stepsPerSecond)); }

float ContactCentre(float displaced, float cell, float extent) {
	if (!(extent > 0) || !(cell > 0)) return 0;
	const float index = std::clamp(std::floor(displaced / cell), 0.0f, std::ceil(extent / cell) - 1);
	const float start = index * cell;
	return start + std::min(cell, extent - start) * HALF;
}

std::array<float, 2> JamOffset(float minMu, float maxMu, float elmosPerMu, float uRadius, float uAngle, float uMagnitude,
                               float (*cos)(float), float (*sin)(float)) {
	const float picked = minMu + (maxMu - minMu) * uRadius;   // [min, max): max exclusive
	const float magnitude = uMagnitude * picked * elmosPerMu;
	const float angle = uAngle * 2.0f * std::numbers::pi_v<float>;
	return {magnitude * cos(angle), magnitude * sin(angle)};
}

Plan Plan::From(const Values& v, int32_t stepsPerSecond) {
	const float fps = static_cast<float>(stepsPerSecond);
	Plan p;
	p.stagger = v.On(V::Stagger) && v.On(V::CellRule) && !(v.On(V::ReqRaster) && !v.On(V::ExactVision));
	p.SG = p.stagger ? Round(v[V::DetectGridTicks] * v[V::RefTick] * fps) : 0;
	const float frames = v[V::StaggerFrames];
	if (p.stagger && frames > 0 && frames < static_cast<float>(p.SG)) p.SG = static_cast<int32_t>(frames);
	p.stagger = p.stagger && p.SG > 1;
	if (p.stagger && v.On(V::ArmyTurns)) {
		p.RT = std::max(1, Round(v[V::RefTick] * fps));
		if (p.SG % p.RT != 0) p.SG = p.RT * std::max(1, Round(static_cast<float>(p.SG) / static_cast<float>(p.RT)));
	}
	if (p.stagger) {
		p.FG = Round(v[V::FactsGridTicks] * v[V::RefTick] * fps);
		if (p.FG < 1) p.FG = 1;
		else if (p.SG % p.FG != 0) p.FG = p.SG;
	}
	p.redrawFraction = v.On(V::CellRule) && v.On(V::RedrawStamp) ? v[V::RedrawFraction] : 0.0f;
	const bool trail = !v.On(V::RestampOnCell) && p.redrawFraction > 0;   // the R1 trail is in the measured lag: counted once
	p.lagEnter = trail ? v[V::LagEnterTrail] : v[V::LagEnter];
	p.lagLeave = trail ? v[V::LagLeaveTrail] : v[V::LagLeave];
	p.production = p.stagger && v.On(V::CellRule) && !v.On(V::ReqWater) && v[V::HeightK] == 0;
	return p;
}

} // namespace KT1::Core::IntelCoverage
