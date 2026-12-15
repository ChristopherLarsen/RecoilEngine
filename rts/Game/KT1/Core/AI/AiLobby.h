/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the lobby's computer-opponent rows (15-038), read from their option texts. No engine include.

#ifndef KT1_CORE_AI_AILOBBY_H
#define KT1_CORE_AI_AILOBBY_H

#include <algorithm>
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

inline bool Number(const std::string& s) { return !s.empty() && (std::isdigit(static_cast<unsigned char>(s[0])) != 0 || s[0] == '.'); }

inline float LobbyMult(const std::string& s, float fallback) {
	return Number(s) ? std::clamp(static_cast<float>(std::atof(s.c_str())), MULT_MIN, MULT_MAX) : fallback;
}
inline float LobbyTml(const std::string& s) { return Number(s) ? std::clamp(static_cast<float>(std::atof(s.c_str())), 0.0f, TML_MAX) : 0.0f; }
inline int LobbyCount(const std::string& s, int fallback) {
	if (s == "unlimited") return UNLIMITED;
	return Number(s) ? std::clamp(std::atoi(s.c_str()), 0, EXPANSIONS_MAX) : fallback;
}

// opt: the option's text by key, "" when not given
inline Lobby ReadLobby(const std::function<std::string(const char*)>& opt) {
	Lobby l;
	l.cheatMult = LobbyMult(opt("ai_cheat_mult"), MULT_DEFAULT);
	l.buildMult = LobbyMult(opt("ai_build_mult"), MULT_DEFAULT);
	l.tmlRandom = LobbyTml(opt("ai_tml_random"));
	l.land = LobbyCount(opt("ai_land_expansions"), LAND_DEFAULT);
	l.naval = LobbyCount(opt("ai_naval_expansions"), NAVAL_DEFAULT);
	l.omni = opt("ai_omni") != "0";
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
