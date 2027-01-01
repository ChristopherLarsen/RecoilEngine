/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom RallyDecal: the port of hud_rally.lua's rally pick, key, rise and decal shape (D12).

#include "../KT1Test.h"

#include <cmath>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RallyDecal.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber Cos(LuaNumber a) { return std::cos(a); }
LuaNumber Sin(LuaNumber a) { return std::sin(a); }
}

KT1_CASE("RALLY-KINDS", "the decal shows move, fight, attack-move, attack, patrol, guard, repair and reclaim rallies only") {
	for (int c : {10, 16, 39404, 20, 15, 25, 40, 90}) KT1_CHECK(RallyKind(c));
	for (int c : {0, 5, 35, 75, 80, 130, -12}) KT1_CHECK(!RallyKind(c));
}

KT1_CASE("RALLY-PICK", "the last shown order with a point, counting only those (hud_rally Get)") {
	std::vector<RallyOrder> o;
	KT1_CHECK(!RallyOf(o).set);
	KT1_CHECK_EQ(RallyKey(RallyOf(o)), std::string());
	o.push_back({10, true, 100.0f, 5.0f, 200.0f});
	o.push_back({75, true, 900.0f, 5.0f, 900.0f});    // load: not a rally kind
	o.push_back({15, false, 0.0f, 0.0f, 0.0f});       // patrol on a target not seen: no point
	o.push_back({25, true, 300.25f, 7.0f, 400.75f});
	const Rally r = RallyOf(o);
	KT1_CHECK(r.set);
	KT1_CHECK_EQ(r.n, 2);
	KT1_CHECK_EQ(r.cmd, 25);
	KT1_CHECK_EQ(r.x, 300.25f);
	KT1_CHECK_EQ(RallyKey(r), std::string("2:300:401"));
}

KT1_CASE("RALLY-RISE", "a changed rally grows from 0.2 to full over 0.45 s, then holds") {
	const RallyLook look;
	KT1_CHECK_EQ(RiseAt(0.0f, look).k, 0.2f);
	KT1_CHECK(!RiseAt(0.0f, look).done);
	KT1_CHECK(std::fabs(RiseAt(0.225f, look).k - 0.6f) < 1e-5f);
	KT1_CHECK(RiseAt(0.45f, look).done);
	KT1_CHECK_EQ(RiseAt(3.0f, look).k, 1.0f);
}

KT1_CASE("RALLY-DECAL", "a 41-step ring strip of radius 5 and 4.2, a pole quad and a pennant triangle on the ground plus 0.6") {
	const RallyLook look;
	const Trig trig{Cos, Sin, 3.14159265358979323846f};
	std::vector<DecalPrim> prims;
	std::vector<std::vector<LuaNumber>> v;
	auto h = [](LuaNumber, LuaNumber) { return 0.6f; };
	EmitDecal(100.0f, 200.0f, 1.0f, 0.0f, look, trig, h, [&](DecalPrim p) { prims.push_back(p); },
	          [&](LuaNumber x, LuaNumber y, LuaNumber z) { v.push_back({x, y, z}); }, [] {});
	KT1_CHECK_EQ(prims.size(), static_cast<size_t>(3));
	KT1_CHECK_EQ(v.size(), static_cast<size_t>(82 + 4 + 3));
	KT1_CHECK_EQ(v[0][0], 105.0f);                         // the outer edge at angle 0
	KT1_CHECK_EQ(v[1][0], 100.0f + (5.0f - 0.8f));        // the inner edge, in the Lua's float order
	KT1_CHECK_EQ(v[0][1], 0.6f);
	const LuaNumber f = (5.0f - 0.8f) * 0.9f;
	KT1_CHECK_EQ(v[82][0], 100.0f + -0.30f * f);           // the pole's first corner
	KT1_CHECK_EQ(v[82][2], 200.0f - -0.50f * f);           // +v is map north: z - v * f
	KT1_CHECK_EQ(v[87][0], 100.0f + 0.40f * f);            // the pennant's tip
}

KT1_CASE("RALLY-READABLE", "the small mark keeps its size but its ring and pole keep a least width on screen, up to a cap") {
	const RallyLook look;
	const Trig trig{Cos, Sin, 3.14159265358979323846f};
	struct Widths { LuaNumber outer, ring, pole; };
	auto at = [&](LuaNumber epp) {
		std::vector<LuaNumber> x;
		EmitDecal(0.0f, 0.0f, 1.0f, epp, look, trig, [](LuaNumber, LuaNumber) { return 0.0f; }, [](DecalPrim) {},
		          [&](LuaNumber vx, LuaNumber, LuaNumber) { x.push_back(vx); }, [] {});
		return Widths{x[0], x[0] - x[1], x[83] - x[82]};
	};
	const Widths close = at(0.1f), play = at(0.5f), away = at(20.0f);
	KT1_CHECK(std::fabs(close.ring - look.ringW) < 1e-4f);
	KT1_CHECK(std::fabs(play.ring - look.leastPx * 0.5f) < 1e-4f);
	KT1_CHECK(std::fabs(play.pole - look.leastPx * 0.5f) < 1e-4f);
	KT1_CHECK(std::fabs(away.ring - 1.25f) < 1e-4f);      // a quarter of the radius, not a filled disc
	KT1_CHECK(close.outer == 5.0f && play.outer == 5.0f && away.outer == 5.0f);
}
