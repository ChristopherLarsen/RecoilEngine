/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: experimentals that build, carry and unfold (spc_exp.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_EXP_STATE_H
#define KT1_CORE_EXP_STATE_H

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace KT1::Core::Exp {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

struct Remnant {   // SPC-015 v8 R7: what a dying unit leaves
	float delay = 0, wander = 0, damage = 0, rate = 0, range = 0;
	std::optional<float> lifetime;
	bool reclaim = false;
	template<class A> void Walk(A& a) { a(delay, wander, damage, rate, range, lifetime, reclaim); }
};
struct Def {
	bool builder = false, flies = false;
	int32_t pod = 0, spawn = 0;   // a unit def, 0: none
	Remnant remnant;
	template<class A> void Walk(A& a) { a(builder, flies, pod, spawn, remnant); }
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

struct State {
	std::vector<Def> defs;                  // by unit def id
	std::vector<Due> due;
	std::vector<Live> live;                 // in creation order, a removed one's place taken by the last
	std::map<int32_t, Order> retry, held;   // by carrier, by mobile unit builder
	std::map<int32_t, int32_t> building;    // carrier -> aircraft under construction
	std::map<int32_t, int32_t> underBy;     // aircraft under construction -> its carrier
	template<class A> void Walk(A& a) { a(defs, due, live, retry, held, building, underBy); }
	const Def& Of(int32_t def) const;
	bool IsRemnant(int32_t unit) const;
	void Drop(size_t i);                    // out of the live list
	void BuildEnded(int32_t carrier);
	bool Leaves(int32_t def, bool removed, bool reclaimed) const;   // R7: its death leaves a remnant
};

int32_t Steps(float seconds, int32_t stepsPerSecond);               // rounded

} // namespace KT1::Core::Exp

#endif
