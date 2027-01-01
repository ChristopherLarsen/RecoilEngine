/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom AckMark: the port of ack_mark.lua's size, clamp and colour and hud_orderlines DrawMark's geometry (D12).

#include "../KT1Test.h"

#include <cmath>
#include <vector>

#include "Game/KT1/Core/OrderGeom/AckMark.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber Cos(LuaNumber a) { return std::cos(a); }
LuaNumber Sin(LuaNumber a) { return std::sin(a); }
LuaNumber Log(LuaNumber a) { return std::log(a); }
// ack_mark.lua V with the owner's overrides, as the widget hands them over
AckValues Design() {
	AckValues v;
	auto K = [&v](AckKind k, float r, float g, float b, LuaNumber mid) {
		auto& e = v.kinds[static_cast<size_t>(k)];
		e.set = true; e.hasRgb = true; e.rgb = {r, g, b}; e.mid = mid;
	};
	K(AckKind::Attack, 220, 90, 70, 54); K(AckKind::Patrol, 80, 200, 215, 52); K(AckKind::Guard, 175, 145, 70, 50);
	K(AckKind::Repair, 205, 170, 60, 52); K(AckKind::Capture, 165, 135, 60, 48); K(AckKind::Load, 110, 95, 140, 44);
	K(AckKind::Unload, 115, 100, 160, 45); K(AckKind::Ferry, 185, 170, 230, 66); K(AckKind::AMove, 220, 90, 70, 56);
	return v;
}
}

KT1_CASE("ACKMARK-KIND", "ack_mark kind names round trip; ringed kinds as hud_orderlines RINGED") {
	for (int i = 0; i < static_cast<int>(AckKind::COUNT); ++i) KT1_CHECK(AckKindOf(AckKindName(static_cast<AckKind>(i))) == static_cast<AckKind>(i));
	KT1_CHECK(AckKindOf("build") == AckKind::None);
	KT1_CHECK(AckRinged(AckKind::Move) && AckRinged(AckKind::Patrol) && AckRinged(AckKind::Ferry));
	KT1_CHECK(!AckRinged(AckKind::Attack) && !AckRinged(AckKind::Capture) && !AckRinged(AckKind::Load));
}

KT1_CASE("ACKMARK-SIZE", "the move mark's size by the log of the zoom scale, clamped at the anchors; other kinds by their mid ratio") {
	const AckValues v = Design();
	const LogFn f{Log};
	KT1_CHECK(SizePx(AckKind::Move, 10.0f, v, f) == 46.0f);
	KT1_CHECK(SizePx(AckKind::Move, 16.0f, v, f) == 46.0f);
	KT1_CHECK(SizePx(AckKind::Move, 26.0f, v, f) == 56.0f);
	KT1_CHECK(SizePx(AckKind::Move, 100.0f, v, f) == 76.0f);
	const LuaNumber t = (std::log(20.0f) - std::log(16.0f)) / (std::log(26.0f) - std::log(16.0f));
	KT1_CHECK(SizePx(AckKind::Move, 20.0f, v, f) == 46.0f + 10.0f * t);
	KT1_CHECK(SizePx(AckKind::Attack, 26.0f, v, f) == 56.0f * (54.0f / 56.0f));
	KT1_CHECK(SizePx(AckKind::Guard, 62.0f, v, f) == 76.0f * (50.0f / 56.0f));
	KT1_CHECK(ClampPx(3.0f, v) == 7.0f && ClampPx(500.0f, v) == 160.0f && ClampPx(50.0f, v) == 50.0f);
}

KT1_CASE("ACKMARK-RGB", "colour: the kind's, the move mark's (white) for move and unknown kinds, lavender for a kind without one") {
	AckValues v = Design();
	KT1_CHECK(Rgb(AckKind::Move, v)[0] == 255.0f && Rgb(AckKind::Move, v)[2] == 255.0f);
	KT1_CHECK(Rgb(AckKind::Attack, v)[0] == 220.0f);
	KT1_CHECK(Rgb(AckKind::AttackGround, v)[0] == 255.0f);   // not in V.kinds (DESIGN): the move mark's
	v.kinds[static_cast<size_t>(AckKind::Ferry)].hasRgb = false;
	KT1_CHECK(Rgb(AckKind::Ferry, v)[0] == 185.0f && Rgb(AckKind::Ferry, v)[1] == 170.0f && Rgb(AckKind::Ferry, v)[2] == 230.0f);
	KT1_CHECK(Fog(true, v) == 0.7f && Fog(false, v) == 1.0f);
}

