/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: what the native unit scripts and other systems ask the rule (KT1UnitScript.cpp).

#ifndef KT1_RULES_UNITSCRIPT_API_H
#define KT1_RULES_UNITSCRIPT_API_H

#include <cstdint>
#include <span>
#include <vector>

#include "System/float3.h"

#include "Game/KT1/Rules/UnitAnim/UnitAnimConfig.h"

class CFeature;
class CUnit;

namespace KT1::UnitScripts {

bool On();                            // the engine makes the unit scripts
const UnitAnimConfig& Config();
int TickMs();                         // the animation tick's length now
int UnitCount();                      // the units it was made from
void SetDeathPose(int32_t unit, float rx, float rz);                // the pose its death ends in
void ClearDeathPose(int32_t unit);                                   // it dies without one (its id may have been another's)
bool TakeDeathPose(int32_t unit, float& rx, float& rz);             // once; false: none
// A model's own death clip ends in a pose of every piece, and the wreck, drawn with the same model, lies in it (UnitScript::WreckPose).
void KeepWreckPose(const CUnit& unit, std::vector<float> pose);     // the hull goes; its wreck may come after it. Empty: nothing
bool PoseWreck(int32_t unit, int32_t def, CFeature& wreck);         // false: no death clip, or another model. The shield light goes out either way
// where a mobile factory's product stands while it is made, and whether the clip that opens the bay over it has ended; false: no bay
bool ProductBay(const CUnit& maker, float3& at, bool& open);
// a factory's finished product: the frames it is held while the model's FinishBuildLand clip clears the way; 0: no such clip, or no land unit
int LetOut(CUnit& factory, const CUnit& product);
void DeckUsed(int32_t carrier);   // an aircraft leaves it or has come aboard: its DeckLift clip runs to its end and back

// MO10: the attach points riders of these size classes (0, 1, 2) take beside those aboard, one after the other, as offsets in the
// transport's own space; zero: none left, or a model without points
std::vector<float3> AttachPlaces(const CUnit& transport, std::span<const int> sizes);
int AttachPoints(const CUnit& transport);   // how many it has

} // namespace KT1::UnitScripts

#endif
