/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "MapOverlay.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Data/DataEngine.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/SupComMatch.h"

namespace KT1::MapOverlay {

void Row::Describe(Data::Schema& s) {
	s.Field("map", map);
	s.List("hydrocarbon", hydrocarbon, [](Data::Schema& c, Point& p) { p.Describe(c); });
	s.Field("playable", playable);
	s.List("wrecks", wrecks, [](Data::Schema& c, Core::TerrainTypes::StartWreck& w) {
		c.Field("feature", w.feature);
		c.Field("x", w.x);
		c.Field("z", w.z);
		c.Field("heading", w.heading);
		c.Field("metal", w.metal);
		c.Field("energy", w.energy);
		c.Field("health", w.health);
	});
	s.List("zones", zones, [](Data::Schema& c, Zone& z) { z.Describe(c); });
	s.List("weather", weather, [](Data::Schema& c, Weather& w) { w.Describe(c); });
	s.List("decals", decals, [](Data::Schema& c, Decal& d) { d.Describe(c); });
	s.Field("ramp_dark", ramp_dark);
	s.Field("ramp_light", ramp_light);
	s.Field("far_texture", far_texture);
	s.Object("horizon", [this](Data::Schema& c) { horizon.Describe(c); });
}

void Config::Describe(Data::Schema& s) {
	s.List("maps", maps, [](Data::Schema& c, Row& r) { r.Describe(c); });
}

const Row& Current() {
	static Row row;
	static std::string loaded;
	static auto match = SupComMatch::Number();
	static bool read = false;
	const std::string name = gameSetup != nullptr ? gameSetup->mapName : std::string();
	// the match too: another version of the game can have another row for the same map
	if (read && name == loaded && match == SupComMatch::Number()) return row;
	read = true;
	match = SupComMatch::Number();
	loaded = name;
	row = Row();
	CFileHandler file("data/kt1/map_terrain.json", SPRING_VFS_ZIP);
	std::string text;
	if (!file.FileExists() || !file.LoadStringData(text)) return row;
	Config config;
	Data::Log("map_terrain", Data::ParseInto(text, Data::GameStrictness(), config));
	const std::string stem = gameSetup ? Core::TerrainTypes::MapStem(gameSetup->MapFileName()) : std::string();
	for (const Row& r : config.maps)
		if (Core::TerrainTypes::MatchesMap(r.map, stem, name)) {
			row = r;
			break;
		}
	return row;
}

} // namespace KT1::MapOverlay
