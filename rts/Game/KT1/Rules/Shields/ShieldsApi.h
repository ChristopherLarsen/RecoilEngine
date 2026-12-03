/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: the calls native rules make (GG.Shields' Blast and Shelter). The notes wait for the next Take.

#ifndef KT1_RULES_SHIELDS_API_H
#define KT1_RULES_SHIELDS_API_H

#include <cstdint>

namespace KT1::ShieldsApi {

bool Active();
int32_t Blast(const float (&pos)[3], float radius, float damage, int32_t allyTeam, int32_t owner);   // "ordinary"; owner -1: none; a handle
float Shelter(int32_t blast, int32_t unit, float damage);

} // namespace KT1::ShieldsApi

#endif
