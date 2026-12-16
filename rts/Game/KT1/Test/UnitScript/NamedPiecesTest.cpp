/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: named pieces (attach points, docks), the free-slot choice and the fallback without them.
#include <map>

#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::UnitScript;

KT1_CASE("UNITSCRIPT-13", "names are 1-based and two digits") {
	KT1_CHECK(AttachPointName(1) == "attach_point_01");
	KT1_CHECK(AttachPointName(28) == "attach_point_28");
	KT1_CHECK(DockName(4) == "dock_04");
	KT1_CHECK(IsPlaceholder("placeholder_cargo") && !IsPlaceholder("bay_door_l"));
}

KT1_CASE("UNITSCRIPT-CARGO-BAY", "22-005 pair hinges by model, opening opposite-handed doors outward") {
	std::map<std::string, int> model{{"clamp_l", 5}, {"placeholder_clamp_r", 7}};
	const auto find = [&](const std::string& n) { const auto it = model.find(n); return it != model.end() ? it->second : -1; };
	KT1_CHECK_EQ(FindBayDoors(find).left, -1);
	model["clamp_r"] = 8;
	const auto clamps = FindBayDoors(find);
	KT1_CHECK(clamps.left == 5 && clamps.right == 8 && clamps.angle > 0.0f);
	model["cargo_l"] = 3; model["cargo_r"] = 4;
	const auto split = FindBayDoors(find);
	KT1_CHECK(split.left == 3 && split.right == 4 && split.angle < 0.0f);
	model["bay_door_r"] = 6;
	const auto bay = FindBayDoors(find);
	KT1_CHECK(bay.left == -1 && bay.right == 6 && bay.angle == BAY_DOOR_ANGLE);
}

KT1_CASE("UNITSCRIPT-14", "attach points: listed to the first gap, lowest free first, -1 when full or absent") {
	std::map<std::string, int> model = {{"attach_point_01", 5}, {"attach_point_02", 7}, {"attach_point_04", 9},
	                                    {"placeholder_attach_point_03", 8}};
	const auto find = [&](const std::string& n) { const auto it = model.find(n); return it != model.end() ? it->second : -1; };
	const auto pts = NumberedList("attach_point", find);
	KT1_CHECK(pts.size() == 2 && pts[0] == 5 && pts[1] == 7);
	KT1_CHECK(FreeAttachPoint(pts, {}) == 5);
	KT1_CHECK(FreeAttachPoint(pts, {5}) == 7);
	KT1_CHECK(FreeAttachPoint(pts, {7, 5}) == -1);
	KT1_CHECK(FreeAttachPoint({}, {}) == -1);   // no named pieces: the old behaviour
}
