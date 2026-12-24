/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/AMove tests: a Port over a small hand-made world. Every order the walk gives is written to `log`.

#ifndef KT1_TEST_AMOVE_FAKE_H
#define KT1_TEST_AMOVE_FAKE_H

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/AMove/AMoveStep.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"

namespace AMoveTest {

using namespace KT1::Core::AMove;
namespace Ord = KT1::Core::Orders;

constexpr int32_t UNITS = 64;
constexpr uint32_t TAG = 7;
constexpr float REACH = 100;   // of an armed fake unit; its strip is 1.5 x this

struct Body {
	float x = 0, z = 0;
	Ord::DefFacts def;
	int32_t ally = 0;
	bool alive = true, seen = true, holds = false, line = true;
	Sight radar = Sight::None;    // out of sight: what the army has of it
	bool held = false;            // its script holds it still
	bool driving = false;         // under way to its last move goal
	float y = 0;                  // its height
	bool below = false;           // submerged or on the sea bed
	bool wall = false;            // no pick takes it
	bool primary = true;          // weapon 1 takes it as a target
	int32_t rank = 0;             // as a target
	FrontOrder front;
	StepOrder own;
	float health = 100, maxHealth = 100;
};

inline Ord::DefFacts Soldier(float speed = 60) {
	Ord::DefFacts d;
	d.reach = REACH;
	d.primaryRange = REACH;
	d.vision = 400;
	d.speed = speed;
	d.Set(Ord::DefFlag::CanMove, true);
	return d;
}
inline Ord::DefFacts Builder() {     // armed, the field engineer's kind: it takes a reclaim order
	Ord::DefFacts d = Soldier();
	d.Set(Ord::DefFlag::Repairs, true);
	d.Set(Ord::DefFlag::IsBuilder, true);
	d.Set(Ord::DefFlag::PatrolHelper, true);
	return d;
}
inline Ord::DefFacts Worker() {      // unarmed
	Ord::DefFacts d = Soldier();
	d.reach = 0;
	d.primaryRange = 0;
	return d;
}
inline Ord::DefFacts Escort(float halt = 150) {      // pointer-only: unarmed, halts for an armed enemy within halt
	Ord::DefFacts d = Worker();
	d.escortHalt = halt;
	d.primaryRange = halt;
	d.Set(Ord::DefFlag::PointerOnly, true);
	return d;
}

inline std::string Num(float v) {
	char text[32];
	std::snprintf(text, sizeof text, "%g", static_cast<double>(v));   // KT1 lint: allow double printf takes a double
	return text;
}

class World : public Port {
public:
	std::map<UnitId, Body> bodies;
	std::vector<Wreck> wrecks;
	std::vector<Point> path;
	std::vector<std::string> log;
	std::map<UnitId, float> maxSpeed;
	std::map<UnitId, std::pair<Mode, UnitId>> shown;
	int seenAsks = 0, engage2Asks = 0, scan = 0;
	KT1::Core::MatchStart::NoRush area;   // every unit's no-rush circle
	bool formation = false;       // the attack-move is a formation's
	bool waits = false;           // the formation of the unit at its goal is not together yet
	Body none;

	Body& At(UnitId u) {
		const auto it = bodies.find(u);
		return it == bodies.end() ? none : it->second;
	}
	Body& Add(UnitId u, float x, float z, const Ord::DefFacts& def, int32_t ally = 0) {
		Body& b = bodies[u];
		b.x = x;
		b.z = z;
		b.def = def;
		b.ally = ally;
		b.front = {true, TAG};
		return b;
	}
	std::string Take() {
		std::string out;
		for (const std::string& line : log) out += (out.empty() ? "" : "; ") + line;
		log.clear();
		return out;
	}

	bool Valid(UnitId u) override { return bodies.count(u) != 0; }
	bool Position(UnitId u, float& x, float& z) override {
		if (!Valid(u)) return false;
		x = At(u).x;
		z = At(u).z;
		return At(u).alive;   // false: dying, its place still given
	}
	float Height(UnitId u) override { return Valid(u) ? At(u).y : 0; }
	const Ord::DefFacts& Facts(UnitId u) override { return At(u).def; }
	int32_t AllyOf(UnitId u) override { return At(u).ally; }
	bool HoldsFire(UnitId u) override { return At(u).holds; }
	FrontOrder Front(UnitId u) override { return At(u).front; }
	StepOrder OwnStepOf(UnitId u) override { return At(u).own; }
	int32_t ScanSteps(UnitId) override { return scan; }
	KT1::Core::MatchStart::NoRush PickArea(UnitId) override { return area; }
	bool WaitsForFormation(UnitId) override { return waits; }
	bool HeldByScript(UnitId u) override { return At(u).held; }
	bool Driving(UnitId u) override { return At(u).driving; }
	bool InFormation(UnitId) override { return formation; }

