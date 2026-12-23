/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: the ball of the Arachnid sonar ship (model piece sonar_ball) rises while the ship is under way and
// sinks back when it stops. Our own move, with no counterpart in the original. Engine-free: the caller gives the square root.

#ifndef KT1_CORE_UNITSCRIPT_SONAR_BALL_H
#define KT1_CORE_UNITSCRIPT_SONAR_BALL_H

#include <algorithm>

namespace KT1::Core::UnitScript::SonarBall {

constexpr float RISE = 1.7f;        // DESIGN: elmos, from the model's integration note
constexpr float SECONDS = 1.5f;     // DESIGN: about how long the whole way takes
constexpr float SLOWEST = 0.15f;    // DESIGN: elmos a second at both ends of the way, so that it leaves and reaches them

// The height above rest after dt seconds. On a cosine ease the speed depends on the height alone, so the piece's own
// position is the whole state: nothing more to save, and a ship that stops half way turns the ball back from there.
template<class Root>
float Step(Root root, float height, bool underWay, float dt) {
	constexpr float PI = 3.14159265358979f;
	const float at = std::clamp(height, 0.0f, RISE);
	const float way = std::max(SLOWEST, PI / SECONDS * root(at * (RISE - at))) * dt;
	return underWay ? std::min(RISE, at + way) : std::max(0.0f, at - way);
}

} // namespace KT1::Core::UnitScript::SonarBall

#endif
