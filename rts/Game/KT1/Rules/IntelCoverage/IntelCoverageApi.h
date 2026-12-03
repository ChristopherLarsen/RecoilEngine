/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelCoverage: each army's state of a unit (today's GG.Int.state) for another native system.

#ifndef KT1_RULES_INTEL_COVERAGE_API_H
#define KT1_RULES_INTEL_COVERAGE_API_H

namespace KT1::IntelCoverageApi {

bool Active();
bool HasArmy(int allyTeam);
const char* StateName(int allyTeam, int unit);   // "seen", "contact", "none"; nullptr: none yet

} // namespace KT1::IntelCoverageApi

#endif
