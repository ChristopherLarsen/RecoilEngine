/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: what other systems ask the build, repair, reclaim and capture walk (LUA-FREE ECON step S18). While the
// system is off every read answers its neutral value: ask Active() first. Writes made while the caller runs in check mode
// are skipped.
//
// Spring.KT1.BuildSteps.Step([handle, ok]) is resumable like the economy's: it returns what the stub must do before the
// walk goes on, "shields" (the shield top-up's requests, PROJ), "no_blast", unitID (mark it, then it is destroyed),
// "captured", oldID, newID (veterancy's carry-over while veterancy is Lua), or nothing.
#ifndef KT1_RULES_BUILD_STEPS_API_H
#define KT1_RULES_BUILD_STEPS_API_H

#include <cstdint>
#include <span>

#include "Game/KT1/Core/Economy/EconomyTypes.h"

namespace KT1 {

struct SimContext;

namespace BuildSteps {

enum class StepEventKind : uint8_t { Built, Reclaimed, Captured, UnitReclaimed };

struct StepEvent {
	StepEventKind kind = StepEventKind::Built;
	int unit = -1;                 // built, captured (the old one) or reclaimed unit; a reclaimed feature
	int other = -1;                // the factory, the captured unit's successor, or the builder
	int team = -1;                 // the capturing army
	bool finished = false;         // a reclaimed unit that was complete
};

bool Active();

bool Working(const SimContext& context, int builder, int& target, bool& isFeature);   // a step in the last settle
bool Paused(const SimContext& context, int unit);                  // REQ ORD-008 R2: a WAIT in front
bool CaptureProgress(const SimContext& context, int target, float& out);
int BuiltBy(const SimContext& context, int target);                // the factory building it; -1: none
bool Paid(const SimContext& context, int target, Core::Economy::Amounts& out);   // spent on an unfinished target
void ForgetPaid(const SimContext& context, int target);
bool FixedTime(int team);
void SetCheatFixed(int team, float seconds);   // 27-015: a team builds, repairs and reclaims in this many seconds, free; <= 0 ends it
std::span<const StepEvent> Events(const SimContext& context);      // this step's, in the order they happened

} // namespace BuildSteps
} // namespace KT1

#endif
