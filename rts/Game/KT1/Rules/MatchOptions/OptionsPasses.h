/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchOptions: its two passes among the Lua gadgets (H07), at the places of mch_options.lua ("Match options", layer -50) and
// game_options.lua ("Game options", layer -20): publication, log lines, freeze, restrictions, the opening truce, share levels.

#ifndef KT1_RULES_MATCHOPTIONS_PASSES_H
#define KT1_RULES_MATCHOPTIONS_PASSES_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1::OptionsPasses {

struct Book {                        // the rule's own
	const Core::MatchOptions::Registry& registry;
	Core::MatchOptions::Resolved& resolved;
	const Core::MatchOptions::Setup& setup;
	bool& started;
	std::vector<int32_t>& hide;      // units made since the last step: their restricted upgrade buttons go at the next one
};

void List(std::vector<Rule::LuaPass>& out);
void Frame(Book& b, const std::string& pass, int32_t f);
int CallIn(Book& b, const std::string& pass, const std::string& callin, lua_State* L, int first);
void Publish(const std::string& id, const Core::MatchOptions::Value& v);
bool Truce(const Core::MatchOptions::Setup& s, int32_t attackerTeam, int32_t team);

} // namespace KT1::OptionsPasses

#endif
