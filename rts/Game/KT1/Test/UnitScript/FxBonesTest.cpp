/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 movement-effect bone cases (airfx-hover-naval-bones): the original's three wake bones, a descriptor list, kick-up bones.

#include "Game/KT1/Core/UnitScript/Desc.h"
#include "Game/KT1/Core/UnitScript/FxBones.h"
#include "Game/KT1/Test/KT1Test.h"

#include <map>

namespace {
using namespace KT1::Core::UnitScript;
struct Model {
	std::map<std::string, int> p;
	int operator()(const std::string& n) const { const auto it = p.find(n); return it == p.end() ? -1 : it->second; }
};
} // namespace

KT1_CASE("US-FXBONES-WAKE", "a ship's wakes sit on the original's three named bones, or none") {
	const Model ship{{{"hull", 0}, {"front_left_wake", 3}, {"front_right_wake", 4}, {"back_wake", 7}}};
	const std::vector<int> w = FindWakeBones(ship, "");
	KT1_CHECK(w.size() == 3 && w[0] == 3 && w[1] == 4 && w[2] == 7);
	KT1_CHECK(FindWakeBones(Model{{{"hull", 0}}}, "").empty());
}

KT1_CASE("US-FXBONES-LIST", "a descriptor list wins, missing names are skipped") {
	const Model m{{{"a", 1}, {"b", 2}, {"front_left_wake", 3}}};
	const std::vector<int> w = FindWakeBones(m, "b, x  a");
	KT1_CHECK(w.size() == 2 && w[0] == 2 && w[1] == 1);
	KT1_CHECK(SplitBoneList(" ,a,,b c ").size() == 3);
}

KT1_CASE("US-FXBONES-KICK", "hover kick-up on numbered kickup bones, capped") {
	const Model m{{{"kickup_01", 5}, {"kickup_02", 6}, {"kickup_04", 9}}};
	const std::vector<int> k = FindKickBones(m, "");
	KT1_CHECK(k.size() == 3 && k[0] == 5 && k[2] == 9);
	KT1_CHECK(FindBones(m, std::vector<std::string>(20, "kickup_01")).size() == FX_BONES_MAX);
}

KT1_CASE("US-FXBONES-DEF", "the def's own customParams list is read, before the same key in pm_desc") {
	const std::map<std::string, std::string> params{{"fx_wake_bones", "wake"}, {"fx_kick_bones", ""}};
	const Desc desc = Parse("fx_wake_bones=stern;fx_kick_bones=skirt");
	KT1_CHECK(BoneListOf(params, desc, "fx_wake_bones") == "wake");
	KT1_CHECK(BoneListOf(params, desc, "fx_kick_bones") == "skirt");
	KT1_CHECK(BoneListOf(std::map<std::string, std::string>{}, Parse(""), "fx_wake_bones").empty());
}
