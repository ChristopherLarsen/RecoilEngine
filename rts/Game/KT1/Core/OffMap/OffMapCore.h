/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the pure parts of the OffMap system (port 03-072). Engine-free, tested in Test/OffMap/OffMapTest.cpp.
//
// The playable rectangle and the four border zones around it: each zone is zoneWidth elmos wide outside the
// rectangle, and the above/below zones also span zoneWidth past the left and right edges, so together the zones
// are the rectangle grown by zoneWidth on every side. A unit found in a zone gets a watcher; the watcher runs
// once a second (the rule steps it), counts whole seconds off the map, and orders the unit back to the nearest
// playable point once the off-map time exceeds the allowed time for that unit.

#ifndef KT1_CORE_OFFMAP_H
#define KT1_CORE_OFFMAP_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <algorithm>
#include <string_view>

namespace KT1::Core::OffMap {

// a bomber by its role: bombers and the tier 2 fighter-bombers (PARITY: the original's fighter-bombers carry the BOMBER
// category, so they get the bomber off-map time; 03-072 #4). Any other unit that counts as one says so itself (customParams bomber)
inline bool BomberRole(const Ident::Unit& is) {
	return is.Is(Ident::Role::Bomber) || (is.tier == 2 && is.Is(Ident::Role::FighterBomber));
}

// the config in sim units, made once at game setup (Rules/OffMap/OffMapConfig.h holds the file's keys)
struct Params {
	float zoneWidth = 102.0f;      // DESIGN: elmos, the width of each border zone outside the rectangle
	float inset = 5.2f;            // DESIGN: elmos inside the rectangle the return point sits on a violated axis
	float onMapS = 5.2f;           // DESIGN: seconds; counted in whole seconds, so the watcher ends on the 6th
	float bomberDivisor = 5.2f;    // DESIGN: a bomber's allowed seconds are its max speed divided by this
	float transportS = 2.1f;       // DESIGN: seconds a transport may stay off the map
	float chasingMult = 2.1f;      // DESIGN: a unit with a target strays this times its max speed in seconds
};

struct Rect {
	float x0 = 0.0f;
	float z0 = 0.0f;
	float x1 = 0.0f;
	float z1 = 0.0f;
};

struct Point {
	float x = 0.0f;
	float z = 0.0f;
};

enum class BorderZone { Inside, Above, Below, Left, Right, Far };

enum class Kind { Normal, Bomber, Transport };

// PARITY:ScenarioFramework.lua:2258-2280: the transports' time goes by the category TRANSPORTATION, which the giant that keeps
// aircraft in a hangar has not (UAA0310); a gunship that carries a unit has it (UEA0203)
inline bool Transports(bool named, bool carries, bool hangar) { return named || (carries && !hangar); }

inline Kind Classify(bool bomber, bool transport) {
	return bomber ? Kind::Bomber : (transport ? Kind::Transport : Kind::Normal);
}

// Both scans and active watchers count the edge itself as outside.
// KT1 hot
inline bool OnMap(const Rect& r, float x, float z) { return x > r.x0 && x < r.x1 && z > r.z0 && z < r.z1; }

// KT1 hot
inline BorderZone Zone(const Rect& r, float x, float z, float zoneWidth) {
	if (OnMap(r, x, z)) return BorderZone::Inside;
	if (x < r.x0 - zoneWidth || x > r.x1 + zoneWidth || z < r.z0 - zoneWidth || z > r.z1 + zoneWidth) return BorderZone::Far;
	if (z <= r.z0) return BorderZone::Above;   // above and below come first: they span past the left and right edges
	if (z >= r.z1) return BorderZone::Below;
	return (x <= r.x0) ? BorderZone::Left : BorderZone::Right;
}

// The time rule uses roster speed in map units per second. Chasing wins over the kind.
// KT1 hot
inline float AllowedSeconds(float maxSpeed, Kind kind, bool chasing, const Params& p) {
	if (chasing) return maxSpeed * p.chasingMult;
	if (kind == Kind::Transport) return p.transportS;
	if (kind == Kind::Bomber && p.bomberDivisor > 0.0f) return maxSpeed / p.bomberDivisor;
	return maxSpeed;
}

// UnitDef::speed is baked in elmos per second.
inline float AllowedFromDef(float speed, float elmosPerUnit, Kind kind, bool chasing, const Params& p) {
	return AllowedSeconds(speed / elmosPerUnit, kind, chasing, p);
}

// Inset each violated axis, stopping at the centre on a narrow rectangle.
// KT1 hot
inline Point NearestPoint(const Rect& r, float x, float z, float inset) {
	const auto axis = [inset](float v, float lo, float hi) {
		const float margin = std::min(inset, (hi - lo) * 0.5f);
		if (v <= lo) return lo + margin;
		if (v >= hi) return hi - margin;
		return v;
	};
	return {axis(x, r.x0, r.x1), axis(z, r.z0, r.z1)};
}

// Which rectangle the zones and the return point use: the config's, when its four numbers are set; else the map's own
// playable rectangle (MapTerrain's, which a script may change in play), when it has one; else the whole map. The
// original's playable rectangle is the map's own (STIMap::mPlayableRect), so a map that sets one needs no config.
inline Rect ChooseRect(bool configSet, const Rect& config, bool playBounded, const Rect& play, const Rect& whole) {
	if (configSet) return config;
	return playBounded ? play : whole;
}

struct Watcher {
	int onSeconds = 0;        // consecutive whole seconds on the map
	int offSeconds = 0;       // whole seconds off the map since the last on-map second
	float onLimitS = 0.0f;    // seconds on the map that end the watcher (Params::onMapS at Begin)
	float allowedS = -1.0f;   // allowed off-map seconds, fixed at the first step (the original computes it once before its loop)
	bool active = false;
};

inline void Begin(Watcher& w, const Params& p) { w = Watcher{0, 0, p.onMapS, -1.0f, true}; }

enum class StepResult { None, Order };

// One watcher second. On the map: counts up (the off-map time is kept) and ends the watcher, counters cleared,
// once the count exceeds onLimitS. Off the map: the off-map time grows (the on-map count is kept); past the
// allowed time it reports Order, and keeps reporting it every second while the unit stays off.
// KT1 hot
inline StepResult Step(Watcher& w, bool onMap, float allowedS) {
	if (!w.active) return StepResult::None;
	if (w.allowedS < 0.0f) w.allowedS = allowedS;
	allowedS = w.allowedS;
	if (onMap) {
		++w.onSeconds;
		if (w.onSeconds > w.onLimitS) {
			w.onSeconds = 0;
			w.offSeconds = 0;
			w.active = false;
		}
		return StepResult::None;
	}
	++w.offSeconds;
	return (w.offSeconds > allowedS) ? StepResult::Order : StepResult::None;
}

} // namespace KT1::Core::OffMap

#endif
