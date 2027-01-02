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
	Ident::Unit is;                       // what the unit is
	bool afar = false;                    // its weapon reaches far over others, as a missile launcher's
};

inline PickFacts DefinitionPicks(const HudKit::Def& d, const DefExtra& extra) {
	PickFacts f;
	f.kind = KindOf(d, extra);
	f.factory = d.ProductionFactory();
	f.command = d.CommandUnit();
	f.transport = d.CargoTransport();
	f.extractor = d.Extractor();
	f.is = d.ident;
	f.afar = f.is.In({Ident::Role::Artillery, Ident::Role::Missile}) || (f.is.Is(Ident::Role::Emp) && d.Param("ai_kind") == "arty");
	// A ship with a sonar radius isn't a mobile sonar platform. Select by role on the roster.
	f.sonar = f.is.Is(Ident::Role::Sonar) || (!f.is.Listed() && d.sonar > 0);
	f.radar = f.is.In({Ident::Role::Radar, Ident::Role::Omni}) || (!f.is.Listed() && d.radar > 0);
	return f;
}

inline bool Bomber(const PickFacts& u) {
	return u.kind.layer == Layer::Air && (u.is.Bombs() || u.is.Is(Ident::Role::Torpedo));
}

inline bool Fighter(const PickFacts& u) { return u.is.Is(Ident::Role::Fighter) || (u.is.Is(Ident::Role::FighterBomber) && !u.is.Bombs()); }

// DESIGN: the land, air and naval keys pick the army: mobile units without engineers and the command unit
inline bool Picked(Pick p, const PickFacts& u) {
	using enum Ident::Role;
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
		case Pick::Engineers: return u.kind.engineer || u.command;   // PARITY: lua.nx2 lua/keymap/keyactions.lua:206, 242: the category ENGINEER holds the commanders
		case Pick::IdleEngineers: return u.kind.engineer && u.idle;
		case Pick::BuildingEngineers: return u.kind.engineer && u.working;
		case Pick::Factories: return u.factory;
		case Pick::Consumers: return u.spending;
		case Pick::Extractors: return u.extractor;
		case Pick::IdleExtractors: return u.extractor && !u.upgrading;
		case Pick::UpgradingExtractors: return u.extractor && u.upgrading;
		case Pick::Radars: return u.radar && u.kind.immobile;
		// DESIGN: the class keys read the code's words (GUN, BOMB, TORP, FIGHT, SCOUT, MEGA, ARTY, SUB, BATT ...)
		case Pick::AirGunships: return air && u.is.Is(Gunship);
		case Pick::AirBombers: return air && Input::Bomber(u);
		case Pick::SurfaceBombers: return air && Input::Bomber(u) && !u.is.Is(Torpedo);
		case Pick::AirTorpedo: return air && u.is.Is(Torpedo);
		case Pick::AirFighters: return air && Input::Fighter(u);
		case Pick::IdleAirScouts: return air && u.is.Is(Scout) && u.idle;
		case Pick::ExpLand: return army && u.kind.layer == Layer::Land && u.is.Is(Giant);
		case Pick::ExpAir: return air && u.is.In({Giant, Orbital});
		case Pick::Indirect: return army && u.kind.layer == Layer::Land && u.afar;
		case Pick::Direct: return army && u.kind.layer == Layer::Land && u.is.In({Tank, Assault, Bot, Hover, Amphibious, Emp}) && !u.afar;
		case Pick::Subs: return naval && u.is.In({Submarine, MissileSub});
		case Pick::Battleships: return naval && u.is.Is(Battleship);
		case Pick::T1Engineers: return u.kind.engineer && u.kind.tier == 1;
		// DESIGN (17-155): the tactical missile launchers and the drone (pod) stations are read from the code's words
		case Pick::MissileLaunchers: return u.kind.immobile && u.is.Is(MissileLauncher);
		case Pick::DroneStations: return u.kind.immobile && u.is.Is(EngineeringStation);
		case Pick::T2Stations: return u.kind.tier == 2 && Picked(Pick::DroneStations, u);
		case Pick::StationDrones: return u.kind.layer == Layer::Air && u.is.Is(Drone) && !u.is.Helper();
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
