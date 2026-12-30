/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: which model pieces may stand still in the picture, and from what size on screen on
// (Host/PosePause.h). Picture only: the match goes on posing every piece.
#ifndef KT1_CORE_DRAW_HOST_POSE_PAUSE_H
#define KT1_CORE_DRAW_HOST_POSE_PAUSE_H

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>

namespace KT1::Core::DrawHost::PosePause {

// one of the words of a name, split at '_' with a number after it left out: "l_front_shin", "leg2_x", "starboard_propeller"
template<size_t N>
bool HasWord(std::string_view name, const std::string_view (&words)[N]) {
	while (!name.empty()) {
		const size_t bar = name.find('_');
		std::string_view word = name.substr(0, bar);
		while (!word.empty() && word.back() >= '0' && word.back() <= '9') word.remove_suffix(1);
		if (std::find(std::begin(words), std::end(words), word) != std::end(words)) return true;
		if (bar == std::string_view::npos) break;
		name.remove_prefix(bar + 1);
	}
	return false;
}

// where these stand tells the player what a unit does: no piece with such a word in its name rests by its name
inline bool Tells(std::string_view name) {
	constexpr std::string_view WORDS[] = {"socket", "arm", "gun", "turret", "door"};
	return HasWord(name, WORDS);
}

// a piece that only shows movement: legs, wheels, rotors, wings, lamps, spinners. Unknown names go on moving.
inline bool PictureOnly(std::string_view name) {
	constexpr std::string_view WORDS[] = {"leg", "knee", "foot", "toe", "sole", "hip", "shin", "ankle", "hock", "thigh",
		"wheel", "track", "rotor", "prop", "propeller", "fan", "jet", "wing", "forewing", "hindwing", "flaperon", "elevator",
		"spin", "lamp"};
	return !Tells(name) && HasWord(name, WORDS);
}

// parts of a leg that may only rest with the leg above them: the same names stand for other things elsewhere
inline bool LegPart(std::string_view name) {
	constexpr std::string_view WORDS[] = {"femur", "tibia", "link", "fold", "digit", "elbow"};
	return !Tells(name) && HasWord(name, WORDS);
}

// Every drawn piece below `piece` may rest with it. A leg chassis or a hip carriage that carries an arm or a torso may not.
template<class Piece>
bool CarriesOnlyRest(const Piece& piece) {
	for (const Piece* below : piece.children) {
		if (below->HasGeometryData() && !PictureOnly(below->name) && !LegPart(below->name)) return false;
		if (!CarriesOnlyRest(*below)) return false;
	}
	return true;
}

// may this piece of a model stand still: itself, or as part of a piece above it that does. Never the root.
template<class Piece>
bool MayRest(const Piece& piece) {
	for (const Piece* p = &piece; p->parent != nullptr; p = p->parent)
		if (PictureOnly(p->name) && CarriesOnlyRest(*p)) return true;
	return false;
}

// A resting piece keeps its place on the nearest piece above that goes on moving, not its place in the model: a lamp on an arm
// swings with the arm. `Pose` multiplies as a chain of places does, parent first.
template<class Pose>
struct Rest {
	Pose place{};   // on piece `on`
	int on = -1;    // that piece's number in the model
	bool stood = false;
	bool shown = true;
};

// `pieces`: a unit's pieces with MayStand(), parent, OwnPlace() (on the parent, now), GetRest() and Number(). Called for a unit's pieces in
// their order, so what is above has come to rest already.
template<class Piece>
void ComeToRest(const Piece& piece) {
	auto& rest = piece.GetRest();
	rest.place = piece.OwnPlace();
	const Piece* p = piece.parent;
	for (; p->MayStand(); p = p->parent) {
		const auto& above = p->GetRest();
		if (above.stood) {
			rest.place = above.place * rest.place;
			rest.on = above.on;
			rest.stood = true;
			return;
		}
		rest.place = p->OwnPlace() * rest.place;
	}
	rest.on = p->Number();
	rest.stood = true;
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