KT1_CASE("ACKMARK-SEGS", "segments: the chevron only with a direction, brackets for attack on the ground, load and unload scaled") {
	const AckValues v = Design();
	const SegTrig t{Cos, Sin, 3.14159265358979323846f};
	KT1_CHECK(AckSegs(AckKind::Move, 10.0f, false, 0, 0, v, t).empty());
	const std::vector<Seg> c = AckSegs(AckKind::AMove, 10.0f, true, 1.0f, 0.0f, v, t);
	KT1_CHECK(c.size() == 2);
	KT1_CHECK(c[0].x2 == 3.5f && c[0].z2 == 0.0f && c[0].x1 == -2.0f && c[0].z1 == 5.0f && c[1].z1 == -5.0f);
	KT1_CHECK(AckSegs(AckKind::AttackGround, 10.0f, false, 0, 0, v, t).size() == 8);
	KT1_CHECK(AckSegs(AckKind::Patrol, 10.0f, false, 0, 0, v, t).empty() && AckSegs(AckKind::Guard, 10.0f, false, 0, 0, v, t).empty());
	const std::vector<Seg> u = AckSegs(AckKind::Unload, 7.0f, false, 0, 0, v, t);
	KT1_CHECK(u.size() == 6 && std::fabs(u[0].x1 - (-0.7f * 7.0f) / 0.7f) < 1e-5f);
}

KT1_CASE("ACKMARK-DRAWSIZE", "DrawMark size: pixels per 8 elmos from the screen points, clamped size, half size in elmos; none under 0.5") {
	const AckValues v = Design();
	const LogFn f{Log};
	MarkSize m;
	const LuaNumber s0[2] = {100, 100}, s1[2] = {300, 100}, s2[2] = {100, 150};
	KT1_CHECK(SizeOf(AckKind::Move, 1.0f, s0, s1, s2, 1440.0f, v, f, m));
	KT1_CHECK(m.pxu == 200.0f && m.px == 76.0f && m.r == 76.0f / 200.0f * 8.0f * 0.5f);
	KT1_CHECK(SizeOf(AckKind::Move, 0.5f, s0, s1, s2, 720.0f, v, f, m) && m.px == 38.0f * 0.5f);
	MarkSize plus;
	KT1_CHECK(SizeOf(AckKind::Repair, 1.0f, s0, s1, s2, 1440.0f, v, f, plus) && plus.px == SizePx(AckKind::Repair, 200.0f, v, f) * 0.4f);   // playtest 1290 bug 27
	const LuaNumber t1[2] = {100.3f, 100}, t2[2] = {100, 100.2f};
	KT1_CHECK(!SizeOf(AckKind::Move, 1.0f, s0, t1, t2, 1440.0f, v, f, m));
}

KT1_CASE("ACK-MARK-VIEW", "a mark counts as off the view only when no point of it, at any height the ground has, shows") {
	// a camera at (0, 900, 700) looking down and forward: rows of the view, then a perspective projection, by columns
	const float s = 0.8f, c = 0.6f, near = 1.0f, far = 20000.0f, f = 1.6f, aspect = 1.78f;
	const float view[3][4] = {{1, 0, 0, 0}, {0, c, -s, -(900 * c - 700 * s)}, {0, s, c, -(900 * s + 700 * c)}};
	float m[16];
	for (int k = 0; k < 4; ++k) {
		const float w = k == 3 ? 1.0f : 0.0f;
		m[k * 4 + 0] = f / aspect * view[0][k];
		m[k * 4 + 1] = f * view[1][k];
		m[k * 4 + 2] = (far + near) / (near - far) * view[2][k] + 2 * far * near / (near - far) * w;
		m[k * 4 + 3] = -view[2][k];
	}
	const auto shows = [&](float x, float y, float z) {
		const auto row = [&](int r) { return m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r]; };
		return row(3) > 0 && std::fabs(row(0)) <= row(3) && std::fabs(row(1)) <= row(3);
	};
	int out = 0, in = 0, wrong = 0;
	for (float x = -4000; x <= 4000; x += 160) for (float z = -4000; z <= 2000; z += 160) for (const float r : {10.0f, 60.0f}) {
		const float low = -20, high = 180;
		const bool off = OutOfView(m, x, z, r, low, high);
		bool any = false;
		for (int i = 0; i < 24; ++i) for (const float y : {low, 60.0f, high})
			any |= shows(x + r * std::cos(i * 0.2618f), y, z + r * std::sin(i * 0.2618f)) || shows(x, y, z);
		out += off; in += any; wrong += off && any;
	}
	KT1_CHECK(wrong == 0);
	KT1_CHECK(in > 50 && out > in);
	KT1_CHECK(!OutOfView(m, 0, 0, 10, 0, 0) && OutOfView(m, 0, 4000, 10, 0, 0));
}
