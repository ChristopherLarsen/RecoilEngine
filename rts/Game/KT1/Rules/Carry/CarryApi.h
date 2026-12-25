/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry: what the unit cards ask. Values only, built with the rule's defs.

#ifndef KT1_RULES_CARRY_API_H
#define KT1_RULES_CARRY_API_H

namespace KT1::CarryFacts {
// the speed a carried unit of this def takes off its transport, elmos a second; 0: not carried, or the rule has no defs
float TransportSlow(int unitDef);
}

#endif
