/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, the deferred unit rules (unit_t36_rules.lua with gamedata/unit_t36.lua, ported as they are):
// scout deploy (REQ ANM-004 R3), the air launch leg and the dock float-out leg. No engine include.

#ifndef KT1_CORE_ECONOMY_RULES_T36_H
#define KT1_CORE_ECONOMY_RULES_T36_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <map>
#include <optional>
#include <span>
#include <string_view>

#include "Types.h"

namespace KT1::Core::EconomyRules::T36 {

enum class Kind : uint8_t { None, Scout, AirFactory, Dock };

// which rule a unit def name carries (unit_t36.lua T.Kind)
Kind KindOf(const Ident::Unit& is);

// the Lua's values (T.V and the gadget's exit margin), handed in before each use; the defaults stand until then
struct Values {
	float deployIdle = 0;      // handed in: seconds a still scout waits
	float deployPack = 0;      // handed in: no longer read: a scout is not held while it packs. Kept for the save
	float launchDist = 0;      // handed in: elmos straight out of an air factory
	float floatBase = 0;       // handed in: a dock's base float-out offset
	float floatStep = 0;       // handed in: its growth per footprint square of ship length
	float exitMargin = 0;      // handed in: open water between a dock and its ship
};

constexpr int FACINGS = 4;     // DESIGN (engine fact): build facings, 0 south, 1 east, 2 north, 3 west

Point FacingDir(int facing);
Point LaunchPoint(Point factory, int facing, const Values& v);
float FloatOffset(float length, const Values& v);
Point FloatPoint(Point factory, int facing, float length, const Values& v, float minOffset);

struct Exit {
	Point at;
	int facing = 0;
};
// the exit nearest the rally (none: the front)
Exit ExitPoint(Point factory, int facing, float length, std::optional<Point> rally, const Values& v, float minOffset);

// a unit leaving a factory, as UnitFromFactory reads it
struct Leaver {
	Kind factory = Kind::None;
	bool flies = false;
	bool land = false;         // DS-000047: a land or hover product; the Rally ground exit is its one exit owner
	int unitX = 0;             // the unit def's footprint sides, in squares
	int unitZ = 0;
	int factoryX = 0;          // the factory def's
	int factoryZ = 0;
	Point at;                  // the factory's centre
	int facing = 0;
};

struct Leg {
	bool move = false;         // a front move order to `to`
	bool turn = false;         // the ship first faces the back exit
	Point to;
	int facing = 0;            // the exit's facing
	bool hasRally = false;     // for the fac_test log
	Point rally;
	float minOffset = 0;
};
// moves: the unit's queued move orders' targets, in queue order (the engine's roll-off first, the rally last)
Leg Leave(const Leaver& l, std::span<const Point> moves, const Values& v);

bool DeployStep(bool deployed, float stillSeconds, bool moveWanted, float idleSeconds);

// what the scout pass reads and gives the engine
class World {
public:
	virtual ~World() = default;
	virtual bool Valid(UnitId unit) = 0;
	virtual bool Position(UnitId unit, Point& out) = 0;
	virtual bool MoveWanted(UnitId unit) = 0;              // the first command is a move, fight or patrol
	virtual void Hold(UnitId unit, bool on) = 0;           // script move control on or off
	virtual void Deployed(UnitId unit, bool on) = 0;       // rules param anm_deployed
};

// what a scout step decided, for the check and the trace
struct Seen {
	UnitId unit = NONE;
	bool deployed = false;
	float still = 0;
	int until = -1;            // the pack's end, when one started now
};

struct Scout {
	Point at;
	float still = 0;
	bool deployed = false;
};

class Scouts {
public:
	// stepsPerSecond: the sim's; period: the steps between scout checks (the Lua's Every(0.5))
	void Reset(int stepsPerSecond, int period);
	void Finished(UnitId unit, Point at, World& world);    // a scout was finished
	void Destroyed(UnitId unit);
	// packs that ended, then on a period step every scout, each in ascending unit id; seen: called per scout read
	template<class F> void Frame(int frame, const Values& v, World& world, F&& seen) {
		EndPacks(frame, world);
		if (period <= 0 || frame % period != 0) return;
		for (auto& [unit, s] : scouts) {
			Seen out;
			if (Step(unit, s, v, world, out)) seen(out);
		}
	}

	const std::map<UnitId, Scout>& All() const { return scouts; }
	const std::map<UnitId, int>& Packs() const { return packs; }

private:
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	void EndPacks(int frame, World& world);
	bool Step(UnitId unit, Scout& s, const Values& v, World& world, Seen& out);

	std::map<UnitId, Scout> scouts;
	std::map<UnitId, int> packs;       // unit -> the step its pack hold ends: only from a save of an older version
	int stepsPerSecond = 0;
	int period = 0;
};

} // namespace KT1::Core::EconomyRules::T36

#endif
