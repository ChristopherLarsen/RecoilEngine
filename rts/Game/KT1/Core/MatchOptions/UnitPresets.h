/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Unit restrictions beyond the tier presets (15-070): named presets (no nukes, no artillery, ...) and a per-unit
// picker over our kinds of unit: tier, domain and role, of every race (Ident::Kind, "T3-BLD-SML"). One unit alone stands by its
// whole code. Engine-free: the menu writes restrict_presets / restrict_codes, MakeSetup reads them.
#ifndef KT1_CORE_MATCHOPTIONS_UNITPRESETS_H
#define KT1_CORE_MATCHOPTIONS_UNITPRESETS_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <string>

namespace KT1::Core::MatchOptions {

struct UnitPreset {
	const char* key;    // the word in restrict_presets; text skirmish.restr.p.<key>
	const char* cats;   // Categories() words it bans, space separated
	const char* codes;  // kinds of unit it bans, space separated
	const char* keep = "";   // Categories() words and kinds of unit its categories leave alone
	const char* upgrades = "";   // command unit and deputy upgrades it bans, space separated
};

// PARITY:UnitsRestrictions the original lobby's named restriction presets, mapped onto our categories and kinds
// PARITY:MR6 (lua.nx2 UnitsRestrictions.lua:79-83): land and hover leave engineers alone, land url0401 too, air the drones and the satellite and
// takes the air pads, naval takes the naval factories and leaves the sonar platforms
inline constexpr UnitPreset UNIT_PRESETS[] = {
	{"nukes", "", "T3-BLD-SML T4-BLD-SML T3-NAV-MSLSUB"},
	{"anti_nukes", "", "T3-BLD-SMD"},
	{"artillery", "", "T2-BLD-ARTY T3-BLD-ARTY"},
	{"tml", "", "T2-BLD-TML"},
	{"shields", "", "T2-BLD-SHIELD T3-BLD-SHIELD T2-LAND-SHIELD T3-LAND-SHIELD"},
	{"intel", "intel", "T3-BLD-OMNI T3-BLD-OPTICS T2-NAV-SONAR T3-NAV-SONAR"},
	{"engineering_stations", "", "T2-BLD-ENGSTN T3-BLD-ENGSTN"},
	{"transports", "", "T1-AIR-TRANS T2-AIR-TRANS T3-AIR-TRANS"},
	{"experimentals", "experimental", ""},
	{"game_enders", "experimental", "T3-BLD-SML T4-BLD-SML T3-BLD-ARTY"},
	{"air", "air", "T1-BLD-AIRPAD", "engineer T0-AIR-POD T2-AIR-DRONE T3-AIR-DRONE T4-AIR-ORBIT"},
	{"land", "land amphibious hover", "", "engineer T4-LAND-MEGA-X"},
	{"naval", "naval", "T1-BLD-FAC-NAV T2-BLD-FAC-NAV T3-BLD-FAC-NAV T2-BLD-ANNEX-NAV T3-BLD-ANNEX-NAV", "T2-NAV-SONAR T3-NAV-SONAR"},
	{"hover", "hover", "", "engineer"},
	// PARITY:MR6 (lua.nx2 UnitsRestrictions.lua:154, 176, 181-216): the presets that ban upgrades, units included. Only the Human (UEF) engineering
	// station goes with the drones. Its missile, small nuke, bubble shield, nanite missile and torpedo upgrades are not in our game (CMD-008)
	{"teleport", "", "T4-BLD-TELE", "", "TELE"},   // the owner 2027-01-02: the pads; the upgrade while the game still has it
	{"upgrade_economy", "", "", "", "RES"},
	{"engineer_drones", "", "T2-ENGSTN-A T3-ENGSTN-A T0-AIR-POD T2-AIR-DRONE T3-AIR-DRONE", "", "DRONE1 DRONE2 POD"},
	{"cloak", "", "", "", "CLOAK"},
	{"stealth_land", "", "T2-LAND-JAM T1-LAND-SCOUT-Z T4-LAND-MEGA-B-X", "", "STEALTH CLOAK"},
};

inline const UnitPreset* FindUnitPreset(const std::string& key) {
	for (const UnitPreset& p : UNIT_PRESETS) if (key == p.key) return &p;
	return nullptr;
}

// DESIGN the per-unit picker's list: our kinds of unit, by tier
inline constexpr const char* UNIT_KINDS[] = {
	"T1-AIR-BOMB", "T1-AIR-FIGHT", "T1-AIR-GUN", "T1-AIR-SCOUT", "T1-AIR-TRANS", "T1-BLD-AA", "T1-BLD-AIRPAD", "T1-BLD-FAC-AIR",
	"T1-BLD-FAC-LAND", "T1-BLD-FAC-NAV", "T1-BLD-HYDRO", "T1-BLD-MEX", "T1-BLD-MSTOR", "T1-BLD-PD", "T1-BLD-PGEN", "T1-BLD-PSTOR",
	"T1-BLD-RADAR", "T1-BLD-SONAR", "T1-BLD-TORP", "T1-BLD-WALL", "T1-LAND-AA", "T1-LAND-ARTY", "T1-LAND-BOT", "T1-LAND-ENG",
	"T1-LAND-SCOUT", "T1-LAND-TANK", "T1-NAV-AA", "T1-NAV-FRIG", "T1-NAV-SUB", "T2-AIR-BOMB", "T2-AIR-DRONE", "T2-AIR-FIGHT",
	"T2-AIR-FIGHTBOMB", "T2-AIR-GUN", "T2-AIR-MSL", "T2-AIR-TORP", "T2-AIR-TRANS", "T2-BLD-AA", "T2-BLD-ANNEX-AIR",
	"T2-BLD-ANNEX-LAND", "T2-BLD-ANNEX-NAV", "T2-BLD-ARTY", "T2-BLD-ENGSTN", "T2-BLD-FAC-AIR", "T2-BLD-FAC-LAND", "T2-BLD-FAC-NAV",
	"T2-BLD-JAM", "T2-BLD-MEX", "T2-BLD-MFAB", "T2-BLD-PD", "T2-BLD-PGEN", "T2-BLD-RADAR", "T2-BLD-SHIELD", "T2-BLD-SONAR",
	"T2-BLD-TMD", "T2-BLD-TML", "T2-BLD-TORP", "T2-LAND-AA", "T2-LAND-AMPH", "T2-LAND-ASSAULT", "T2-LAND-BOT", "T2-LAND-ENG",
	"T2-LAND-ENG-COMBAT", "T2-LAND-HOVER", "T2-LAND-JAM", "T2-LAND-MSL", "T2-LAND-SAPPER", "T2-LAND-SHIELD", "T2-LAND-TANK",
	"T2-NAV-CRUISER", "T2-NAV-DEST", "T2-NAV-ESCORT", "T2-NAV-FRIG", "T2-NAV-SONAR", "T2-NAV-SUB", "T3-AIR-BOMB", "T3-AIR-DRONE",
	"T3-AIR-FIGHT", "T3-AIR-FIGHTBOMB", "T3-AIR-GUN", "T3-AIR-SCOUT", "T3-AIR-TORP", "T3-AIR-TRANS", "T3-BLD-AA",
	"T3-BLD-ANNEX-AIR", "T3-BLD-ANNEX-LAND", "T3-BLD-ANNEX-NAV", "T3-BLD-ARTY", "T3-BLD-ENGSTN", "T3-BLD-FAC-AIR",
	"T3-BLD-FAC-LAND", "T3-BLD-FAC-NAV", "T3-BLD-GATE", "T3-BLD-MEX", "T3-BLD-MFAB", "T3-BLD-OMNI", "T3-BLD-OPTICS", "T3-BLD-PD",
	"T3-BLD-PGEN", "T3-BLD-SHIELD", "T3-BLD-SMD", "T3-BLD-SML", "T3-BLD-TORP", "T3-LAND-AA", "T3-LAND-AMPH", "T3-LAND-ARTY",
	"T3-LAND-ASSAULT", "T3-LAND-DEPUTY", "T3-LAND-EMP", "T3-LAND-ENG", "T3-LAND-MSL", "T3-LAND-SHIELD", "T3-LAND-TANK",
	"T3-NAV-BATT", "T3-NAV-CARR", "T3-NAV-MSLSUB", "T3-NAV-SONAR", "T3-NAV-SUB", "T4-AIR-GIANT", "T4-AIR-ORBIT", "T4-BLD-ARTY",
	"T4-BLD-FAC-AIR", "T4-BLD-PGEN", "T4-BLD-SML", "T4-BLD-TELE", "T4-LAND-GIANT", "T4-NAV-GIANT",
};

// `word` names this unit: its kind, or its whole code
inline bool Names(const std::string& word, const Ident::Unit& is, const std::string& code) {
	return !word.empty() && (word == code || Ident::ReadKind(word).Has(is));
}

} // namespace KT1::Core::MatchOptions

#endif
