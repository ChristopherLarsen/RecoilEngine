/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelCoverage: each army's state of a unit (today's GG.Int.state) for another native system.

#ifndef KT1_RULES_INTEL_COVERAGE_API_H
#define KT1_RULES_INTEL_COVERAGE_API_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/FieldReach.h"
#include "Game/KT1/Core/IntelCoverage/PointSight.h"
#include "Game/KT1/Core/Targeting/FalseContact.h"

class CUnit;

namespace KT1::IntelCoverageApi {

bool Active();
bool ReadRadii(int unit, int owner, Core::IntelCoverage::RingRadii& out);
int ReconAt(int allyTeam, float x, float z);
Core::IntelCoverage::WaterSight WaterSightAt(int allyTeam, float x, float z);   // the water vision of the army and its allies
Core::IntelCoverage::Sight VisionAt(int allyTeam, float x, float z);            // the same of ordinary vision, which shows the units
Core::IntelCoverage::Sight RadarAt(int allyTeam, float x, float z);             // the same of radar and omni, which show a contact
// RR-5: the one answer for a point that is no unit (a shot, an effect, a sound): PointSight.h's rule over the two
bool PointSeen(int allyTeam, float x, float y, float z, bool synced);
bool OrdinarySeen(int allyTeam, float x, float y, float z);   // by ordinary vision alone, also under water (a wreck or a prop)
bool HasArmy(int allyTeam);
const char* StateName(int allyTeam, int unit);   // "seen", "contact", "none"; nullptr: none yet
bool SonarWorks(int unit);                       // 12-053: a working sonar, which pulses
void Sonars(std::vector<int32_t>& out);          // every unit with a sonar, working or not: SonarWorks is false for all others
bool Cloaked(int unit, bool fallback);            // 12-005: actual cloak after upkeep and reactivation
bool InCloakField(int unit);                     // 12-006: inside a live cloak field of its own army
// IN2: the unit a gun judges its target by: the jammer of a false contact, else the unit itself (nullptr stays nullptr)
const CUnit* BodyOf(const CUnit* unit);
bool HoldsFalse(int allyTeam, const CUnit* target, bool mobile);   // a false contact that a gun of the army may keep (FalseContact.h)
bool OrderHolds(const CUnit* target);   // may an ordered attack stay on it: false for a false contact whose jammer nobody finds

} // namespace KT1::IntelCoverageApi

#endif
