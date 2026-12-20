/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: what the game says about a map beyond what the map archive holds (game archive data/kt1/map_terrain.json): extra
// hydrocarbon deposits, a playable rectangle, terrain zones, weather spots, authored decals and far-view colours.
// Port-partial-05. A map with no row gets the defaults: nothing changes.

#ifndef KT1_MAP_OVERLAY_H
#define KT1_MAP_OVERLAY_H

#include <string>
#include <vector>

#include "Game/KT1/Data/Schema.h"

namespace KT1::MapOverlay {

struct Point {
	float x = 0, z = 0;
	void Describe(Data::Schema& s) { s.Field("x", x); s.Field("z", z); }
};
// A disc of ground with its own terrain type. speed multiplies ground and hover speed; 0 blocks them. blocking
// refuses move, patrol, fight and attack orders onto it; height_offset is added to the ground for the rules that
// place things on it; health_per_second is a fraction of max health per second (negative hurts).
struct Zone {
	std::string type;
	float x = 0, z = 0, radius = 0;
	float speed = 1;
	bool blocking = false;
	float height_offset = 0;
	float health_per_second = 0;
	void Describe(Data::Schema& s) {
		s.Field("type", type);
		s.Field("x", x);
		s.Field("z", z);
		s.Field("radius", radius);
		s.Field("speed", speed);
		s.Field("blocking", blocking);
		s.Field("height_offset", height_offset);
		s.Field("health_per_second", health_per_second);
	}
};
struct Weather {
	std::string look;
	float x = 0, z = 0, radius = 0;
	void Describe(Data::Schema& s) { s.Field("look", look); s.Field("x", x); s.Field("z", z); s.Field("radius", radius); }
};
// A decal the map's author placed. cutoff: the camera distance past which it is hidden (0 = computed from its size and
// type, TER-008). type: a terrain decal type's name ("" = Albedo); group: its decal group's name ("" = none).
struct Decal {
	std::string texture, normal;
	std::string type;
	std::string group;
	float x = 0, z = 0, width = 0, length = 0, rotation = 0, cutoff = 0;
	float near_cutoff = 0;
	int fidelity = 1;
	bool scaled = false;      // follows the player's decal scale (0: not laid; between 0 and 1: thinned by a hash)
	float alpha = 1;          // its own opacity, times the map decal alpha
	std::string pair_feature; // the feature def name it stands in for ("*": any feature); "": auto pairing (pair_radius)
	float pair_x = 0, pair_z = 0;   // where that feature stands
	void Describe(Data::Schema& s) {
		s.Field("texture", texture);
		s.Field("normal", normal);
		s.Field("type", type);
		s.Field("group", group);
		s.Field("x", x);
		s.Field("z", z);
		s.Field("width", width);
		s.Field("length", length);
		s.Field("rotation", rotation);
		s.Field("cutoff", cutoff);
		s.Field("near_cutoff", near_cutoff);
		s.Field("fidelity", fidelity);
		s.Field("scaled", scaled);
		s.Field("alpha", alpha);
		s.Field("pair_feature", pair_feature);
		s.Field("pair_x", pair_x);
		s.Field("pair_z", pair_z);
	}
};
struct Row {
	std::string map;   // the archive map filename stem or the map title without its version
	std::vector<Point> hydrocarbon;
	float playable[4] = {0, 0, 0, 0};   // x0, z0, x1, z1; all 0 = the whole map
	std::vector<Zone> zones;
	std::vector<Weather> weather;
	std::vector<Decal> decals;
	float ramp_dark[3] = {-1, -1, -1};    // DESIGN: below 0 = the far view keeps its own colours
	float ramp_light[3] = {-1, -1, -1};   // DESIGN: as above
	std::string far_texture;
	std::vector<std::string> scatter_kinds;   // the dressing kinds scattered on the map; empty: every kind
	// DESIGN: elmos; a decal pairs with a feature within this; 0: its decals without pair_feature pair with nothing
	float pair_radius = 0;
	void Describe(Data::Schema& s);
};
struct Config {
	std::vector<Row> maps;
	void Describe(Data::Schema& s);
};

// The row of the map being played; an empty row when there is none. Read once per map.
const Row& Current();

} // namespace KT1::MapOverlay

#endif