	Engaged Engage(UnitId u, UnitId t, bool noLine, int32_t only) override {
		const Body& by = At(u);
		const Body& on = At(t);
		if (only == 1 && !on.primary) return {};
		// a pointer can take a target (its reach here is the halt radius; the pick tests the distance itself)
		if (by.def.Has(Ord::DefFlag::PointerOnly) && by.def.primaryRange > 0) return {noLine || on.line, by.def.escortHalt, on.rank};
		if (!by.def.Armed()) return {};
		return {noLine || on.line, by.def.reach, on.rank};
	}
	EngagedPair Engage2(UnitId u, UnitId t) override {
		++engage2Asks;
		EngagedPair p;
		p.primary = Engage(u, t, true, 1);
		p.any = Engage(u, t, true, 0);
		return p;
	}
	bool BestKey(UnitId, UnitId t, int32_t& group, int32_t& rank) override {
		group = At(t).primary ? 0 : 1;
		rank = At(t).rank;
		return !At(t).wall;
	}

	void Seen(int32_t ally, std::vector<SeenUnit>& out) override {
		++seenAsks;
		for (const auto& [id, b] : bodies)
			if (b.ally != ally && b.alive && SightOf(ally, id) != Sight::None) out.push_back({id, b.x, b.z});
	}
	bool UnderWater(UnitId e) override { return At(e).below; }
	bool Wall(UnitId e) override { return At(e).wall; }
	Sight SightOf(int32_t, UnitId e) override { return At(e).seen ? Sight::Seen : At(e).radar; }

	void Friends(UnitId builder, float x, float z, float radius, std::vector<Friend>& out) override {
		for (const auto& [id, b] : bodies)
			if (id != builder && b.ally == At(builder).ally && (b.x - x) * (b.x - x) + (b.z - z) * (b.z - z) <= radius * radius)
				out.push_back({id, b.x, b.z, b.health, b.maxHealth});
	}
	void Wrecks(float, float, float, std::vector<Wreck>& out) override { out = wrecks; }
	void Path(UnitId, const Goal&, std::vector<Point>& out) override { out = path; }

	void MoveGoal(UnitId u, float x, float z, float r) override {
		log.push_back("goal " + std::to_string(u) + " " + Num(x) + "," + Num(z) + " r" + Num(r));
	}
	void DriveTo(UnitId u, const Goal& g) override { log.push_back("drive " + std::to_string(u) + " " + Num(g.x) + "," + Num(g.z)); }
	void RemoveOrder(UnitId u, uint32_t tag) override {
		log.push_back("remove " + std::to_string(u) + " tag" + std::to_string(tag));
		if (At(u).front.tag == tag) At(u).front = {true, TAG};   // the attack-move behind it is at the front again
	}
	void DropOwnStep(UnitId u) override { At(u).own = {}; }
	void InsertStep(UnitId u, Ord::OwnKind kind, int32_t target) override {
		const char* what = kind == Ord::OwnKind::Repair ? "repair " : "reclaim ";
		log.push_back(what + std::to_string(u) + " " + std::to_string(target));
	}
	bool SetMaxSpeed(UnitId u, float speed) override {
		maxSpeed[u] = speed;
		return true;
	}
	void ShowMode(UnitId u, Mode mode, UnitId target) override { shown[u] = {mode, target}; }
};

// a world, a state and the walk over them, one step at a time
struct Run {
	World world;
	Ord::OrdersConfig config;
	Ord::AMoveConfig amove;
	Params params;
	State state;
	Scratch scratch;
	Ord::Step now = 100;

	// parity: the MOV-PAR M-8 values (leash, pick interval, no group cap, on to the leg end, tier caps); else the
	// values these cases were written for (the Lua's)
	explicit Run(int32_t scanSteps = 0, bool parity = false) {
		world.scan = scanSteps;
		if (!parity) {
			amove.guard_factor = 1.5f;
			amove.stop_share = 0.9f;
			amove.leash_elmo = 0;
			amove.pick_every_s = 0;
			amove.group_speed_cap = 1;
			amove.back_to_route = 1;
			for (float& c : amove.tier_cap_elmo) c = 0;
		}
		const Ord::DefFacts defs[] = {Soldier()};
		params = MakeParams(config, amove, defs);
		state.Init(UNITS, 4, params);
	}
	Walker W() { return {state, world, params, config.patrol, scratch, now}; }
	void Start(UnitId u, float gx, float gz) {
		Walker w = W();
		StartTask(w, u, TAG, {gx, 0, gz});
	}
	void Step(std::span<const UnitId> withOwnStep = {}) {
		++now;
		Walker w = W();
		RunWalk(w, withOwnStep);
	}
	void Steps(int count) {
		for (int i = 0; i < count; ++i) Step();
	}
	Mode ModeOf(UnitId u) { return static_cast<Mode>(state.mode[state.SlotOf(u)]); }
	UnitId TargetOf(UnitId u) { return state.target[state.SlotOf(u)]; }
	std::string Events() {
		std::string out;
		for (const Event& e : state.events) out += (out.empty() ? "" : " ") + std::to_string(e.unit) + ":" + EventName(e.kind);
		return out;
	}
};

} // namespace AMoveTest

#endif
