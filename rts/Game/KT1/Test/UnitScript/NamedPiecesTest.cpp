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
