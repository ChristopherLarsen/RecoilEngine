/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the factory rally decal (D12, the port of game-build hud_rally.lua's drawing). Engine-free.
// A selected factory with a rally shows a flat white ring with a flag icon on the ground at its last rally order (owner
// decision 2026-11-14); when its rally changes, the decal grows in once over `riseS` seconds of drawn sim time.
// Numbers are the Lua's (DESIGN / PLACEHOLDER labels there). The arithmetic is the Lua's, in its order and in its number
// type (DetMath::LuaNumber, a float in this engine); trig comes from the caller (the engine's math::cos / math::sin, as
// the Lua's math library).

#ifndef KT1_CORE_ORDERGEOM_RALLY_DECAL_H
#define KT1_CORE_ORDERGEOM_RALLY_DECAL_H

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

using DetMath::LuaNumber;

struct RallyLook {
	LuaNumber riseS = 0.45f;          // DESIGN: a newly set flag rises over this many seconds
	int maxFactories = 64;            // PLACEHOLDER: selected factories drawn
	LuaNumber decalD = 1.25f * 8;     // OWNER CHOICE 2026-12-31: half of the 2.5 map units it was (1 map unit = 8 elmos, OUT-0001)
	LuaNumber alpha = 0.8f;           // PLACEHOLDER
	LuaNumber ringW = 0.8f;           // DESIGN: ring width in elmos ("thin"), halved with the mark
	LuaNumber leastPx = 1.75f;        // DESIGN: the ring's and the pole's least width on screen, px, so the small mark stays readable
	LuaNumber mostRing = 0.25f;       // DESIGN: that least width widens the ring to at most this share of the radius
	LuaNumber mostPole = 0.12f;       // DESIGN: and the pole's half width to at most this, in decal units
	int ringSeg = 40;                 // DESIGN
	LuaNumber lift = 0.6f;            // DESIGN: elmos above the ground against z-fighting
};

// hud_rally.lua FAMILY: the rally order kinds a decal shows (engine CMD ids; 39404 the game's attack-move)
inline bool RallyKind(int cmd) {
	switch (cmd) {
		case 10: case 16: case 39404: case 20: case 15: case 25: case 40: case 90: return true;   // MOVE FIGHT AMOVE ATTACK PATROL GUARD REPAIR RECLAIM
		default: return false;
	}
}

// one rally order as the rally gadget publishes it (rules params rally_<i>_cmd, _t, _x, _y, _z), its point resolved by
// the caller (hud_rally PointOf: a unit's or feature's position, nil when not seen)
struct RallyOrder {
	int cmd = 0;
	bool hasPoint = false;
	LuaNumber x = 0.0f, y = 0.0f, z = 0.0f;
};

struct Rally {
	bool set = false;
	LuaNumber x = 0.0f, y = 0.0f, z = 0.0f;
	int cmd = 0;
	int n = 0;                        // rally orders of a shown kind with a point
};

// hud_rally Get: the last shown order with a point, and how many such orders there are
inline Rally RallyOf(const std::vector<RallyOrder>& orders) {
	Rally r;
	for (const RallyOrder& o : orders) {
		if (!RallyKind(o.cmd) || !o.hasPoint) continue;
		r.set = true;
		r.x = o.x; r.y = o.y; r.z = o.z;
		r.cmd = o.cmd;
		r.n += 1;
	}
	return r;
}

// the Lua's key, string.format("%d:%.0f:%.0f", n, x, z), or "" without a rally
inline std::string RallyKey(const Rally& r) {
	if (!r.set) return std::string();
	char buf[96];
	std::snprintf(buf, sizeof(buf), "%d:%.0f:%.0f", r.n, static_cast<double>(r.x), static_cast<double>(r.z));   // KT1 lint: allow double printf promotes, as Lua's string.format
	return std::string(buf);
}

// the decal's size factor at an age (seconds since its rise): 0.2 -> 1 over riseS, then 1 (done: the rise is over)
struct Rise {
	LuaNumber k = 1.0f;
	bool done = true;
};
inline Rise RiseAt(LuaNumber age, const RallyLook& look) {
	if (age < look.riseS) return {0.2f + 0.8f * age / look.riseS, false};
	return {};
}

// the engine's trig, as the Lua's math.cos / math.sin call it
struct Trig {
	LuaNumber (*cos)(LuaNumber a);
	LuaNumber (*sin)(LuaNumber a);
	LuaNumber pi;                     // math.pi
};

// the decal's vertices (hud_rally Decal): begin(prim), vertex(x, y, z) per vertex, end() around each primitive.
// height(x, z) is the Lua's H: math.max(ground height, 0) + lift. epp: elmos per screen pixel (0: unknown, no least width).
enum class DecalPrim { Strip = 0, Quads = 1, Triangles = 2 };

template<typename Height, typename Begin, typename Vertex, typename End>
void EmitDecal(LuaNumber x, LuaNumber z, LuaNumber k, LuaNumber epp, const RallyLook& look, const Trig& trig, Height&& height, Begin&& begin,
               Vertex&& vertex, End&& end) {
	const LuaNumber R = look.decalD / 2 * k;
	const LuaNumber least = look.leastPx * epp;
	const LuaNumber ri = R - std::max(look.ringW, std::min(least, look.mostRing * R));
	begin(DecalPrim::Strip);
	for (int i = 0; i <= look.ringSeg; ++i) {
		const LuaNumber t = static_cast<LuaNumber>(i) / static_cast<LuaNumber>(look.ringSeg) * 2 * trig.pi;
		const LuaNumber c = trig.cos(t), s = trig.sin(t);
		vertex(x + c * R, height(x + c * R, z + s * R), z + s * R);
		vertex(x + c * ri, height(x + c * ri, z + s * ri), z + s * ri);
	}
	end();
	// flag icon in decal space (units of the ring radius; +v is map north): pole and pennant, PLACEHOLDER shape
	static constexpr LuaNumber POLE[4][2] = {{-0.30f, -0.50f}, {-0.20f, -0.50f}, {-0.20f, 0.50f}, {-0.30f, 0.50f}};
	static constexpr LuaNumber PENNANT[3][2] = {{-0.20f, 0.50f}, {0.40f, 0.28f}, {-0.20f, 0.06f}};
	const LuaNumber f = (R - look.ringW) * 0.9f;
	const LuaNumber half = f > 0 ? std::min(least / 2 / f, look.mostPole) : 0;   // the pole's least half width, in decal units
	const LuaNumber wider = std::max(half - 0.05f, static_cast<LuaNumber>(0));   // beyond POLE's own
	begin(DecalPrim::Quads);
	for (const auto& q : POLE) {
		const LuaNumber px = x + (q[0] + (q[0] < -0.25f ? -wider : wider)) * f, pz = z - q[1] * f;
		vertex(px, height(px, pz), pz);
	}
	end();
	begin(DecalPrim::Triangles);
	for (const auto& q : PENNANT) {
		const LuaNumber px = x + q[0] * f, pz = z - q[1] * f;
		vertex(px, height(px, pz), pz);
	}
	end();
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
