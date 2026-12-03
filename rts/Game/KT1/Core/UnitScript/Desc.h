/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: the animation descriptor (customParams.pm_desc; scripts/pm/anim.lua A.Parse). No engine include.
// "key=value;key=value": spin<n>=<axis>:<degrees per second> are the spinners, a_t<n>=key:value,... the weapon rows, and
// a_trail, a_wl, a_idle are lists split by "|" ("-" is none). Every other value is text, read as a number on request.

#ifndef KT1_CORE_UNITSCRIPT_DESC_H
#define KT1_CORE_UNITSCRIPT_DESC_H

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::UnitScript {

// Lua tonumber of a whole string; false: not a number
bool ToNumber(std::string_view s, float& out);

struct Spinner {
	std::string name;
	int axis = 1;          // 0 x, 1 y, 2 z
	float dps = 0;
};

// a weapon row (a_t<n>); a missing row has the defaults (pm/aim.lua Init)
struct TurretRow {
	std::string aim = "traverse_elevate", order = "single", recoil = "none";
	int mount = 0;         // 0: the weapon's own number
	int barrels = 1;
	bool dual = false, unpack = false, unpackLocks = false, beam = false;
};

struct Desc {
	std::map<std::string, std::string> values;
	std::vector<Spinner> spins;            // by name
	std::map<int, TurretRow> turrets;      // by weapon number (from 1)
	std::vector<std::string> trail, wl;

	bool Has(const std::string& key) const { return values.contains(key); }
	std::string Str(const std::string& key, const char* fallback = "") const;
	float Num(const std::string& key, float fallback) const;   // tonumber(D[key]) or fallback
	bool Is1(const std::string& key) const { return Num(key, 0) == 1; }
	bool Other(const std::string& key) const { return Has(key) && Str(key) != "none"; }   // present and not "none"
};

Desc Parse(std::string_view text);

} // namespace KT1::Core::UnitScript

#endif
