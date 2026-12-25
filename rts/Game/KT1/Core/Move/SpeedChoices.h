/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: which of two equal-result code paths the simulation takes, for the whole match. Engine-free.
// These were per-machine settings. A flaw in one path was then a desync between players with different settings, so they are match
// options (the setting's name in lower case), the same on every client. Read once per match, before the map loads (CGame::LoadMap):
// never keep a copy in a static, the next match in this process may have other options.

#ifndef KT1_CORE_MOVE_SPEED_CHOICES_H
#define KT1_CORE_MOVE_SPEED_CHOICES_H

#include <algorithm>
#include <charconv>
#include <string>

namespace KT1::Core::Move {

struct SpeedChoices {
	// DESIGN: 1 empty point steps, 2 structure gap filter, 4 known vision cells, 8 ground mover fast cast,
	// 16 search-local collision origin, 32 exact dry ground, 64 search-local terrain, 128 lazy traffic checks
	int pathProbe = 79;
	// DESIGN: 1 give-way distance test on copies, 2 remembered gap tests and pressed units' lines, 4 check them against the plain ones and log a difference,
	// 8 the give-way look leaves out who cannot cross (CrossField.h),
	// 16 a line test reads each square once, down the middle and at the sides (LineSquares.h), and a crowd look tests its lines only with a standing unit on the way,
	// 32 the ground step looks for a deck only near a unit that may carry one, and keeps no water line record of a unit under way
	// 64 no look for a gap between structures where none stands within reach, 128 the give-way look leaves out whole quads that drive its way (LineCone)
	int crowdFast = 251;
	int amoveAhead = 1;     // the attack-move's walk asks for its fights on all threads before it (AMoveStep.h AheadAsk); 2 checks each answer against a fresh one
	int patrol = 3;         // DESIGN: 1 bounded queue reads, 2 sensor presence lookup
	int pathFast = 0;       // DESIGN: SupComPathFast: 0 stock, 1 on, 2 on and cross-checked against stock
	bool field = true;      // compact movement and path occupancy broad phase
	bool earlyStop = true;  // SupComPathEarlyStop: a walled-in start returns no path at once
};

// a whole number held to lo..hi; anything else is the default
inline int OptionNumber(const std::string& v, int def, int lo, int hi) {
	int n = 0;
	const auto [end, error] = std::from_chars(v.data(), v.data() + v.size(), n);
	return (error == std::errc() && end == v.data() + v.size()) ? std::clamp(n, lo, hi) : def;
}

// options: the match options by lower-case name
template<typename Options>
SpeedChoices ReadSpeedChoices(const Options& options) {
	const auto read = [&](const char* name, int def, int hi) {
		const auto it = options.find(name);
		return it == options.end() ? def : OptionNumber(it->second, def, 0, hi);
	};
	SpeedChoices c;
	c.pathProbe = read("kt1pathprobe", c.pathProbe, 255);
	c.crowdFast = read("kt1crowdfast", c.crowdFast, 255);
	c.amoveAhead = read("kt1amoveahead", c.amoveAhead, 2);
	c.patrol = read("kt1patrolprobe", c.patrol, 3);
	c.pathFast = read("supcompathfast", c.pathFast, 2);
	c.field = read("kt1fieldprobe", c.field, 1) != 0;
	c.earlyStop = read("pathearlystop", c.earlyStop, 1) != 0;
	return c;
}

inline SpeedChoices matchSpeed;   // this match's choices

} // namespace KT1::Core::Move

#endif
