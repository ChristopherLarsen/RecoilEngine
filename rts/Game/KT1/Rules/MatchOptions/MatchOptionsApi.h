/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchOptions: the match's options as other native rules read them (GG.Mch.Options, GG.Options).

#ifndef KT1_RULES_MATCHOPTIONS_API_H
#define KT1_RULES_MATCHOPTIONS_API_H

#include <cstdint>
#include <set>
#include <string>
#include <utility>

#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"

namespace KT1::MatchOptionsApi {

Core::MatchOptions::Value Get(const std::string& id);           // Options.Get; Nil: the rule is off, no such option
bool Given(const std::string& id);                              // Options.Submitted[id] ~= nil
bool Yes(const std::string& id);                                // Get(id) is true
float Number(const std::string& id, float none);
std::string Text(const std::string& id, const char* none);
bool Request(const std::string& id, const Core::MatchOptions::Value& v);   // Options.Request: published
bool Truce(int32_t attackerTeam, int32_t team);                 // -1: none
const std::set<int32_t>& Restricted();                          // unit defs no army may build
bool Restricted(int32_t def);
std::pair<float, float> StartExtra();                           // Material, Power on top of the start's; 0, 0: none

} // namespace KT1::MatchOptionsApi

#endif
