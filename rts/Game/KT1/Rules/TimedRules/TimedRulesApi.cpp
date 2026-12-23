/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules: TimedRulesApi.h. The charge gate is the rule's; the rest answer neutral until their step.

#include "TimedRulesApi.h"

namespace KT1::TimedRules {

namespace {
Detail::Answers* answers = nullptr;
}

void Detail::Provide(Answers* a) { answers = a; }

bool Active() { return false; }

bool ChargeActive() { return answers != nullptr && answers->Live(); }
bool ChargeFire(int32_t unit, int32_t weapon) { return ChargeActive() && answers->OnChargeFire(unit, weapon); }
bool ChargeReady(int32_t unit, int32_t weapon) { return ChargeActive() && answers->OnChargeReady(unit, weapon); }
void ChargeWind(int32_t unit, int32_t weapon, float progress) { if (ChargeActive()) answers->OnChargeWind(unit, weapon, progress); }
void ChargeGrant(int32_t, int32_t, float, float) {}

bool Stunned(int32_t) { return false; }
void SetStunEnabled(int32_t unit, bool on) { if (ChargeActive()) answers->OnSetStunEnabled(unit, on); }
void SetPulse(int32_t unit, bool on) { if (ChargeActive()) answers->OnSetPulse(unit, on); }

int32_t RuleIndex(std::string_view) { return -1; }
void SetEffect(std::string_view, Core::TimedRules::EffectFn, void*) {}
bool Arm(int32_t, int32_t, int32_t) { return false; }
void Disarm(int32_t, int32_t) {}
int32_t DueStep(int32_t, int32_t) { return -1; }

} // namespace KT1::TimedRules
