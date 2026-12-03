/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass: the pairs, for the native hold and release (PassHold).

#ifndef KT1_RULES_OWNPASS_API_H
#define KT1_RULES_OWNPASS_API_H

#include <cstdint>
#include <vector>

struct UnitDef;

namespace KT1::OwnPassApi {
bool Active();
void Created(int32_t unit);
void Destroyed(int32_t unit);
std::vector<int32_t> Run();        // this step's pass; light, heavy, ... since the last take
void Closed(int32_t light);        // it may be opened again
float SizeOf(const UnitDef& def);  // elmos: the larger of the model's and the footprint's radius
}

#endif
