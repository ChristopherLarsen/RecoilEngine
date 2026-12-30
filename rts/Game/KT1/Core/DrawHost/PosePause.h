/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: which model pieces may stand still in the picture, and from what size on screen on
// (Host/PosePause.h). Picture only: the match goes on posing every piece.
#ifndef KT1_CORE_DRAW_HOST_POSE_PAUSE_H
#define KT1_CORE_DRAW_HOST_POSE_PAUSE_H

#include <algorithm>
#include <string_view>

namespace KT1::Core::DrawHost::PosePause {

// a piece that only shows movement: legs, wheels, rotors, wings, lamps, spinners. Never a turret, gun, arm, door, lift, gear or
// landing leg: where those stand tells the player what a unit can do. Unknown names go on moving.
inline bool PictureOnly(std::string_view name) {
	constexpr std::string_view WORDS[] = {"leg", "knee", "foot", "toe", "sole", "hip", "shin", "ankle", "hock", "thigh",
		"wheel", "track", "rotor", "prop", "propeller", "fan", "jet", "wing", "forewing", "hindwing", "flaperon", "elevator",
		"spin", "lamp"};
	// the words of a name are split at '_', and a number may follow one: "l_front_shin", "leg2_x", "starboard_propeller"
	while (!name.empty()) {
		const size_t bar = name.find('_');
		std::string_view word = name.substr(0, bar);
		while (!word.empty() && word.back() >= '0' && word.back() <= '9') word.remove_suffix(1);
		if (word == "socket" || word == "arm" || word == "gun" || word == "turret" || word == "door") return false;
		if (std::find(std::begin(WORDS), std::end(WORDS), word) != std::end(WORDS)) return true;
		if (bar == std::string_view::npos) break;
		name.remove_prefix(bar + 1);
	}
	return false;
}

// how tall a ball is in the picture, in pixels; `tanHalf`: of half the upright angle of view
inline float PixelsTall(float radius, float distance, float viewHeight, float tanHalf) {
	const float seen = std::max(distance, radius) * tanHalf;
	return seen > 0.0f ? radius * viewHeight / seen : viewHeight;
}

// stands still below the limit; once still, it takes a little more size to move again, so a unit at the limit doesn't flicker
inline bool Still(float pixels, float limit, bool still) {
	constexpr float BACK = 1.15f;   // DESIGN: how much larger than the limit it has to be to move again
	return limit > 0.0f && pixels < (still ? limit * BACK : limit);
}

} // namespace KT1::Core::DrawHost::PosePause

#endif
