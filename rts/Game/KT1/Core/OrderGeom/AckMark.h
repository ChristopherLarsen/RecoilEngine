/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the order acknowledgement mark (D12, the port of game-build lib/ack_mark.lua's size and colour and of
// hud_orderlines.lua's DrawMark geometry). Engine-free. UI-156 v2: a flat mark on the ground at an order's target, one
// shape and colour per order kind, its size on screen read from the zoom (pixels per map unit at the mark) and clamped.
// The values are ack_mark.lua's V as the widget hands them over (DESIGN numbers, or the development roster's). The
// mark's age, alpha and scale stay with the widget (AM.Frame) and come with each mark. Arithmetic in the Lua's float.

#ifndef KT1_CORE_ORDERGEOM_ACK_MARK_H
#define KT1_CORE_ORDERGEOM_ACK_MARK_H

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/OrderGeom/ClassicLines.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

// the mark kinds ack_mark.lua knows (M.Kind's names)
enum class AckKind : int { None = -1, Move, Attack, AttackGround, AMove, Patrol, Guard, Repair, Capture, Load, Unload, Ferry, COUNT };

inline AckKind AckKindOf(const std::string& n) {
	static const char* NAMES[] = {"move", "attack", "attack_ground", "amove", "patrol", "guard", "repair", "capture", "load", "unload", "ferry"};
	for (int i = 0; i < static_cast<int>(AckKind::COUNT); ++i) if (n == NAMES[i]) return static_cast<AckKind>(i);
	return AckKind::None;
}
inline const char* AckKindName(AckKind k) {
	static const char* NAMES[] = {"move", "attack", "attack_ground", "amove", "patrol", "guard", "repair", "capture", "load", "unload", "ferry"};
	return k == AckKind::None ? "" : NAMES[static_cast<int>(k)];
}

// ack_mark.lua V (the parts the drawing reads)
struct AckValues {
	LuaNumber scaleNear = 62, scaleMid = 26, scaleFar = 16;   // DESIGN: pixels per map unit at the three zooms
	LuaNumber moveNear = 76, moveMid = 56, moveFar = 46;      // DESIGN: the move mark's size there, px at 1440 lines
	std::array<float, 3> moveRgb = {255, 255, 255};           // DESIGN (owner): white
	struct KindValue { bool set = false; bool hasRgb = false; std::array<float, 3> rgb = {0, 0, 0}; LuaNumber mid = 0; LuaNumber gone = -1; };   // gone: seconds, below 0 none
	std::array<KindValue, static_cast<size_t>(AckKind::COUNT)> kinds{};   // V.kinds[name]; Move unused
	LuaNumber clampLo = 7, clampHi = 160;                     // DESIGN: V.clamp_px
	LuaNumber chevronWidth = 0.5f;                            // DESIGN
	LuaNumber fog = 0.7f;                                     // DESIGN
	LuaNumber moveGone = 1.0f, defaultLife = 0.7f, endScale = 0.8f;   // DESIGN: seconds; V.timeline
};

// the engine's log, as the Lua's math.log
struct LogFn { LuaNumber (*log)(LuaNumber a); };

// ack_mark Interp: the move mark's size at pixels per unit s, by the log of the scale between the zoom anchors
inline LuaNumber Interp(LuaNumber s, const AckValues& v, const LogFn& f) {
	const LuaNumber pts[3][2] = {{v.scaleFar, v.moveFar}, {v.scaleMid, v.moveMid}, {v.scaleNear, v.moveNear}};
	if (s <= pts[0][0]) return pts[0][1];
	if (s >= pts[2][0]) return pts[2][1];
	for (int i = 0; i < 2; ++i) {
		const LuaNumber* a = pts[i];
		const LuaNumber* b = pts[i + 1];
		if (s <= b[0]) {
			const LuaNumber t = (f.log(s) - f.log(a[0])) / (f.log(b[0]) - f.log(a[0]));
			return a[1] + (b[1] - a[1]) * t;
		}
	}
	return pts[2][1];
}

// ack_mark SizePx
inline LuaNumber SizePx(AckKind kind, LuaNumber s, const AckValues& v, const LogFn& f) {
	const LuaNumber move = Interp(s, v, f);
	if (kind == AckKind::Move || kind == AckKind::None || !v.kinds[static_cast<size_t>(kind)].set) return move;
	return move * (v.kinds[static_cast<size_t>(kind)].mid / v.moveMid);
}

inline LuaNumber ClampPx(LuaNumber px, const AckValues& v) { return std::min(v.clampHi, std::max(v.clampLo, px)); }

// ack_mark Kind: an order's mark; ground: an attack order on a map position
inline AckKind AckKindOf(int id, bool ground, const AckValues& v) {
	switch (MarkKindOf(id)) {
		case MarkKind::Move: return AckKind::Move;
		case MarkKind::Attack: return ground && v.kinds[static_cast<size_t>(AckKind::AttackGround)].set ? AckKind::AttackGround : AckKind::Attack;
		case MarkKind::AMove: return AckKind::AMove;
		case MarkKind::Patrol: return AckKind::Patrol;
		case MarkKind::Guard: return AckKind::Guard;
		case MarkKind::Repair: return AckKind::Repair;
		case MarkKind::Capture: return AckKind::Capture;
		case MarkKind::Load: return AckKind::Load;
		case MarkKind::Unload: return AckKind::Unload;
		case MarkKind::Ferry: return AckKind::Ferry;
		default: return AckKind::None;
	}
}
// ack_mark Life, Frame: R4: full strength at 0, gone at the life; move and attack-move fade without shrinking (owner 2026-11-14)
inline LuaNumber AckLife(AckKind kind, const AckValues& v) {
	if (kind == AckKind::Move) return v.moveGone;
	if (kind == AckKind::None) return v.defaultLife;
	const auto& k = v.kinds[static_cast<size_t>(kind)];
	return k.set && k.gone >= 0 ? k.gone : v.defaultLife;
}
struct AckFrame { LuaNumber alpha = 1, scale = 1; };
inline bool FrameAt(AckKind kind, LuaNumber age, const AckValues& v, AckFrame& out) {
	const LuaNumber life = AckLife(kind, v);
	age = std::max<LuaNumber>(age, 0);
	if (age >= life) return false;
	const LuaNumber k = age / life;
	out.alpha = 1 - k;
	out.scale = kind == AckKind::Move || kind == AckKind::AMove ? 1 : 1 - (1 - v.endScale) * k;
	return true;
}

// ack_mark Fog: the mark's strength factor in fog (R10)
inline LuaNumber Fog(bool inFog, const AckValues& v) { return inFog ? v.fog : 1.0f; }

// hud_orderlines DrawMark's size: from the screen points of the mark (s0), 8 elmos along x (s1) and along z (s2), the
// pixels per 8 elmos there (pxu), the size on screen px (clamped at 1440 lines, then by the view height) and the half size
// r in elmos. False where the Lua draws nothing (pxu < 0.5).
// DESIGN (owner 2026-12-31, playtest 1290 bug 27): the assist marks, repair's plus and guard's ring, at 40 % of their size
inline LuaNumber KindShare(AckKind kind) { return kind == AckKind::Repair || kind == AckKind::Guard ? 0.4f : 1.0f; }

struct MarkSize { LuaNumber pxu = 0, px = 0, r = 0; };
inline bool SizeOf(AckKind kind, LuaNumber scale, const LuaNumber s0[2], const LuaNumber s1[2], const LuaNumber s2[2], LuaNumber viewH,
                   const AckValues& v, const LogFn& f, MarkSize& out) {
	const LuaNumber ax = s1[0] - s0[0], ay = s1[1] - s0[1], bx = s2[0] - s0[0], by = s2[1] - s0[1];
	out.pxu = std::max(std::sqrt(ax * ax + ay * ay), std::sqrt(bx * bx + by * by));
	if (out.pxu < 0.5f) return false;
	out.px = ClampPx(SizePx(kind, out.pxu, v, f) * scale * KindShare(kind), v) * (viewH / 1440.0f);   // DESIGN: the comparison resolution's 1440 lines
	out.r = out.px / out.pxu * 8.0f * 0.5f;
	return true;
}

// ack_mark Rgb: the kind's colour, else the move mark's; lavender where neither has one
inline std::array<float, 3> Rgb(AckKind kind, const AckValues& v) {
	if (kind != AckKind::None && kind != AckKind::Move && v.kinds[static_cast<size_t>(kind)].set) {
		const auto& k = v.kinds[static_cast<size_t>(kind)];
		return k.hasRgb ? k.rgb : std::array<float, 3>{185, 170, 230};
	}
	return v.moveRgb;
}

// hud_orderlines RINGED
inline bool AckRinged(AckKind k) {
	return k == AckKind::Move || k == AckKind::AMove || k == AckKind::Patrol || k == AckKind::Guard || k == AckKind::Repair || k == AckKind::Ferry;
}

// hud_orderlines Segs(kind, r, m): the mark's ground segments; move and attack-move draw ack_mark's chevron when the mark
// has a direction
// True: nothing within r of (x, z) between the heights low and high can show in the view. m: the view projection, by columns.
// A twentieth of the view past its edges still counts as seen, for the lines' width.
inline bool OutOfView(const float m[16], float x, float z, float r, float low, float high) {
	constexpr float EDGE = 1.05f;             // DESIGN
	for (int axis = 0; axis < 2; ++axis) {
		for (const float side : {1.0f, -1.0f}) {
			const auto of = [&](int column) { return EDGE * m[column * 4 + 3] + side * m[column * 4 + axis]; };
			const float a = of(0), b = of(1), c = of(2);
			if (a * x + c * z + of(3) + (std::fabs(a) + std::fabs(c)) * r + std::max(b * low, b * high) < 0.0f) return true;
		}
	}
	return false;
}
inline std::vector<Seg> AckSegs(AckKind kind, LuaNumber r, bool hasDir, LuaNumber dx, LuaNumber dz, const AckValues& v, const SegTrig& trig) {
	if (kind == AckKind::Move || kind == AckKind::AMove) {
		std::vector<Seg> s;
		if (!hasDir) return s;
		const LuaNumber w = v.chevronWidth * r;
		const LuaNumber tx = dx * 0.35f * r, tz = dz * 0.35f * r;
		const LuaNumber bx = -dx * 0.2f * r, bz = -dz * 0.2f * r;
		const LuaNumber px = -dz, pz = dx;
		const LuaNumber ax = bx + px * w, az = bz + pz * w, cx = bx - px * w, cz = bz - pz * w;
		s.push_back({ax, az, tx, tz});
		s.push_back({cx, cz, tx, tz});
		return s;
	}
	MarkKind m = MarkKind::None;
	switch (kind) {
		case AckKind::Attack: case AckKind::AttackGround: m = MarkKind::Attack; break;
		case AckKind::Repair: m = MarkKind::Repair; break;
		case AckKind::Capture: m = MarkKind::Capture; break;
		case AckKind::Unload: m = MarkKind::Unload; break;
		case AckKind::Ferry: m = MarkKind::Ferry; break;
		case AckKind::Load: m = MarkKind::Load; break;
		default: return {};
	}
	return Segs(m, r, trig);
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
