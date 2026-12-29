/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelFacts: the facts pass for a native caller (rule IntelCoverage), the calls int_coverage.lua makes through Spring.KT1.IntelFacts.
// Every call does nothing while rule IntelFacts is not on.

#ifndef KT1_RULES_INTEL_FACTS_API_H
#define KT1_RULES_INTEL_FACTS_API_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Intel/IntelFactsState.h"

namespace KT1::IntelFactsApi {

struct Pair { int32_t a = 0, b = 0; };
struct Event { int32_t unit = 0; bool landed = false; bool on = false; };   // landed: the landed state became on; else the under-water state
struct VisionRadius { int32_t unit; float elmos; };
struct VisionStamp { int32_t army; float x, z, radius; };
struct Out {
	std::vector<Pair> fin;      // slot, batch flags: the units the caller finishes
	std::vector<Pair> drop;     // slot, unit: gone without a destroy event
	std::vector<Event> events;
	std::vector<VisionRadius> radii;   // growing and water sources whose effective sight changed
	std::vector<VisionStamp> vision;   // new ordinary sight circles, after movement lag and cell rounding
};

bool Active();
bool Init(const IntelFactsCore::Cfg& cfg);
// vision, water: nullptr none; sensors: nullptr none, per kind below 0 none; all absent and not nv: the source is forgotten
void Source(int unit, const float* vision, const float* water, bool nv, const float (*sensors)[IntelFactsCore::NSENS]);
void Answers(int unit, bool upkeepOff, float scale);
void Reset();
void Slot(int slot, int unit);                   // unit -1: a hole
void Fresh(int unit, bool on);
void Unsettle(int unit);
bool SonarLive(int unit, int owner);
const IntelFactsCore::Src* SourceOf(int unit); // current pass only, as for RowOf
bool Run(const std::vector<int32_t>& cand, bool part, int n, int frame, int stamp, bool all0, Out& out);
const IntelFactsCore::Row* RowOf(int slot);      // nullptr: no such slot
const IntelFactsCore::Cfg* Config();
// IN5: the unit's one wait. May this kind work now? on: no reason holds it off. While the rule is off nothing waits. Asked from
// several threads at once only for different units.
bool Recharge(int unit, Core::Intel::Kind kind, bool built, bool on, int frame, int ticks);
bool KindSeen(int unit, Core::Intel::Kind kind);    // the kind was seen since the unit was built
bool KindWorks(int unit, Core::Intel::Kind kind);   // Recharge's last answer for the kind; starts and ends no wait

} // namespace KT1::IntelFactsApi

#endif
