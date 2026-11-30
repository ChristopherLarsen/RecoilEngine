/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom RallyDecal: the port of hud_rally.lua's rally pick, key, rise and decal shape (D12).

#include "../KT1Test.h"

#include <vector>

#include "Game/KT1/Core/OrderGeom/RallyDecal.h"

using namespace KT1::Core::OrderGeom;

KT1_CASE("RALLY-KINDS", "the decal shows move, fight, attack-move, attack, patrol, guard, repair and reclaim rallies only") {
	for (int c : {10, 16, 39404, 20, 15, 25, 40, 90}) KT1_CHECK(RallyKind(c));
	for (int c : {0, 5, 35, 75, 80, 130, -12}) KT1_CHECK(!RallyKind(c));
}

KT1_CASE("RALLY-PICK", "the last shown order with a point, counting only those (hud_rally Get)") {
	std::vector<RallyOrder> o;
	KT1_CHECK(!RallyOf(o).set);
	KT1_CHECK_EQ(RallyKey(RallyOf(o)), std::string());
	o.push_back({10, true, 100.0, 5.0, 200.0});
	o.push_back({75, true, 900.0, 5.0, 900.0});    // load: not a rally kind
	o.push_back({15, false, 0.0, 0.0, 0.0});       // patrol on a target not seen: no point
	o.push_back({25, true, Num(3004, 10), 7.0, Num(4006, 10)});
	const Rally r = RallyOf(o);
	KT1_CHECK(r.set);
	KT1_CHECK_EQ(r.n, 2);
	KT1_CHECK_EQ(r.cmd, 25);
	KT1_CHECK_EQ(r.x, Num(3004, 10));
	KT1_CHECK_EQ(RallyKey(r), std::string("2:300:401"));
}

KT1_CASE("RALLY-RISE", "a changed rally grows from 0.2 to full over 0.45 s, then holds") {
	const RallyLook look;
	KT1_CHECK_EQ(RiseAt(0.0, look).k, Num(2, 10));
	KT1_CHECK(!RiseAt(0.0, look).done);
	KT1_CHECK(std::fabs(RiseAt(Num(225, 1000), look).k - Num(6, 10)) < 1e-9);
	KT1_CHECK(RiseAt(Num(45, 100), look).done);
	KT1_CHECK_EQ(RiseAt(3.0, look).k, 1.0);
}

KT1_CASE("RALLY-DECAL", "a 41-step ring strip of radius 10 and 8.4, a pole quad and a pennant triangle on the ground plus 0.6") {
	const RallyLook look;
	std::vector<DecalPrim> prims;
	std::vector<std::vector<double>> v;
	auto h = [](double, double) { return Num(6, 10); };
	EmitDecal(100.0, 200.0, 1.0, look, h, [&](DecalPrim p) { prims.push_back(p); }, [&](double x, double y, double z) { v.push_back({x, y, z}); }, [] {});
	KT1_CHECK_EQ(prims.size(), static_cast<size_t>(3));
	KT1_CHECK_EQ(v.size(), static_cast<size_t>(82 + 4 + 3));
	KT1_CHECK_EQ(v[0][0], 110.0);                 // the outer edge at angle 0
	KT1_CHECK(std::fabs(v[1][0] - Num(1084, 10)) < 1e-9);  // the inner edge
	KT1_CHECK_EQ(v[0][1], Num(6, 10));
	KT1_CHECK(std::fabs(v[82][0] - (100.0 - Num(30, 100) * Num(84, 10) * Num(9, 10))) < 1e-9);   // the pole's first corner
	KT1_CHECK(std::fabs(v[82][2] - (200.0 + Num(50, 100) * Num(84, 10) * Num(9, 10))) < 1e-9);   // +v is map north: z - v * f
	KT1_CHECK(std::fabs(v[87][0] - (100.0 + Num(40, 100) * Num(84, 10) * Num(9, 10))) < 1e-9);   // the pennant's tip
}
