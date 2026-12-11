/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OffMap: its config. Engine-free. Values: game-build game/data/kt1/ (full labels there). The members hold the
// defaults, each with its source label.

#ifndef KT1_OFFMAP_CONFIG_H
#define KT1_OFFMAP_CONFIG_H

#include "Game/KT1/Data/Schema.h"

namespace KT1 {

struct OffMapConfig {
	float zone_width = 102.0f;        // DESIGN: elmos, the width of each border zone outside the playable rectangle
	float scan_every_s = 0.4f;        // DESIGN: seconds between scans for aircraft in the zones (12 ticks at 30 Hz)
	float watcher_every_s = 1.0f;     // DESIGN: seconds between two steps of one watcher
	float on_map_s = 5.2f;            // DESIGN: seconds on the map that end a watcher (counted in whole seconds: the 6th)
	float inset = 5.2f;               // DESIGN: elmos inside the rectangle the return point sits on a violated axis
	float bomber_divisor = 5.2f;      // DESIGN: a bomber's allowed seconds are its max speed divided by this
	float transport_s = 2.1f;         // DESIGN: seconds a transport may stay off the map
	float chasing_mult = 2.1f;        // DESIGN: a unit with a target strays this times its max speed in seconds
	float x0 = -1.0f;                 // DESIGN: playable rectangle, elmos; -1 (any of the four) means the whole map:
	float z0 = -1.0f;                 // the engine has no playable rectangle of its own, so the game configures it here
	float x1 = -1.0f;
	float z1 = -1.0f;

	void Describe(Data::Schema& s) {
		s.Field("zone_width", zone_width, Data::AtLeast(0));
		s.Field("scan_every_s", scan_every_s, Data::AtLeast(0));
		s.Field("watcher_every_s", watcher_every_s, Data::AtLeast(0));
		s.Field("on_map_s", on_map_s, Data::AtLeast(0));
		s.Field("inset", inset, Data::AtLeast(0));
		s.Field("bomber_divisor", bomber_divisor, Data::AtLeast(0));
		s.Field("transport_s", transport_s, Data::AtLeast(0));
		s.Field("chasing_mult", chasing_mult, Data::AtLeast(0));
		s.Field("x0", x0);
		s.Field("z0", z0);
		s.Field("x1", x1);
		s.Field("z1", z1);
	}
};

} // namespace KT1

#endif
