/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Silo: what other native rules read.

#ifndef KT1_RULES_SILO_API_H
#define KT1_RULES_SILO_API_H

namespace KT1::SiloApi {
bool Active();
float Store(int unit);   // missiles stored; -1: no silo
}

#endif
