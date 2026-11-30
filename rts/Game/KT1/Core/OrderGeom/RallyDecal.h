/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the factory rally decal (D12, the port of game-build hud_rally.lua's drawing). Engine-free.
// A selected factory with a rally shows a flat white ring with a flag icon on the ground at its last rally order (owner
// decision 2026-11-14); when its rally changes, the decal grows in once over `riseS` seconds of drawn sim time.
// Numbers are the Lua's (DESIGN / PLACEHOLDER labels there); arithmetic is in double as Lua's, vertices go out as float.

#ifndef KT1_CORE_ORDERGEOM_RALLY_DECAL_H
#define KT1_CORE_ORDERGEOM_RALLY_DECAL_H

#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace KT1 {
namespace Core {
namespace OrderGeom {

// a Lua number literal as a double: the engine compiles with -fsingle-precision-constant, so 0.45 alone is a float
inline double Num(long long num, long long den) { return static_cast<double>(num) / static_cast<double>(den); }   // KT1 lint: allow double Lua number arithmetic, draw only

struct RallyLook {
	double riseS = Num(45, 100);   // KT1 lint: allow double Lua number arithmetic, draw only; DESIGN: a newly set flag rises over this many seconds
	int maxFactories = 64;       // PLACEHOLDER: selected factories drawn
	double decalD = Num(25, 10) * 8;   // KT1 lint: allow double Lua number arithmetic, draw only; PLACEHOLDER: about 2.5 map units across (1 map unit = 8 elmos, OUT-0001)
	float alpha = 0.8f;          // PLACEHOLDER
	double ringW = Num(16, 10);   // KT1 lint: allow double Lua number arithmetic, draw only; DESIGN: ring width in elmos ("thin")
	int ringSeg = 40;            // DESIGN
	double lift = Num(6, 10);   // KT1 lint: allow double Lua number arithmetic, draw only; DESIGN: elmos above the ground against z-fighting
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
	double x = 0.0, y = 0.0, z = 0.0;   // KT1 lint: allow double Lua number arithmetic, draw only
};

struct Rally {
	bool set = false;
	double x = 0.0, y = 0.0, z = 0.0;   // KT1 lint: allow double Lua number arithmetic, draw only
	int cmd = 0;
	int n = 0;                   // rally orders of a shown kind with a point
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
	std::snprintf(buf, sizeof(buf), "%d:%.0f:%.0f", r.n, r.x, r.z);
	return std::string(buf);
}

// the decal's size factor at an age (seconds since its rise): 0.2 -> 1 over riseS, then 1 (done: the rise is over)
struct Rise {
	double k = 1.0;   // KT1 lint: allow double Lua number arithmetic, draw only
	bool done = true;
};
inline Rise RiseAt(double age, const RallyLook& look) {   // KT1 lint: allow double Lua number arithmetic, draw only
	if (age < look.riseS) return {Num(2, 10) + Num(8, 10) * age / look.riseS, false};
	return {};
}

// the decal's vertices (hud_rally Decal): emit(mode, x, y, z) per vertex, begin(mode) / end() around each primitive.
// height(x, z) is the Lua's H: max(ground height, 0) + lift. Modes: 0 triangle strip (ring), 1 quads (pole), 2 triangles.
enum class DecalPrim { Strip = 0, Quads = 1, Triangles = 2 };

template<typename Height, typename Begin, typename Vertex, typename End>
void EmitDecal(double x, double z, double k, const RallyLook& look, Height&& height, Begin&& begin, Vertex&& vertex, End&& end) {   // KT1 lint: allow double Lua number arithmetic, draw only
	const double R = look.decalD / 2 * k;   // KT1 lint: allow double Lua number arithmetic, draw only
	const double ri = R - look.ringW;   // KT1 lint: allow double Lua number arithmetic, draw only
	begin(DecalPrim::Strip);
	for (int i = 0; i <= look.ringSeg; ++i) {
		const double t = static_cast<double>(i) / look.ringSeg * 2 * std::numbers::pi;   // KT1 lint: allow double Lua number arithmetic, draw only
		const double c = std::cos(t), s = std::sin(t);   // KT1 lint: allow double Lua number arithmetic, draw only
		const double ox = x + c * R, oz = z + s * R;   // KT1 lint: allow double Lua number arithmetic, draw only
		const double ix = x + c * ri, iz = z + s * ri;   // KT1 lint: allow double Lua number arithmetic, draw only
		vertex(ox, height(ox, oz), oz);
		vertex(ix, height(ix, iz), iz);
	}
	end();
	// flag icon in decal space (units of the ring radius; +v is map north): pole and pennant, PLACEHOLDER shape
	const double POLE[4][2] = {{-Num(30, 100), -Num(50, 100)}, {-Num(20, 100), -Num(50, 100)}, {-Num(20, 100), Num(50, 100)}, {-Num(30, 100), Num(50, 100)}};   // KT1 lint: allow double,frame-literal Lua number arithmetic, draw only
	const double PENNANT[3][2] = {{-Num(20, 100), Num(50, 100)}, {Num(40, 100), Num(28, 100)}, {-Num(20, 100), Num(6, 100)}};   // KT1 lint: allow double Lua number arithmetic, draw only
	const double f = ri * Num(9, 10);   // KT1 lint: allow double Lua number arithmetic, draw only
	begin(DecalPrim::Quads);
	for (const auto& q : POLE) {
		const double px = x + q[0] * f, pz = z - q[1] * f;   // KT1 lint: allow double Lua number arithmetic, draw only
		vertex(px, height(px, pz), pz);
	}
	end();
	begin(DecalPrim::Triangles);
	for (const auto& q : PENNANT) {
		const double px = x + q[0] * f, pz = z - q[1] * f;   // KT1 lint: allow double Lua number arithmetic, draw only
		vertex(px, height(px, pz), pz);
	}
	end();
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
