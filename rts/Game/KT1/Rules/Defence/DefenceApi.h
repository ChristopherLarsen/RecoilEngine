/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence: the fire period shared with the silo rule (CMB-015 R2; spc_silo.lua's abmReady).

#ifndef KT1_RULES_DEFENCE_API_H
#define KT1_RULES_DEFENCE_API_H

#include <cstdint>

namespace KT1::DefenceApi {

bool Active();
void ShareOn();
int32_t AbmReady(int32_t unit);              // 0: none noted
void SetAbmReady(int32_t unit, int32_t step);
void ForgetAbm(int32_t unit);
bool Aims(int32_t unit);                     // one of its missile guns has a missile in flight as its target

} // namespace KT1::DefenceApi

#endif
