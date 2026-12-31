/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: named pieces (attach points, docks), the free-slot choice and the fallback without them.
#include <map>

#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::UnitScript;

KT1_CASE("UNITSCRIPT-13", "names are 1-based and two digits") {
	KT1_CHECK(AttachPointName(1) == "attach_point_01");
	KT1_CHECK(AttachPointName(28) == "attach_point_28");
	KT1_CHECK(DockName(4) == "dock_04");
	KT1_CHECK(IsPlaceholder("placeholder_cargo") && !IsPlaceholder("bay_door_l"));
}

KT1_CASE("UNITSCRIPT-DEPUTY-BIND", "only the complete two-shoulder Deputy shares a single weapon") {
	std::map<std::string, int> parts{{"turret1", 1}, {"barrel1", 2}, {"muzzle1", 3}, {"turret2", 4}, {"barrel2", 5}, {"muzzle2", 6}};
	const auto find = [&](const char* name) { return parts.at(name); };
	const auto rig = FindDeputyCannons("t3_land_deputy_a", 1, find);
	KT1_CHECK(rig.yaw == 4 && rig.barrel == 5 && rig.muzzle == 6);
	KT1_CHECK(!FindDeputyCannons("t3_land_deputy_y", 1, find).Active());
	KT1_CHECK(!FindDeputyCannons("t3_land_deputy_a", 2, find).Active());
	for (auto& [name, piece] : parts) {
		const int saved = piece;
		piece = -1;
		KT1_CHECK(!FindDeputyCannons("t3_land_deputy_a", 1, find).Active());
		piece = saved;
	}
}

KT1_CASE("UNITSCRIPT-AA-BIND", "both ball turrets of the T1 anti-air tanks follow weapon 1") {
	std::map<std::string, int> parts{{"turret1", 1}, {"barrel1", 2}, {"muzzle1", 3}, {"turret2", 4}, {"barrel1b", 5}, {"muzzle1b", 6}};
	const auto find = [&](const char* name) { const auto it = parts.find(name); return it != parts.end() ? it->second : -1; };
	for (const char* unit : {"t1_land_aa_y", "t1_land_aa_z"}) {
		const auto rig = FindDeputyCannons(unit, 1, find);
		KT1_CHECK(rig.yaw == 4 && rig.barrel == 5 && rig.muzzle == 6);
		KT1_CHECK(!FindDeputyCannons(unit, 2, find).Active());
		for (auto& [name, piece] : parts) {
			const int saved = piece;
			piece = -1;
			KT1_CHECK(!FindDeputyCannons(unit, 1, find).Active());
			piece = saved;
		}
	}
	KT1_CHECK(!FindDeputyCannons("t1_land_aa_a", 1, find).Active());       // another unit
	KT1_CHECK(!FindDeputyCannons("t3_land_deputy_a", 1, find).Active());   // its second gun is barrel2
}

KT1_RATE_CASE("UNITSCRIPT-DEPUTY-FIRE", "one shot per period, left first, with one matching flash and kick even after a pause") {
	const int fps = testCase.StepsPerSecond();
	const int period = ClockFrames(1.0f, fps, 1.0f);   // T3-LAND-DEPUTY-A weapon 1
	const auto tips = DualMuzzles(true, 2, 3, 6, -1, -1);
	ShotState s;
	std::vector<int> kicks;
	const auto query = [&](int f) { return EmissionPiece(3, tips, ShotSlot(s, f)); };
	for (int i = 0; i < 6; ++i) {
		const int f = (i + 1) * period + (i >= 3 ? 2 * fps : 0);
		const int tip = i % 2 == 0 ? 3 : 6;
		KT1_CHECK_EQ(query(f - 1), tip);
		KT1_CHECK_EQ(query(f), tip);
		KT1_CHECK(CountShot(s, f));
		KT1_CHECK(Flashes(tips.size(), s) && query(f) == tip);
		Kicked(BarrelOrder::Alternate, 2, s.shots, kicks);
		KT1_CHECK(kicks.size() == 1 && kicks.front() == i % 2);
		KT1_CHECK_EQ(query(f), tip);
	}
	KT1_CHECK_EQ(s.shots, 6);
	KT1_CHECK_EQ(s.shotFrame, 8 * fps);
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

KT1_CASE("UNITSCRIPT-ATTACH-CLASS", "a larger rider covers the small points nearest its own") {
	// six small points in two rows, z 0..2; one medium point at each end, one large in the middle
	AttachSpots s;
	for (int i = 0; i < 6; ++i) s[0].push_back({10 + i, i % 2 == 0 ? 1.0f : -1.0f, 0.0f, static_cast<float>(i / 2) * 2.0f});
	s[1] = {{20, 0.0f, 0.0f, 0.0f}, {21, 0.0f, 0.0f, 4.0f}};
	s[2] = {{30, 0.0f, 0.0f, 1.0f}};
	KT1_CHECK(PickAttachPoint(s, 2, {}) == 30);
	KT1_CHECK(PickAttachPoint(s, 0, {30}) == 14);              // 10..13 lie under the large rider
	KT1_CHECK(PickAttachPoint(s, 0, {30, 14}) == 15);
	KT1_CHECK(PickAttachPoint(s, 1, {30}) == 21);
	// PARITY:faf-re ai/CAiTransportImpl.cpp:1395-1402 the first free point of its list, whatever a larger rider would need later
	KT1_CHECK(PickAttachPoint(s, 0, {}) == 10);
	KT1_CHECK(PickAttachPoint(s, 0, {21}) == 10);
	KT1_CHECK(PickAttachPoint(s, 0, {20}) == 12);             // 10, 11 lie under the medium rider at that end
	KT1_CHECK(PickAttachPoint(s, 1, {10}) == 21);             // a small rider on 10 covers the first medium point
	KT1_CHECK(PickAttachPoint(s, 1, {20, 21}) == -1);
	KT1_CHECK(PickAttachPoint(s, 2, {20}) == 30);              // no clear place: still its own class, never a small point
	s[1].clear(); s[2].clear();
	KT1_CHECK(PickAttachPoint(s, 2, {10}) == 11);              // a model without class points: as before
}
