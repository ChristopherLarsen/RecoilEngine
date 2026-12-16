/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Quick-select keys: by domain, on screen, extractors, radars (port 17-148, 153, 154, 155). No engine include.

#ifndef KT1_CORE_INPUT_PICK_H
#define KT1_CORE_INPUT_PICK_H

#include "Split.h"

namespace KT1::Core::Input {

enum class Pick {
	All, Land, Air, Naval, NavalSonar, NavalNoSonar, AirNoTransport, Transports,
	Engineers, IdleEngineers, BuildingEngineers, Factories, Consumers,
	Extractors, IdleExtractors, UpgradingExtractors, Radars,
	AirGunships, AirBombers, AirTorpedo, AirFighters, IdleAirScouts,   // port 17-147
	ExpLand, ExpAir, Indirect, Direct, Subs, Battleships, T1Engineers,   // port 17-149
	MissileLaunchers, DroneStations,
	SurfaceBombers, MobileFactories, StationDrones, T2Stations,
	Count
};
inline constexpr std::array<const char*, static_cast<size_t>(Pick::Count)> PICKS{
	"all", "land", "air", "naval", "naval_sonar", "naval_nosonar", "air_notransport", "transports",
	"engineers", "idle_engineers", "building_engineers", "factories", "consumers",
	"extractors", "idle_extractors", "upgrading_extractors", "radars",
	"air_gunships", "air_bombers", "air_torpedo", "air_fighters", "air_idle_scouts",
	"exp_land", "exp_air", "indirect", "direct", "subs", "battleships", "t1_engineers",
	"missile_launchers", "drone_stations", "surface_bombers", "mobile_factories", "station_drones", "t2_stations"};

// what the keys read of one unit
struct PickFacts {
	Kind kind;
	bool factory = false, command = false, transport = false, sonar = false, radar = false, extractor = false;
	bool idle = false, working = false, upgrading = false, spending = false;
	std::string code;                     // the unit's eco_code, e.g. "T2-AIR-GUN-A"
};

// whether a dash-separated word of the unit code is exactly this token
inline bool HasToken(const std::string& code, const char* token) {
	for (size_t at = 0; at <= code.size();) {
		const auto end = std::min(code.find('-', at), code.size());
		if (code.compare(at, end - at, token) == 0 && end - at == std::char_traits<char>::length(token)) return true;
		at = end + 1;
	}
	return false;
}

inline PickFacts DefinitionPicks(const HudKit::Def& d, const DefExtra& extra) {
	PickFacts f;
	f.kind = KindOf(d, extra);
	f.factory = d.ProductionFactory();
	f.command = d.CommandUnit();
	f.transport = d.CargoTransport();
	f.extractor = d.Extractor();
	f.code = d.Param("eco_code");
	// A ship with a sonar radius isn't a mobile sonar platform. Select by role on the roster.
	f.sonar = HasToken(f.code, "SONAR") || (f.code.empty() && d.sonar > 0);
	f.radar = HasToken(f.code, "RADAR") || HasToken(f.code, "OMNI") || (f.code.empty() && d.radar > 0);
	return f;
}

inline bool Bomber(const PickFacts& u) {
	return u.kind.layer == Layer::Air && (HasToken(u.code, "BOMB") || HasToken(u.code, "HBOMB")
		|| HasToken(u.code, "FB") || HasToken(u.code, "TORP"));
}

// DESIGN: the land, air and naval keys pick the army: mobile units without engineers and the command unit
inline bool Picked(Pick p, const PickFacts& u) {
	const bool army = !u.kind.immobile && !u.kind.engineer && !u.command;
	const bool air = army && u.kind.layer == Layer::Air, naval = army && u.kind.layer == Layer::Naval;
	switch (p) {
		case Pick::All: return true;
		case Pick::Land: return army && u.kind.layer == Layer::Land;
		case Pick::Air: return air;
		case Pick::Naval: return naval;
		case Pick::NavalSonar: return naval && u.sonar;
		case Pick::NavalNoSonar: return naval && !u.sonar;
		case Pick::AirNoTransport: return air && !u.transport;
		case Pick::Transports: return air && u.transport;
		case Pick::Engineers: return u.kind.engineer;
		case Pick::IdleEngineers: return u.kind.engineer && u.idle;
		case Pick::BuildingEngineers: return u.kind.engineer && u.working;
		case Pick::Factories: return u.factory;
		case Pick::Consumers: return u.spending;
		case Pick::Extractors: return u.extractor;
		case Pick::IdleExtractors: return u.extractor && !u.upgrading;
		case Pick::UpgradingExtractors: return u.extractor && u.upgrading;
		case Pick::Radars: return u.radar && u.kind.immobile;
		// DESIGN: the class keys read the code's words (GUN, BOMB, TORP, FIGHT, SCOUT, MEGA, ARTY, SUB, BATT ...)
		case Pick::AirGunships: return air && HasToken(u.code, "GUN");
		case Pick::AirBombers: return air && Bomber(u);
		case Pick::SurfaceBombers: return air && Bomber(u) && !HasToken(u.code, "TORP");
		case Pick::AirTorpedo: return air && HasToken(u.code, "TORP");
		case Pick::AirFighters: return air && HasToken(u.code, "FIGHT");
		case Pick::IdleAirScouts: return air && HasToken(u.code, "SCOUT") && u.idle;
		case Pick::ExpLand: return army && u.kind.layer == Layer::Land && HasToken(u.code, "MEGA");
		case Pick::ExpAir: return air && (HasToken(u.code, "MEGA") || HasToken(u.code, "ORBIT"));
		case Pick::Indirect: return army && u.kind.layer == Layer::Land && (HasToken(u.code, "ARTY") || HasToken(u.code, "MML") || HasToken(u.code, "MSL"));
		case Pick::Direct: return army && u.kind.layer == Layer::Land && (HasToken(u.code, "TANK") || HasToken(u.code, "ASSAULT") ||
			HasToken(u.code, "BOT") || HasToken(u.code, "LTANK") || HasToken(u.code, "AMPH"));
		case Pick::Subs: return naval && (HasToken(u.code, "SUB") || HasToken(u.code, "STRIKESUB"));
		case Pick::Battleships: return naval && HasToken(u.code, "BATT");
		case Pick::T1Engineers: return u.kind.engineer && u.kind.tier == 1;
		// DESIGN (17-155): the tactical missile launchers and the drone (pod) stations are read from the code's words
		case Pick::MissileLaunchers: return u.kind.immobile && HasToken(u.code, "TML");
		case Pick::DroneStations: return u.kind.immobile && HasToken(u.code, "ENGSTN");
		case Pick::T2Stations: return u.kind.tier == 2 && Picked(Pick::DroneStations, u);
		case Pick::StationDrones: return u.kind.layer == Layer::Air && HasToken(u.code, "DRONE");
		case Pick::MobileFactories: return u.factory && !u.kind.immobile;
		default: return false;
	}
}

// the idle extractor of the lowest tier, the nearest of those to the point
inline std::optional<int> NextExtractor(const std::vector<std::pair<Member, PickFacts>>& units, float x, float z) {
	const Member* best = nullptr;
	float bestAway = 0;
	for (const auto& [u, facts]: units) {
		if (!Picked(Pick::IdleExtractors, facts)) continue;
		const float away = (u.x - x) * (u.x - x) + (u.z - z) * (u.z - z);
		if (best == nullptr || u.kind.tier < best->kind.tier || (u.kind.tier == best->kind.tier && away < bestAway)) {
			best = &u;
			bestAway = away;
		}
	}
	return best == nullptr ? std::nullopt : std::optional<int>(best->id);
}

} // namespace KT1::Core::Input

#endif
