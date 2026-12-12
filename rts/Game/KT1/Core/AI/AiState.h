/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: what the computer opponents remember (the Lua's `teams` and its caches), all of it saved. No engine include.
// Frames are floats where the Lua's could be fractional (a whole number of steps plus seconds times the rate).

#ifndef KT1_CORE_AI_STATE_H
#define KT1_CORE_AI_STATE_H

#include <memory>
#include <tuple>

#include "Game/KT1/Core/AI/AiTypes.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::AI {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when what SaveState writes changes
constexpr float NEVER = -1;            // DESIGN: no frame (the Lua's nil)

struct TeamJob { float start = 0; std::string what; int target = NONE; };
enum class Phase : uint8_t { Stage, Target, Final };
const char* PhaseName(Phase p);

struct Point2 { float x = 0, z = 0; };

struct Wave {
	int id = 0;
	std::vector<int> units;
	Point2 stage, target, goal;
	Phase phase = Phase::Stage;
	float since = 0;
	std::string move;                                           // empty: none
	float stageWait = NEVER, walkAt = NEVER, retarget = 0;
	bool hasFinalLog = false;
	float finalLog = 0;
};

struct Carried { float x = 0, z = 0, tx = 0, tz = 0; int transport = NONE; float from = 0, again = NEVER; };

struct Reserve { int unit = NONE; int def = NONE; float x = 0, z = 0; };

struct Team {
	int team = 0;
	std::string setting, side;
	float sx = 0, sz = 0, gx = 0, gz = 0, rx = 0, rz = 0, hx = 0, hz = 0, ex = 0, ez = 0;
	bool hasWater = false;
	Point2 water;
	bool waterLine = false;
	std::string mapKind = "land";
	std::map<int, TeamJob> jobs;
	std::map<int, float> retask, nextPoll;
	std::set<int> pool, expanders;
	std::map<int, int> inWave;                                  // unit -> wave id
	std::vector<Wave> waves;
	float waveSize = 0;
	bool firstOrder = false, storeOffered = false, navUpgraded = false, scouted = false, scoutDue = false, firstCombat = false;
	bool capHeld = false, landBlocked = false, detour = false, heldRest = false, firstSent = false, fleetOut = false;
	std::array<float, 2> lowSince = {NEVER, NEVER};             // mass, energy
	bool hasEcoKey = false;
	std::string ecoKey, phase;
	float upgrades = 0;
	float threatUntil = 0, facPending = 0, noStoreSpotLog = 0, noTechSpotLog = 0, pdUntil = 0;
	std::array<float, 2> storePending = {NEVER, NEVER};         // mstor, estor
	float airSeen = NEVER, lastScout = 0;
	int scoutAlive = NONE, scoutN = 0;
	float landSeq = 0, airSeq = 0, navSeq = 0;
	std::map<int, float> engOrder, defenders, defendUntil, landedUnits;
	std::map<std::string, int> roleSeq;
	bool hasTplBase = false;
	Mix tplBase;
	bool hasEff = false;
	float effMass = 0, effEnergy = 0, effFrame = NEVER;
	std::set<int> noCarry, carryBusy;
	std::map<int, Carried> carried;
	std::vector<int> navPool;
	std::map<std::tuple<int, int>, Reserve> reserves;           // by trunc x/z: a builder's queued build (BLD-005 v3)
};

struct Sighting { std::string kind; float frame = 0, first = 0, x = 0, z = 0, cost = 0; };
struct AllySeen { float frame = NEVER; std::map<int, Sighting> units; };
struct Claim { int team = 0; float until = 0; };
struct PointClaim { int unit = NONE; float until = 0; };

struct Route { float frame = 0, len = 0; bool ok = false; std::vector<Point2> pts; };
struct Paths {
	using Key = std::tuple<std::string, int, int, int, int>;    // move class, from cell, to cell
	float frame = NEVER;
	float used = 0, size = 0, queries = 0, hits = 0, pending = 0;
	std::map<Key, std::shared_ptr<const Route>> cache;
};

using SpotKey = std::tuple<int, int, int>;                      // def, anchor
using NoSpotKey = std::tuple<int, int, int, float>;             // and the reach
using DryKey = std::tuple<int, int, float, float>;
using LandKey = std::tuple<std::vector<int>, int, int>;

struct State {
	bool started = false;                                       // the first frame ran
	std::set<int> waiting;                                      // the armies to set up then
	int usingTeam = NONE;                                       // whose values are in use (the Lua's Use)
	int nextWave = 1;
	std::map<int, Team> teams;
	std::map<int, AllySeen> seen;                               // by ally team
	std::map<int, std::map<std::string, Claim>> claims;         // by ally team: targets an allied AI attacks
	std::map<int, PointClaim> points;                           // by resource point (index from 0)
	Paths paths;
	std::map<SpotKey, int> firstRing;
	std::map<NoSpotKey, float> noSpotUntil;
	std::map<DryKey, bool> dry;
	std::map<LandKey, Point2> landing;
};

void SaveState(const State& s, Registry::Writer& out);
bool LoadState(State& s, Registry::Reader& in);                 // false: cut short or not in order

} // namespace KT1::Core::AI

#endif
