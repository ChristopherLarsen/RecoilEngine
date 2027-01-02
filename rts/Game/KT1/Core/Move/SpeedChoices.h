/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: which of two equal-result code paths the simulation takes, for the whole match. Engine-free.
// These were per-machine settings. A flaw in one path was then a desync between players with different settings, so they are match
// options (the setting's name in lower case), the same on every client. Read once per match, before the map loads (CGame::LoadMap):
// never keep a copy in a static, the next match in this process may have other options.

#ifndef KT1_CORE_MOVE_SPEED_CHOICES_H
#define KT1_CORE_MOVE_SPEED_CHOICES_H

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <string>

namespace KT1::Core::Move {

struct SpeedChoices {
	// DESIGN: 1 empty point steps, 2 structure gap filter, 4 known vision cells, 8 ground mover fast cast,
	// 16 search-local collision origin, 32 exact dry ground, 64 search-local terrain, 128 lazy traffic checks
	int pathProbe = 79;
	// DESIGN: 1 give-way distance test on copies, 2 remembered gap tests and pressed units' lines, 4 check them against the plain ones and log a difference,
	// 8 the give-way look leaves out who cannot cross (CrossField.h),
	// 16 a line test reads each square once, down the middle and at the sides (LineSquares.h), and a crowd look tests its lines only with a standing unit on the way,
	// 32 the ground step looks for a deck only near a unit that may carry one, and keeps no water line record of a unit under way,
	// 64 a look for a gap in the terrain along the way leaves out open ground (OpenGround.h),
	// 128 the give-way look works out on its copies where the lines meet (CrossField.h, with 8),
	// 256 a look for a gap between structures reads only the squares that have had one, and none on ground without (Field.h),
	// 512 what each give-way look has to test is listed on all threads before the ground step (CrossField.h, with 8 and 128),
	// 1024 a search of a rectangle by mid point leaves out on the copies who is too far (QuadField),
	// 2048 the heights and the tilt under each unit are read on all threads before the ground step (WaterLineAhead.h, off until measured),
	// 4096 the movement step's serial passes ask the memory for the next units ahead of time (FetchAhead.h, off until measured)
	int crowdFast = 1787;
	int hashOnce = 27;       // DESIGN: HashOnce.h: 1 a ground mover's place is hashed once a step, 2 the headings turn on all threads (with 1), 4 check 2, 8 and 16 against the serial turn and log a difference,
	// 16 whom a unit gives way to is worked out on all threads from the steps of 8 (LookNote, with 8 and kt1crowdfast 8 and 128),
	// 8 each unit's own part of the ground step is worked out on all threads (StepAhead.h, with 1). Changes the checksum, not the match
	int stepReads = 0;       // DESIGN: check mode, never for play: is everything counted that changes what a step of kt1hashonce 8 has read? n: compared after every n-th unit's turn (Host/StepReadsCheck.h)
	int amoveAhead = 1;     // the attack-move's walk asks for its fights on all threads before it (AMoveStep.h AheadAsk); 2 checks each answer against a fresh one
	int amovePick = 0;      // DESIGN: 1 an attack-move's pick asks first what an enemy is worth, and looks at the route and the sight only for one that
	                        // would be taken (AMovePick.cpp PickByWorth): the same pick. Off until checked
	// DESIGN: reads made on all threads ahead of a serial pass of the step's listeners: 1 the held units' look (Formations::RunPass), 2 a formation
	// leader's members, 4 the busy units' turn (TurnStands), 8 the move tracking's facts, 16 check each answer against a fresh one and log a difference,
	// 32 the samples of units and shots for the effects (Fx::Publisher), 64 a structure's bonuses are summed over the structures that give (Adjacency),
	// 256 the guns' visits (Targeting/VisitsAhead.h, needs supcomscanfast), 512 the shots that meet nothing (Projectiles/ShotsAhead.h),
	// 1024 the reach fill goes over rows of bits (Move/ReachRows.h), 2048 the move tracking's look for traffic that drives ahead (needs 8)
	int listenAhead = 1903;
	// DESIGN: savings of the step: 1 a unit's script looks at its charges only while a gun may stand charged,
	// 2 what is near each shot is found on all threads (Projectiles/ShotsAhead.h), 4 the sync hashes take whole numbers, units on all threads
	// (another checksum, so never a setting of one machine), 8 check 1, 2 and 16 against the plain way and log a difference,
	// 16 a look whether a place is seen tries the circle that last showed it first (Lua/SupComIntIndex.cpp), 32 the pieces of a model that
	// did not stir are not saved again for the picture (CUnitHandler::UpdatePreFrame), 64 a walk clip finds its turns by table and a model's
	// pieces are placed in one pass (CUnitScript), 128 feet are set on the ground on all threads (GroundStance), 256 all threads look which
	// units' sight states change (CUnitHandler::UpdateUnitLosStates), 512 a redirected move's tie points are asked nearest first, and one surely
	// out of reach without a fill toward it (Orders/TieBreak.h, Move/ReachPockets.h). 8 checks these too
	int stepLight = 1015;
	int patrol = 3;         // DESIGN: 1 bounded queue reads, 2 sensor presence lookup
	int pathFast = 0;       // DESIGN: SupComPathFast: 0 stock, 1 on, 2 on and cross-checked against stock
	int orderAsk = 1;       // DESIGN: the rules' passes are asked about an order in the engine, without Lua (Host/PassHost.cpp); 2 checks those that say they have no part in it
	int orderSpread = 20400;   // DESIGN (Christopher, 31 December): group orders start this many units a step of 30 a second at most, whole groups at a time (Formations::Serve); 0 all at once;
	                        // over 10000: so many more, and a larger group starts over several steps too (FormationState.h SpreadSplits);
	                        // over 20000: one army's order to more units than that starts half now, half in the next step, at any step rate (SPREAD_HALVES)
	int ruleDirect = 7;     // DESIGN: 1 only builders with bots are looked at (Builders), 2 the rules' passes hear of a shot in the engine, without Lua (Host/PassHost.cpp), 4 of a unit's end too,
	                        // 8 of hits on units and map objects and of blasts too. Off until checked
	int findPlace = 0;      // DESIGN: an army's order looks for free places faster, for the same places: 1 the places given before are tested for a whole search at once
	                        // (FormationLayout.h SpiralTaken), 2 a square is asked once an order whether a path class can stand there (StandMemory.h)
	int rulesLight = 0;     // DESIGN: savings of the step's rules, each with the same result: 1 a sight mark is no neighbour of a structure (EconomyRules::System::Add),
	                        // 2 the detection asks lists of circles resolved once a step, not by name each time (Rules/Intel, SupComIntIndex::Look),
	                        // 4 the lists of sonars and cloak fields follow each source instead of being read again (IntelCoverage/SourceLists.h),
	                        // 8 check these against the plain way and log a difference,
	                        // 16 the move tracking's look for traffic ahead asks first after whom it found last, and stops at the first one (Orders/OrdersTrackPort.cpp),
	                        // 32 a sight or radar circle that moves leaves and enters only the squares that change (Lua/SupComIntIndex.cpp). Off until checked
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
	c.crowdFast = read("kt1crowdfast", c.crowdFast, 8191);
	c.hashOnce = read("kt1hashonce", c.hashOnce, 31);
	c.stepReads = read("kt1stepreads", c.stepReads, 100000);
	c.amoveAhead = read("kt1amoveahead", c.amoveAhead, 2);
	c.amovePick = read("kt1amovepick", c.amovePick, 1);
	c.listenAhead = read("kt1listenahead", c.listenAhead, 4095);
	c.stepLight = read("kt1steplight", c.stepLight, 1023);
	c.patrol = read("kt1patrolprobe", c.patrol, 3);
	c.pathFast = read("supcompathfast", c.pathFast, 2);
	c.orderAsk = read("kt1orderask", c.orderAsk, 2);
	c.orderSpread = read("kt1orderspread", c.orderSpread, 30000);
	c.ruleDirect = read("kt1ruledirect", c.ruleDirect, 15);
	c.findPlace = read("kt1findplace", c.findPlace, 3);
	c.rulesLight = read("kt1ruleslight", c.rulesLight, 63);
	c.field = read("kt1fieldprobe", c.field, 1) != 0;
	c.earlyStop = read("pathearlystop", c.earlyStop, 1) != 0;
	return c;
}

inline SpeedChoices matchSpeed;   // this match's choices

enum FindPlace : int { FIND_IN_ONE_GO = 1, FIND_REMEMBER = 2 };
enum RuleDirect : int { RULE_BOTS = 1, RULE_SHOTS = 2, RULE_DEATHS = 4, RULE_HITS = 8 };
enum ListenAhead : int { LISTEN_REST = 1, LISTEN_LEAD = 2, LISTEN_TURN = 4, LISTEN_TRACK = 8, LISTEN_CHECK = 16, LISTEN_FX = 32, LISTEN_GIVERS = 64, LISTEN_TARGETS = 256, LISTEN_SHOTS = 512, LISTEN_REACH = 1024, LISTEN_DRIVES = 2048 };
constexpr int LISTEN_FEW = 64;     // DESIGN: fewer units cost less than waking the threads
constexpr int LISTEN_CHUNK = 32;   // DESIGN: the least units a thread takes
inline bool ListensAhead(ListenAhead part, size_t units) { return (matchSpeed.listenAhead & part) != 0 && units >= LISTEN_FEW; }
inline bool ReachesInRows() { return (matchSpeed.listenAhead & LISTEN_REACH) != 0; }
enum StepLight : int { LIGHT_CHARGES = 1, LIGHT_NEAR = 2, LIGHT_HASH = 4, LIGHT_CHECK = 8, LIGHT_SIGHT = 16, LIGHT_SAVED = 32, LIGHT_CLIPS = 64, LIGHT_FEET = 128, LIGHT_SEEN = 256, LIGHT_TIES = 512 };
inline bool Light(StepLight part) { return (matchSpeed.stepLight & part) != 0; }
enum RulesLight : int { RULES_MARKS = 1, RULES_LOOKS = 2, RULES_SOURCES = 4, RULES_CHECK = 8, RULES_TRAFFIC = 16, RULES_CIRCLES = 32 };
inline bool Lighter(RulesLight part) { return (matchSpeed.rulesLight & part) != 0; }
inline bool ListenChecks() { return (matchSpeed.listenAhead & LISTEN_CHECK) != 0; }

} // namespace KT1::Core::Move

#endif
