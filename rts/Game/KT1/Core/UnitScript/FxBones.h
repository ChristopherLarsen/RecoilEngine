/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core (airfx-hover-naval-bones): the model pieces a unit's movement effects sit on. The original puts a ship's
// three wakes on named bones (Front_Left_Wake, Front_Right_Wake, Back_Wake) and a hover unit's ground kick-up on its exhaust
// bones (Display.MovementEffects.<layer>.Effects Bones). A list in the def (customParams fx_wake_bones, fx_kick_bones: piece names split by
// commas or spaces) names them; without one, wakes take the original's three names and kick-up the numbered kickup_01..
// A model with none of them keeps one event at the unit centre (the caller falls back). No engine include.

#ifndef KT1_CORE_UNITSCRIPT_FXBONES_H
#define KT1_CORE_UNITSCRIPT_FXBONES_H

#include <string>
#include <vector>

#include "Game/KT1/Core/UnitScript/NamedPieces.h"

namespace KT1::Core::UnitScript {

constexpr int FX_BONES_MAX = 8;   // DESIGN: no more events per unit than this

inline std::vector<std::string> SplitBoneList(const std::string& list) {
	std::vector<std::string> out;
	std::string cur;
	for (const char c : list) {
		if (c == ',' || c == ' ' || c == '\t') { if (!cur.empty()) out.push_back(cur); cur.clear(); }
		else cur += c;
	}
	if (!cur.empty()) out.push_back(cur);
	return out;
}

// the pieces found, in list order, missing names skipped, at most FX_BONES_MAX
template<class Find>
std::vector<int> FindBones(Find find, const std::vector<std::string>& names) {
	std::vector<int> out;
	for (const std::string& n : names) {
		const int p = find(n);
		if (p >= 0 && static_cast<int>(out.size()) < FX_BONES_MAX) out.push_back(p);
	}
	return out;
}

// the def's list: a customParams value of its own (the game data writes it there), else the same key in pm_desc
template<class Params, class Desc>
std::string BoneListOf(const Params& params, const Desc& desc, const char* key) {
	const auto it = params.find(key);
	return it != params.end() && !it->second.empty() ? it->second : desc.Str(key);
}

template<class Find>
std::vector<int> FindWakeBones(Find find, const std::string& descList) {
	if (!descList.empty()) return FindBones(find, SplitBoneList(descList));
	return FindBones(find, {"front_left_wake", "front_right_wake", "back_wake"});
}

template<class Find>
std::vector<int> FindKickBones(Find find, const std::string& descList) {
	if (!descList.empty()) return FindBones(find, SplitBoneList(descList));
	std::vector<std::string> names;
	for (int n = 1; n <= FX_BONES_MAX; ++n) names.push_back(NumberedPiece("kickup", n));
	return FindBones(find, names);
}

} // namespace KT1::Core::UnitScript

#endif
