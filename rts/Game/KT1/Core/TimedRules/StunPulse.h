/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core, port 13-094: a command unit's stun pulse. It fires when an eligible enemy is near and the pulse
// has reloaded, then grows outward in slices; each slice covers everything within its radius, nearer slices stun
// longer, and a unit a pulse stunned is protected from further slices until the pulse's protection ends. Engine-free.

#ifndef KT1_CORE_TIMEDRULES_STUNPULSE_H
#define KT1_CORE_TIMEDRULES_STUNPULSE_H

#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/EcoScale.h"

namespace KT1::Core::TimedRules {

struct StunPulseConfig {
	int slices = 10;               // PARITY:G0-CMD StunPulse: 10 slices
	float baseSeconds = 3.5f;      // PARITY:G0-CMD stun of the first slice, scaled down by slice
	float extraSeconds = 0.1f;     // PARITY:G0-CMD added to every slice's stun
	int32_t sliceSteps = 3;        // sim steps between slices (PULSE_SLICE_TICKS)
	int32_t protectSteps = 50;     // sim steps from the firing for which a unit it stunned is spared (PULSE_RELOAD_TICKS)
	int32_t reloadSteps = 50;      // sim steps from one firing to the next (PULSE_RELOAD_TICKS)
	// PARITY: UAL0001_unit.bp "Chrono Dampener", EnergyRequired, EnergyDrainPerSecond. The first pulse is free (its
	// EnergyChargeForFirstShot is false); each firing starts the charge of the next, target or not
	float energy = 200;            // the original's amounts; MakeStunPulse scales them
	float drain = 200;             // a second
};

// The original's own units: ticks of a tenth of a second, and map units. Its slice wait is 4.5, which the yield cuts to 4
// and which resumes 3 ticks later (DS-000191).
inline constexpr int32_t PULSE_TICK_RATE = 10;       // PARITY:G0-CMD ticks a second
inline constexpr int32_t PULSE_SLICE_TICKS = 3;      // PARITY:G0-CMD
inline constexpr int32_t PULSE_RELOAD_TICKS = 50;    // PARITY:G0-CMD 5 s, the protection too
inline constexpr float PULSE_PAID = 1e-3f;            // DESIGN: energy still owed that counts as paid (rounding)

// the pulse in this game's sim steps
inline StunPulseConfig MakeStunPulse(int32_t stepsPerSecond)
{
	const auto steps = [stepsPerSecond](int32_t ticks) {
		const int32_t n = (ticks * stepsPerSecond + PULSE_TICK_RATE / 2) / PULSE_TICK_RATE;
		return n > 1 ? n : 1;
	};
	StunPulseConfig c;
	c.energy = Eco().Energy(c.energy);
	c.drain = Eco().Energy(c.drain);
	c.sliceSteps = steps(PULSE_SLICE_TICKS);
	c.protectSteps = steps(PULSE_RELOAD_TICKS);
	c.reloadSteps = steps(PULSE_RELOAD_TICKS);
	return c;
}

// the radius slice `i` (1..slices) covers, from the centre. `reach`: the main gun's range as the slice runs.
// PARITY: UAL0001_script.lua:51-54, 270-320 and ADFChronoDampener.lua:66-68: the pulse has the gun's range, each upgrade of it too
inline float SliceRadius(const StunPulseConfig& c, float reach, int i) { return c.slices > 0 ? reach * static_cast<float>(i) / static_cast<float>(c.slices) : 0.0f; }

// the stun of slice `i`: baseSeconds * (slices - i + 1) / slices + extraSeconds
inline float SliceSeconds(const StunPulseConfig& c, int i)
{
	if (c.slices <= 0) return c.extraSeconds;
	return c.baseSeconds * static_cast<float>(c.slices - i + 1) / static_cast<float>(c.slices) + c.extraSeconds;
}

// the frame slice `i` runs on, slice 1 on the firing frame
inline int32_t SliceFrame(const StunPulseConfig& c, int32_t fired, int i) { return fired + c.sliceSteps * (i - 1); }

// whether slice `i` stuns a unit `dist2` (squared) away that is protected until `protectedUntil`
inline bool SliceHits(const StunPulseConfig& c, float reach, int i, float dist2, int32_t now, int32_t protectedUntil)
{
	const float r = SliceRadius(c, reach, i);
	return i >= 1 && i <= c.slices && dist2 <= r * r && now >= protectedUntil;
}

} // namespace KT1::Core::TimedRules

#endif
