/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule CargoDeath: who kills the cargo of a killed carrier. What is stored inside goes with no death effects, as a unit
// that is taken away does, but it is killed: PARITY: lua/sim/units/components/TransportUnitComponent.lua KillCargo gives
// each unit aboard to the carrier's killer. Set only round the kills themselves, inside one step: nothing to save.

#ifndef KT1_RULES_CARGODEATH_KILLER_H
#define KT1_RULES_CARGODEATH_KILLER_H

#include <cstdint>

namespace KT1::CargoKiller {

struct Now { bool active = false; int32_t team = -1; };   // team -1: no killer (it destroyed itself)
inline Now now;

class Scope {
public:
	explicit Scope(int32_t team, bool killed = true) : before(now) { if (killed) now = {true, team}; }
	~Scope() { now = before; }
	Scope(const Scope&) = delete;
	Scope& operator=(const Scope&) = delete;
private:
	Now before;
};

} // namespace KT1::CargoKiller

#endif
