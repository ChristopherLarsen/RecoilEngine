/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Intel: the detection loop for a native caller (rule IntelCoverage), the calls int_coverage.lua makes through Spring.KT1.Intel.
// Every call does nothing while rules Intel and IntelLos are not both on.

#ifndef KT1_RULES_INTEL_DETECT_API_H
#define KT1_RULES_INTEL_DETECT_API_H

#include <vector>

#include "Game/KT1/Core/Intel/IntelDetectState.h"

class CUnit;

namespace KT1::IntelDetectApi {

bool Active();
void Rules(const Core::IntelDetect::RulesT& rules);
void Defs(const std::vector<Core::IntelDetect::Def>& defs);
void Group(int allyTeam, const std::vector<int>& group);
void UnitFlags(int unit, bool cloak, bool fake);
void Forget(int unit);
void Turn(bool on, int allyTeam);
void GlobalOmni(int allyTeam, bool on);   // omni over the whole map: a cheating computer's (PARITY:MR7)
// the LOS mask and state of a unit this rule does not decide (a fake), as its own events set them; now: 0 none, 1 contact, 2 seen
void ApplyLos(CUnit* unit, int allyTeam, int now, bool first, bool canMove);
void SeenBefore(CUnit* unit, int allyTeam, bool contact = false);   // an ally handed its record over, keep any current contact
const std::vector<int>* Run();   // unit, army, code, ...; nullptr: not on

} // namespace KT1::IntelDetectApi

#endif
