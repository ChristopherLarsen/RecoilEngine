/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: switches of the model passes, read once per drawn frame so that one run can compare both ways (/set <name> 0)
#ifndef KT1_HOST_MODEL_PASS_SWITCH_H
#define KT1_HOST_MODEL_PASS_SWITCH_H

namespace KT1::ModelPassSwitch {

// main thread, before the unit and feature drawers update
void Begin();

// KT1ModelPassBatch: plain shadows of all types go out in one draw, a type with nothing in a pass binds nothing
bool Batch();

} // namespace KT1::ModelPassSwitch

#endif
