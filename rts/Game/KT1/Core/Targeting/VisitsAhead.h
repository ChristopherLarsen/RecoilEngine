/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: the visits of one step decided on all threads before the serial pass that carries them out. No engine include.
//
// A visit reads the world and changes three things: its unit's guns, its unit's weapons, and the lists that say who shoots at whom and who
// is visited next. No visit reads what another unit's visit changes. So a visit can be decided early on a copy of the guns, with what it
// would tell the weapons written down, and carried out at its turn: the same guns, the same calls, the same order.

#ifndef KT1_CORE_TARGET_VISITS_AHEAD_H
#define KT1_CORE_TARGET_VISITS_AHEAD_H

#include <cstddef>
#include <vector>

namespace KT1::Core::Targeting {

// what a visit tells a weapon
struct WeaponCall {
	enum class Kind : unsigned char { Drop, Ground, Attack };
	Kind kind = Kind::Drop;
	int slot = 0;       // place in the unit's gun list
	int target = -1;    // Attack
	bool on = false;    // Ground
	bool operator==(const WeaponCall&) const = default;
};

template<class Gun>
struct AheadVisit {
	static constexpr int MOST = 2;   // a unit that is due and has a focus is visited twice in a step
	std::vector<Gun> guns;           // after the visits decided
	std::vector<WeaponCall> calls;
	int next[MOST] = {-1, -1};       // the step of the next visit, as each visit gives it
	int done = 0;                    // visits decided; 0: none, the serial pass makes them all
	int scans = 0, holds = 0;        // counts of the statistics

	void Begin(const std::vector<Gun>& now) {
		guns = now;
		calls.clear();
		next[0] = next[1] = -1;
		done = scans = holds = 0;
	}
	bool operator==(const AheadVisit&) const = default;
};

struct VisitGroup {
	int unit = -1;
	int visits = 0;
	bool operator==(const VisitGroup&) const = default;
};

// todo: ascending; a unit's visits stand together
inline void GroupVisits(const std::vector<int>& todo, std::vector<VisitGroup>& out) {
	out.clear();
	for (const int unit: todo) {
		if (!out.empty() && out.back().unit == unit)
			out.back().visits++;
		else
			out.push_back({unit, 1});
	}
}

// A second visit may be decided early only when the first one told the weapons nothing and leaves the list of shooters as it is: then
// carrying out the first changes nothing that the second reads
template<class Gun>
bool SecondAhead(const AheadVisit<Gun>& a) {
	if (!a.calls.empty())
		return false;
	for (const Gun& g: a.guns)
		if (g.target != g.reg)
			return false;
	return true;
}

// the step of a unit's next visit after step f; -1: none
template<class Gun>
int NextVisitOf(const std::vector<Gun>& guns, int unit, int f, int holdCheck) {
	int next = -1;
	for (const Gun& g: guns) {
		int at;
		if (g.target >= 0) {
			int m = (-(f + 1 + unit)) % holdCheck;
			if (m < 0) m += holdCheck;   // Lua % is floored
			at = f + 1 + m;
		} else {
			at = (g.nextScan > f)? g.nextScan: f + 1;
		}
		if (next < 0 || at < next)
			next = at;
	}
	return next;
}

} // namespace KT1::Core::Targeting

#endif
