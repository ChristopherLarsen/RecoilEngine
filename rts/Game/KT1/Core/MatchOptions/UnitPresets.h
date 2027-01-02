/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Unit restrictions beyond the tier presets (15-070): named presets (no nukes, no artillery, ...) and a per-unit
// picker over our unit families. A family is an eco code without its faction suffix ("T3-STRIKE" covers
// T3-STRIKE-A, -X, -Y, -Z). Engine-free: the menu writes restrict_presets / restrict_codes, MakeSetup reads them.
#ifndef KT1_CORE_MATCHOPTIONS_UNITPRESETS_H
#define KT1_CORE_MATCHOPTIONS_UNITPRESETS_H

#include <string>

namespace KT1::Core::MatchOptions {

struct UnitPreset {
	const char* key;    // the word in restrict_presets; text skirmish.restr.p.<key>
	const char* cats;   // Categories() words it bans, space separated
	const char* codes;  // unit families it bans, space separated
	const char* keep = "";   // Categories() words and unit families its categories leave alone
	const char* upgrades = "";   // command unit and deputy upgrades it bans, space separated
};

// PARITY:UnitsRestrictions the original lobby's named restriction presets, mapped onto our categories and families
// PARITY:MR6 (lua.nx2 UnitsRestrictions.lua:79-83): land and hover leave engineers alone, land url0401 too, air the drones and the satellite and
// takes the air pads, naval takes the naval factories and leaves the sonar platforms
inline constexpr UnitPreset UNIT_PRESETS[] = {
	{"nukes", "", "T3-STRIKE T4-STRIKE T3-NAV-STRIKESUB"},
	{"anti_nukes", "", "T3-SABM"},
	{"artillery", "", "T2-ARTY T3-ARTY"},
	{"tml", "", "T2-TML"},
	{"shields", "", "T2-SHIELD T3-SHIELD T2-LAND-SHIELD T3-LAND-SHIELD"},
	{"intel", "intel", "T3-OMNI T3-OPTICS T2-NAV-SONAR T3-NAV-SONAR"},
	{"engineering_stations", "", "T2-ENGSTN T3-ENGSTN"},
	{"transports", "", "T1-AIR-TRANS T2-AIR-TRANS T3-AIR-TRANS"},
	{"experimentals", "experimental", ""},
	{"game_enders", "experimental", "T3-STRIKE T4-STRIKE T3-ARTY"},
	{"air", "air", "T1-AIRPAD", "engineer T0-AIR-POD T2-AIR-DRONE T3-AIR-DRONE T4-AIR-ORBIT"},
	{"land", "land amphibious hover", "", "engineer T4-LAND-MEGA-X"},
	{"naval", "naval", "T1-FAC-NAV T2-FAC-NAV T3-FAC-NAV T2-SFAC-NAV T3-SFAC-NAV", "T2-NAV-SONAR T3-NAV-SONAR"},
	{"hover", "hover", "", "engineer"},
	// PARITY:MR6 (lua.nx2 UnitsRestrictions.lua:154, 176, 181-216): the presets that ban upgrades, units included. Only the Human (UEF) engineering
	// station goes with the drones. Its missile, small nuke, bubble shield, nanite missile and torpedo upgrades are not in our game (CMD-008)
	{"teleport", "", "T4-TELE", "", "TELE"},   // the owner 2027-01-02: the pads; the upgrade while the game still has it
	{"upgrade_economy", "", "", "", "RES"},
	{"engineer_drones", "", "T2-ENGSTN-A T3-ENGSTN-A T0-AIR-POD T2-AIR-DRONE T3-AIR-DRONE", "", "DRONE1 DRONE2 POD"},
	{"cloak", "", "", "", "CLOAK"},
	{"stealth_land", "", "T2-LAND-STEALTH T1-LAND-SCOUT-Z T4-LAND-MEGA-B-X", "", "STEALTH CLOAK"},
};

inline const UnitPreset* FindUnitPreset(const std::string& key) {
	for (const UnitPreset& p : UNIT_PRESETS) if (key == p.key) return &p;
	return nullptr;
}

// DESIGN the per-unit picker's list: our unit families (eco codes without the faction suffix), by tier
inline constexpr const char* UNIT_FAMILIES[] = {
	"T1-AA", 	"T1-AIR-BOMB", 	"T1-AIR-FIGHT", 	"T1-AIR-GUN", 	"T1-AIR-SCOUT", 	"T1-AIR-TRANS", 	"T1-AIRPAD", 	"T1-AMPH-TANK", 	"T1-ENG",
	"T1-ESTOR", 	"T1-FAC-AIR", 	"T1-FAC-LAND", 	"T1-FAC-NAV", 	"T1-HOVER-TANK", 	"T1-HYDRO", 	"T1-LAND-AA", 	"T1-LAND-ARTY", 	"T1-LAND-BOT",
	"T1-LAND-SCOUT", 	"T1-LAND-TANK", 	"T1-MEX", 	"T1-MSTOR", 	"T1-NAV-AA", 	"T1-NAV-FRIG", 	"T1-NAV-SUB", 	"T1-PD",
	"T1-PGEN", 	"T1-RADAR", 	"T1-SONAR", 	"T1-TORP", 	"T1-WALL", 	"T2-AA", 	"T2-ABM", 	"T2-AIR-BOMB",
	"T2-AIR-DRONE", 	"T2-AIR-FB", 	"T2-AIR-FIGHT", 	"T2-AIR-GUN", 	"T2-AIR-SUICIDE", 	"T2-AIR-TORP", 	"T2-AIR-TRANS", 	"T2-ARTY", 	"T2-COUNTER",
	"T2-ENG", 	"T2-ENGSTN", 	"T2-FAC-AIR", 	"T2-FAC-LAND", 	"T2-FAC-NAV", 	"T2-HOVER-TANK", 	"T2-LAND-AA", 	"T2-LAND-AMPH",
	"T2-LAND-ASSAULT", 	"T2-LAND-FLAK", 	"T2-LAND-MML", 	"T2-LAND-MSL", 	"T2-LAND-SHIELD", 	"T2-LAND-STEALTH", 	"T2-LAND-SUICIDE", 	"T2-LAND-TANK",
	"T2-MEX", 	"T2-MFAB", 	"T2-NAV-CRUISER", 	"T2-NAV-DEST", 	"T2-NAV-FRIG", 	"T2-NAV-SONAR", 	"T2-NAV-SUB", 	"T2-PD",
	"T2-PGEN", 	"T2-RADAR", 	"T2-SFAC-AIR", 	"T2-SFAC-LAND", 	"T2-SFAC-NAV", 	"T2-SHIELD", 	"T2-SONAR", 	"T2-TML",
	"T2-TORP", 	"T3-AA", 	"T3-AIR-BOMB", 	"T3-AIR-DRONE", 	"T3-AIR-FIGHT", 	"T3-AIR-GUN", 	"T3-AIR-HBOMB", 	"T3-AIR-SCOUT",
	"T3-AIR-TORP", 	"T3-AIR-TRANS", 	"T3-AMPH-TANK", 	"T3-ARTY", 	"T3-COUNTER", 	"T3-ENG", 	"T3-ENGSTN", 	"T3-FAC-AIR", 	"T3-FAC-LAND",
	"T3-FAC-NAV", 	"T3-GATE", 	"T3-LAND-ARTY", 	"T3-LAND-ASSAULT", 	"T3-LAND-DEPUTY", 	"T3-LAND-LTANK", 	"T3-LAND-MSL", 	"T3-LAND-SHIELD", 	"T3-MEX",
	"T3-MFAB", 	"T3-NAV-BATT", 	"T3-NAV-CARR", 	"T3-NAV-SONAR", 	"T3-NAV-STRIKESUB", 	"T3-NAV-SUB", 	"T3-OMNI", 	"T3-OPTICS",
	"T3-PD", 	"T3-PGEN", 	"T3-SABM", 	"T3-SFAC-AIR", 	"T3-SFAC-LAND", 	"T3-SFAC-NAV", 	"T3-SHIELD", 	"T3-STRIKE",
	"T3-TORP", 	"T4-AIR-MEGA", 	"T4-AIR-ORBIT", 	"T4-FAC-AIR", 	"T4-LAND-MEGA", 	"T4-MEGA", 	"T4-NAV-MEGA", 	"T4-PGEN",
	"T4-STRIKE", 	"T4-TELE",
};

// a unit's eco code belongs to `family`: the same code, or the code with a suffix after a dash
inline bool InFamily(const std::string& code, const std::string& family) {
	if (family.empty() || code.compare(0, family.size(), family) != 0) return false;
	return code.size() == family.size() || (code[family.size()] == '-'
		&& (code.size() == family.size() + 2 || code.size() == family.size() + 4));   // -A, or -B-X
}

} // namespace KT1::Core::MatchOptions

#endif
