/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core, port 13-094: a command unit's stun pulse. It fires when an eligible enemy is near and the pulse
// has reloaded, then grows outward in slices; each slice covers everything within its radius, nearer slices stun
// longer, and a unit a pulse stunned is protected from further slices until the pulse's protection ends. Engine-free.

#ifndef KT1_CORE_TIMEDRULES_STUNPULSE_H
#define KT1_CORE_TIMEDRULES_STUNPULSE_H

#include <cmath>
#include <cstdint>

namespace KT1::Core::TimedRules {

struct StunPulseConfig {
	int slices = 10;               // PARITY:G0-CMD StunPulse: 10 slices
	float sliceRadius = 3.5f;      // PARITY:G0-CMD 3.5 elmos per slice (35 at the last)
	float baseSeconds = 3.5f;      // PARITY:G0-CMD stun of the first slice, scaled down by slice
	float extraSeconds = 0.1f;     // PARITY:G0-CMD added to every slice's stun
	int32_t sliceFrames = 5;       // PLACEHOLDER: the original steps a slice every 4.5 ticks; we round up (OUTBOX)
	int32_t protectFrames = 50;    // PARITY:G0-CMD a stunned unit is spared for 5 s
	int32_t reloadFrames = 50;     // PARITY:G0-CMD the pulse reloads in 5 s
};

// the radius slice `i` (1..slices) covers, from the centre
inline float SliceRadius(const StunPulseConfig& c, int i) { return c.sliceRadius * static_cast<float>(i); }
inline float PulseReach(const StunPulseConfig& c) { return SliceRadius(c, c.slices); }

// the stun of slice `i`: baseSeconds * (slices - i + 1) / slices + extraSeconds
inline float SliceSeconds(const StunPulseConfig& c, int i)
{
	if (c.slices <= 0) return c.extraSeconds;
	return c.baseSeconds * static_cast<float>(c.slices - i + 1) / static_cast<float>(c.slices) + c.extraSeconds;
}

// the frame slice `i` runs on, slice 1 on the firing frame
inline int32_t SliceFrame(const StunPulseConfig& c, int32_t fired, int i) { return fired + c.sliceFrames * (i - 1); }

// whether slice `i` stuns a unit `dist2` (squared) away that is protected until `protectedUntil`
inline bool SliceHits(const StunPulseConfig& c, int i, float dist2, int32_t now, int32_t protectedUntil)
{
	const float r = SliceRadius(c, i);
	return i >= 1 && i <= c.slices && dist2 <= r * r && now >= protectedUntil;
}

} // namespace KT1::Core::TimedRules

#endif
