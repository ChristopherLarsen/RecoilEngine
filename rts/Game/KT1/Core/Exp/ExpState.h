/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: experimentals that build, carry and unfold (spc_exp.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_EXP_STATE_H
#define KT1_CORE_EXP_STATE_H

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace KT1::Core::Exp {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: the save's format (v2: Def egg and the hatching list)

constexpr float EGG_OPEN_RATE = 0.105f;   // DESIGN: presentation only; the original plays the open animation at 0.1
constexpr float EGG_SINK_DEPTH = 1.05f;    // DESIGN: elmos the egg sinks below where it finished (21 bone units at the 0.05 pose scale; the original's 20 makes 1)
constexpr float EGG_SINK_RATE = 0.2625f;   // DESIGN: elmos a second (5.25 bone units through the 0.1 slide rate and 0.05 pose scale at 10 updates a second; depth/rate is 4 s)
constexpr float EGG_OVERKILL = 1.16f;     // DESIGN: forced overkill of a hatching egg killed with a spawn standing

struct Remnant {   // SPC-015 v8 R7: what a dying unit leaves
	float delay = 0, wander = 0, damage = 0, rate = 0, range = 0;
	std::optional<float> lifetime;
	bool reclaim = false;
	template<class A> void Walk(A& a) { a(delay, wander, damage, rate, range, lifetime, reclaim); }
};
struct Def {
	bool builder = false, flies = false;
	int32_t pod = 0, spawn = 0, egg = 0;   // a unit def, 0: none
	Remnant remnant;
	template<class A> void Walk(A& a) { a(builder, flies, pod, spawn, egg, remnant); }
};
struct Due {
	int32_t at = 0, def = 0, team = 0;   // def: the dead unit's
	float x = 0, y = 0, z = 0;
	template<class A> void Walk(A& a) { a(at, def, team, x, y, z); }
};
struct Order {
	int32_t cmd = 0, options = 0;
	std::vector<float> params;
	template<class A> void Walk(A& a) { a(cmd, options, params); }
};
struct Live {
	int32_t unit = 0, def = 0, nextBeam = 0, nextMove = 0, hits = 0, last = -1;
	float x = 0, z = 0;
	std::optional<int32_t> until;
	template<class A> void Walk(A& a) { a(unit, def, nextBeam, nextMove, hits, last, x, z, until); }
};
struct Hatch {   // a finished egg sinking away with its hatched unit standing beside it
	int32_t unit = 0, spawn = 0, def = 0, team = 0;   // spawn 0: the hatched unit was not made; the egg still sinks
	float startY = 0;
	template<class A> void Walk(A& a) { a(unit, spawn, def, team, startY); }
};

struct State {
	std::vector<Def> defs;                  // by unit def id
	std::vector<Due> due;
	std::vector<Live> live;                 // in creation order, a removed one's place taken by the last
	std::vector<Hatch> hatching;            // eggs sinking away, in the order they finished
	std::map<int32_t, Order> retry, held;   // by carrier, by mobile unit builder
	std::map<int32_t, int32_t> building;    // carrier -> aircraft under construction
	std::map<int32_t, int32_t> underBy;     // aircraft under construction -> its carrier
	template<class A> void Walk(A& a) { a(defs, due, live, hatching, retry, held, building, underBy); }
	const Def& Of(int32_t def) const;
	bool IsRemnant(int32_t unit) const;
	bool Hatching(int32_t unit) const;
	std::optional<float> HatchOverkill(int32_t unit) const;   // EGG_OVERKILL while hatching, else none
	void BeginHatch(const Hatch& h);
	void BeginHatch(int32_t unit, int32_t spawn, int32_t def, int32_t team, float startY);
	void EndHatch(int32_t unit);            // out of the hatching list; absent is harmless
	void Drop(size_t i);                    // out of the live list
	void BuildEnded(int32_t carrier);
	bool Leaves(int32_t def, bool removed, bool reclaimed) const;   // R7: its death leaves a remnant
};

int32_t Steps(float seconds, int32_t stepsPerSecond);               // rounded
float NextHatchY(float startY, float y, int32_t stepsPerSecond);    // one step of an egg sinking, floored at startY - EGG_SINK_DEPTH

} // namespace KT1::Core::Exp

#endif
