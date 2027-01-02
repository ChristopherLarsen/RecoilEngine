/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the timed layer transition (03-070, 03-075). No engine include: tested engine-free (Test/Move).
// A unit whose def sets a transition time does not snap between the land and water heights when its
// layer flips: its height and up vector blend from where they were to the new layer's over that many
// frames, and its drive is held meanwhile. The flip point is the water surface shifted by the def's
// change offset (negative = the flip happens over deeper water).

#ifndef KT1_CORE_MOVE_LAYERTRANSITION_H
#define KT1_CORE_MOVE_LAYERTRANSITION_H

#include <string_view>

namespace KT1::Core::Move::LayerTransition {

// 02-035/040: a structure occupying the submarine layer is distinct from a
// structure resting on the sea floor. Placement accepts both spellings.
inline const char* StructureLayer(float terrain, bool floats, std::string_view layers) {
	if (terrain >= 0.0f) return "land";
	while (!layers.empty()) {
		const auto comma = layers.find(',');
		const auto layer = layers.substr(0, comma);
		if (layer == "under water" || layer == "sub") return "sub";
		if (comma == std::string_view::npos) break;
		layers.remove_prefix(comma + 1);
	}
	return floats ? "water" : "seabed";
}

// wet: the terrain under the unit is below the shifted water surface
inline bool Wet(float terrainHeight, float changeOffset) {
	return (terrainHeight < changeOffset);
}

// DS-000127: the depth at which a hover-class unit changes to the water layer. PARITY: the original's
// LayerChangeOffsetHeight, -0.1 map units when a blueprint gives none (every hover unit), so a hovercraft over
// ground less than 0.8 elmos deep still counts as on land.
constexpr float HOVER_CHANGE_OFFSET = -0.8f;

// the unit's change offset, elmos: its own offset when the def gives one; else, for a hover-class unit, the def's
// switch depth (positive down) or the original's default; every other unit changes at the surface
inline float ChangeOffset(bool hoverClass, bool hasOwn, float own, float switchDepth) {
	if (hasOwn || !hoverClass) return own;
	return (switchDepth > 0.0f) ? -switchDepth : HOVER_CHANGE_OFFSET;
}

// 03-120: do not swap to a footprint that cannot sail at the current location.
// The walking hull can already be afloat where the ship class is still too deep to fit.
inline bool CanLockToWater(float terrainHeight, float changeOffset, float minDepth) {
	return Wet(terrainHeight, changeOffset) && -terrainHeight >= minDepth;
}

// A floating amphibian walks on the terrain until its configured change depth. Snapping it to
// the surface earlier would give the later timed transition two identical endpoint heights.
inline float FloatingHeight(float terrainHeight, float changeOffset, float waterHeight) {
	return Wet(terrainHeight, changeOffset) ? waterHeight : terrainHeight;
}

// what a ship on dry ground loses in one step: 1% of its full health a tick of a tenth of a second (03-078/083), at any step rate
inline float DryShipDamage(float maxHealth, int stepsPerTick) {
	return maxHealth * 0.01f / float(stepsPerTick);
}

// share of the blend done after `elapsed` frames of `frames` (0..1); frames <= 0 = no transition (1)
inline float Share(int elapsed, int frames) {
	if (frames <= 0 || elapsed >= frames)
		return 1.0f;
	if (elapsed <= 0)
		return 0.0f;
	return float(elapsed) / float(frames);
}

inline float Blend(float from, float to, float share) {
	return from + (to - from) * share;
}

// Does a unit whose layer changes show the blended height and up vector? PARITY (faf-re unit/CUnitMotion.cpp:1905-1948, 4691-4700): a hover
// unit's own move step snaps it to the surface after the blend, with the ground normal, lean and wobble for its up vector, so nothing of
// the blend shows. held (immobile or stunned): it takes no such step and shows the blend. Floaters that do not hover show it always
inline bool ShowsBlend(bool hover, bool held) {
	return !hover || held;
}

// DS-000063: does a float-on-water unit take the ship ride path (centre waterline, no corner tilt)?
// A true hover (hover height > 0) never does. A hover-class unit with hover height 0 (amphibious
// floater) does only over water; on dry land it falls through to the footprint-corner snap, as the
// original routes RULEUMT_AmphibiousFloating on land through the ground snap (corner mean + tilt).
inline bool UsesShipSnap(bool floatOnWater, bool hoverClass, float hoverHeight, float terrainHeight, float changeOffset) {
	if (!floatOnWater)
		return false;
	if (hoverClass && hoverHeight > 0.0f)
		return false;
	if (hoverClass)
		return Wet(terrainHeight, changeOffset);
	return true;
}

} // namespace KT1::Core::Move::LayerTransition

#endif
