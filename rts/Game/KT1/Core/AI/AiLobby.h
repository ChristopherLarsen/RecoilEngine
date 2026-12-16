/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the lobby's computer-opponent rows (15-038), read from their option texts. No engine include.

#ifndef KT1_CORE_AI_AILOBBY_H
#define KT1_CORE_AI_AILOBBY_H

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <functional>
#include <string>

namespace KT1::Core::AI {

constexpr float MULT_MIN = 0.5f;          // PARITY:CheatMult the lowest multiplier the lobby offers
constexpr float MULT_MAX = 5.9f;          // PARITY:CheatMult the highest
constexpr float MULT_DEFAULT = 1.5f;      // PARITY:CheatMult the lobby's default, for income and build rate alike
constexpr float TML_MAX = 20.0f;          // PARITY:TMLRandom percent, the widest scatter offered
constexpr int LAND_DEFAULT = 5;           // PARITY:LandExpansionsAllowed
constexpr int NAVAL_DEFAULT = 4;          // PARITY:NavalExpansionsAllowed
constexpr int EXPANSIONS_MAX = 8;         // PARITY:LandExpansionsAllowed the highest count offered below unlimited
constexpr int UNLIMITED = -1;

struct Lobby {
	float cheatMult = MULT_DEFAULT;       // a cheating army's mass and energy production
	float buildMult = MULT_DEFAULT;       // a cheating army's build rate
	float tmlRandom = 0;                  // percent; 0: tactical missiles land where aimed
	int land = LAND_DEFAULT, naval = NAVAL_DEFAULT;   // UNLIMITED: no cap
	bool omni = true;                     // a cheating army sees the whole map
};

inline bool Number(const std::string& s) {
	const auto dot = s.find('.');
	return !s.empty() && s != "." && (dot == std::string::npos || s.find('.', dot + 1) == std::string::npos)
		&& s.find_first_not_of("0123456789.") == std::string::npos;
}

inline float LobbyMult(const std::string& s, float fallback) {
	return Number(s) ? std::clamp(static_cast<float>(std::atof(s.c_str())), MULT_MIN, MULT_MAX) : fallback;
}
inline float LobbyTml(const std::string& s) { return Number(s) ? std::clamp(static_cast<float>(std::atof(s.c_str())), 0.0f, TML_MAX) : 0.0f; }
inline int LobbyCount(const std::string& s, int fallback) {
	if (s == "unlimited" || s == "99" || s == "99999") return UNLIMITED;   // match registry, original lobby
	int count;
	const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), count);
	return ec == std::errc() && end == s.data() + s.size() && count >= 0 ? std::min(count, EXPANSIONS_MAX) : fallback;
}

// opt: the option's text by key, "" when not given
inline Lobby ReadLobby(const std::function<std::string(const char*)>& opt) {
	Lobby l;
	// The setup rows use multipliers. In the match registry, income is
	// an additional percentage and build is a percentage of normal work.
	const auto income = opt("ai_cheat_income");
	const auto build = opt("ai_build_multiplier");
	const auto percent = [](const std::string& s, float base) {
		return Number(s) ? std::clamp(base + static_cast<float>(std::atof(s.c_str())) / 100, MULT_MIN, MULT_MAX) : MULT_DEFAULT;
	};
	l.cheatMult = LobbyMult(opt("ai_cheat_mult"), percent(income, 1));
	l.buildMult = LobbyMult(opt("ai_build_mult"), percent(build, 0));
	l.tmlRandom = LobbyTml(opt("ai_tml_random"));
	l.land = LobbyCount(opt("ai_land_expansions"), LobbyCount(opt("ai_land_expansion"), LAND_DEFAULT));
	l.naval = LobbyCount(opt("ai_naval_expansions"), LobbyCount(opt("ai_naval_expansion"), NAVAL_DEFAULT));
	auto omni = opt("ai_omni");
	if (omni.empty()) omni = opt("ai_omniscience");
	l.omni = omni != "0" && omni != "false" && omni != "off";
	return l;
}

// a tactical missile's miss on one axis, in elmos: u is a uniform draw in [0, 1]; the spread is the percent over 5
// map units each side halved (PARITY:TMLRandom)
inline float TmlMiss(float percent, float u, float elmosPerMapUnit) { return (u * percent - percent / 2) / 5 * elmosPerMapUnit; }

// the expanders cap after the lobby's land count
inline float ExpandCap(float cap, int land) { return land == UNLIMITED ? cap : std::min(cap, static_cast<float>(land)); }
// PARITY: NavalExpansionsAllowed, NavalBaseCheck - a naval base only while the AI has fewer than the lobby's count (0: none)
inline bool NavalBaseAllowed(int bases, int naval) { return naval == UNLIMITED || bases < naval; }

} // namespace KT1::Core::AI

#endif
