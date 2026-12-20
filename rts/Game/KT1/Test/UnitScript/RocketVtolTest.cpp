/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/UnitScript/RocketVtol.h"
#include "Game/KT1/Core/UnitAnim/Function.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>
#include <map>
#include <string>

namespace RV = KT1::Core::UnitScript::RocketVtol;

KT1_CASE("UNITSCRIPT-ROCKET-BIND", "R6 outlets are a pair, never rotor or shell aliases") {
	std::map<std::string,int> parts{{"rotor1",0},{"base",1},{"vector_l",2}};
	auto lookup = [&](const char* key) { return parts.count(key) ? parts.at(key) : -1; };
	KT1_CHECK(!RV::Bind(lookup).Active());
	parts["vector_r"] = 3;
	KT1_CHECK(RV::Bind(lookup).Active() && !RV::Bind(lookup).Twin());
	int index = 4;
	for (const auto* name : {"feed1", "slide1", "feed1b", "slide1b", "turret1b", "muzzle1b"}) parts[name] = index++;
	const auto rig = RV::Bind(lookup);
	KT1_CHECK(rig.Twin() && rig.left == 2 && rig.right == 3);
	KT1_CHECK(rig.feed == 4 && rig.slide == 5 && rig.feedB == 6 && rig.slideB == 7);
	KT1_CHECK(rig.otherYaw == 8 && rig.otherMuzzle == 9);
}

KT1_CASE("UNITSCRIPT-ROCKET-VECTOR", "only forward flight sends the two exhausts aft") {
	KT1_CHECK_EQ(RV::Outlet(false, 80, 80), 0.0f);
	for (float f : {-80.0f, 0.0f, 19.9f}) KT1_CHECK_EQ(RV::Outlet(true, f, 80), 0.0f);
	const float angle = RV::Outlet(true, 20, 80);
	KT1_CHECK(std::abs(std::cos(angle)) < 0.00001f && std::sin(angle) > 0.99999f);
	KT1_CHECK_EQ(RV::Outlet(true, 80, 80), angle);
}

KT1_CASE("UNITSCRIPT-ROCKET-GEAR", "the two telescoping pads keep contact through landing and takeoff") {
	namespace UA = KT1::Core::UnitAnim;
	UA::FuncSpec spec;
	spec.gear = true;
	UA::FuncState state;
	UA::FuncIn input;
	for (float agl : {125.0f, 14.0f, 13.9f, 0.0f, 15.0f}) {
		input.agl = agl;
		std::vector<UA::FuncCall> calls;
		UA::Function::AfterShield(state, spec, input, calls);
		KT1_CHECK_EQ(calls.size(), 2u);
		KT1_CHECK(calls[0].piece == UA::FP_GEAR1 && calls[1].piece == UA::FP_GEAR2);
		const auto pose = RV::Gear(state.gearDown != 0);
		KT1_CHECK_EQ(pose.body, agl < 14 ? 0.428f : 0.0f);
		KT1_CHECK_EQ(pose.body + pose.shoe, 0.0f);
	}
	KT1_CHECK_EQ(RV::GEAR_RATE * 0.5f, RV::GEAR);
}

KT1_CASE("UNITSCRIPT-ROCKET-CHEEKS", "guides stay nested across both cheeks and saved shots use the firing tip") {
	KT1_CHECK_EQ(RV::Guide(0), 0.0f);
	KT1_CHECK_EQ(RV::Guide(-90)*2, 1.39f);
	KT1_CHECK_EQ(RV::Guide(90)*2, 0.154f);
	KT1_CHECK(std::abs(2*RV::Guide(-37.5f) - 0.65f) < 0.00001f);
	for (int i = 1; i <= 180; ++i) {
		KT1_CHECK(RV::Guide(-i) >= RV::Guide(1-i) && RV::Guide(-i) <= 0.695f);
		KT1_CHECK(RV::Guide(i) >= RV::Guide(i-1) && RV::Guide(i) <= 0.695f);
	}
	KT1_CHECK_EQ(RV::Guide(-180), RV::Guide(180));
	for (int n : {0,1,2,3,4,101,102}) KT1_CHECK_EQ(RV::Tip(20, 30, n), n && n % 2 == 0 ? 30 : 20);
}

namespace {
struct Point {
	float x, y, z;
	Point operator-(Point p) const { return {x-p.x, y-p.y, z-p.z}; }
	Point cross(Point p) const { return {y*p.z-z*p.y, z*p.x-x*p.z, x*p.y-y*p.x}; }
	float dot(Point p) const { return x*p.x+y*p.y+z*p.z; }
};
}

KT1_CASE("UNITSCRIPT-ROCKET-RAIL", "project the hidden rail flash past the last skin, including backfaces") {
	KT1_CHECK(RV::FLASH_CLEARANCE > RV::RECOIL);
	const Point origin{0,0,0}, dir{0,0,1}, a{-1,-1,2}, b{1,-1,2}, c{0,1,2};
	KT1_CHECK_EQ(RV::Exit(origin, dir, a,b,c), 2.0f);
	KT1_CHECK_EQ(RV::Exit(origin, dir, c,b,a), 2.0f);
	KT1_CHECK_EQ(RV::Exit(origin, dir, a,b,b), 0.0f);
	KT1_CHECK_EQ(RV::Exit(origin, Point{0,0,-1}, a,b,c), 0.0f);
	KT1_CHECK_EQ(RV::Exit(Point{2,0,0}, dir, a,b,c), 0.0f);
}
