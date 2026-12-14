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

} // namespace KT1::Core::SonarPulse

#endif
