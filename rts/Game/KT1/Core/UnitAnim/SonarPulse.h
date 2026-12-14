/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a working sonar sends its periodic pulse (12-053). Engine-free; the effect and the sound are the
// adapter's job (Draw effect, Cues::Raise at the unit), which asks Due() once per frame per sonar unit.
// A pulse goes out on the frames where (frame + phase) is a multiple of the period; phase comes from the unit id so
// a fleet does not ping on one frame. A sonar that does not work (stunned, switched off, unbuilt) is silent.

#ifndef KT1_CORE_UNITANIM_SONAR_PULSE_H
#define KT1_CORE_UNITANIM_SONAR_PULSE_H

namespace KT1::Core::SonarPulse {

constexpr int PERIOD_FRAMES = 150;   // PLACEHOLDER: 5 s at 30 frames per second until a requirement or a capture gives the original's interval

constexpr int Phase(int unitId, int period) { return period > 0 ? (unitId * 37) % period : 0; }   // DESIGN: 37 spreads ids

constexpr bool Due(int frame, int unitId, bool sonarWorks, int period = PERIOD_FRAMES) {
	return sonarWorks && period > 0 && frame >= 0 && (frame + Phase(unitId, period)) % period == 0;
}

// The pulse's period in steps at the sim's rate (the period above is in 30 per second frames); the rules and the draw
// side both use it, so the sound and the ring leave on the same step.
constexpr int PeriodSteps(int stepsPerSecond) { return stepsPerSecond > 0 ? PERIOD_FRAMES * stepsPerSecond / 30 : PERIOD_FRAMES; }   // DESIGN: 30 per second frames

// The ping ring the draw side shows (12-053): it grows from RING_START of its largest radius to all of it over RING_LIFE_S
// and fades out; age is 0 at birth and 1 at the end.
constexpr float RING_LIFE_S = 1.6f;    // PLACEHOLDER: seconds, a little over the sound's length
constexpr float RING_START = 0.1f;     // DESIGN: fraction of the largest radius at birth
constexpr float RING_HEIGHT = 5.0f;    // DESIGN: elmos, the ring's thickness
constexpr float RingAge(float since, float life) { return life > 0.0f ? since / life : 1.0f; }
constexpr float RingRadius(float largest, float age) {
	return largest * (RING_START + (1.0f - RING_START) * (age < 0.0f ? 0.0f : age > 1.0f ? 1.0f : age));
}
constexpr float RingAmount(float age) { return age < 0.0f || age >= 1.0f ? 0.0f : 1.0f - age; }

} // namespace KT1::Core::SonarPulse

#endif
