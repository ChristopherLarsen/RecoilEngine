/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core: ord_rally.lua's decisions and exit geometry, fac_exit.lua's rules (RallyCore.h). Float, in the Lua's
// order. Every `x ^ 2` of the Lua is pow(x, 2), exact in double, so it rounds to the float x * x. No engine include.

#include "RallyCore.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Rally {

namespace {

constexpr int32_t MAX_ORDERS = 501;          // PARITY:DS-000201 the original queues while a factory holds 500 orders or fewer
constexpr Num SQUARE = 8;                    // PARITY:engine SQUARE_SIZE, elmos per map unit (ord_rally.lua `* 8`)
constexpr Num HALF_SQUARE = 4;               // PARITY:engine SQUARE_SIZE / 2 (ord_rally.lua `* 4`: half a footprint)
constexpr Num ENGINE_NEAR = 256;             // DESIGN (ord_rally.lua ENGINE_NEAR, pin 6db14bea13: free spots 140-180 out)
constexpr Num LAUNCH_NEAR = 160;             // DESIGN (ord_rally.lua LAUNCH_NEAR, T36: 96 out)
constexpr Num EXIT_CLEAR = 4;                // PLACEHOLDER (ord_rally.lua EXIT_CLEAR, elmos past the factory's front edge)
constexpr Num DEFAULT_RALLY_AHEAD = static_cast<Num>(5.0);   // PARITY G0-FACEXIT [default_rally].offset_ahead (map units, FAC-002 v7 R8a)
constexpr Num SHIPYARD_RALLY_AHEAD = 10;       // PARITY:units.nx2 UEB0103 Economy.InitialRallyZ, and every other naval factory (map units)
constexpr Num WAY_PAST = 16;                  // DESIGN: elmos past the footprint's edge a unit is steered to: beyond it before its next slow update, short of the next building's skirt
constexpr Num MOVE_OFF_END = static_cast<Num>(2.5);         // PARITY G0-FACEXIT [exit_leg].move_off_end_offset (map units from the centre, FAC-002 v7 R8b)
constexpr Num NAVAL_BASE = static_cast<Num>(1.01);    // DESIGN: our value near the original's 1.0 (SeaFactoryUnit.lua modz)
constexpr Num NAVAL_STEP = static_cast<Num>(0.105);   // DESIGN: our value near the original's 0.1 per SizeZ (modz = 1.0 + 0.1 * SizeZ)
constexpr int32_t WAYPOINT_CMD = 39401;      // DESIGN (the orders gadget's waypoint step, ord_rally.lua 39401)

Num LuaMax(Num a, Num b) { return (b > a) ? b : a; }
Num Sq(Num v) { return v * v; }

RallyOrder MoveTo(Num x, Num z) {
	RallyOrder o;
	o.kind = Kind::Move;
	o.point = true;
	o.x = x;
	o.z = z;
	return o;
}

} // namespace

void RallyList::Set(const RallyOrder& order, bool add) {
	if (!add) orders.clear();
	if (static_cast<int32_t>(orders.size()) < MAX_ORDERS) orders.push_back(order);
}

int32_t RallyList::MaxOrders() { return MAX_ORDERS; }

Allow AllowRally(const AllowFacts& f) {
	if (!f.factory || f.kind == Kind::Other || f.numParams < 0) return Allow::Pass;
	const bool point = f.numParams >= 3;   // DESIGN: a point order has x, y, z (the engine command layout)
	if (point && f.hasPosition) {   // a point in the factory's own footprint is no rally (owner bug 2026-11-14, L4638)
		const Num halfX = static_cast<Num>(f.xsize) * HALF_SQUARE;
		const Num halfZ = static_cast<Num>(f.zsize) * HALF_SQUARE;
		if (std::fabs(f.px - f.fx) <= halfX && std::fabs(f.pz - f.fz) <= halfZ) return Allow::Pass;
	}
	const bool target = f.numParams == 1 && f.kind == Kind::Guard && f.targetValid;
	if (target && !f.fromLua && f.targetFactory) return Allow::Pass;   // REQ FAC-002 v5 R10: the assist order (fac_guard)
	if (!(point || target)) return Allow::Pass;
	if (f.kind != Kind::Guard && !point) return Allow::Pass;
	return Allow::Keep;
}

void Forward(int32_t facing, Num& fx, Num& fz) {
	switch (facing) {   // PARITY:ord_rally.lua FWD (build facing south, east, north, west); others: south
		case 1: fx = 1; fz = 0; return;
		case 2: fx = 0; fz = -1; return;   // DESIGN: build facing 2 = north (engine facing codes)
		case 3: fx = -1; fz = 0; return;   // DESIGN: build facing 3 = west (engine facing codes)
		default: fx = 0; fz = 1; return;
	}
}

ExitPoint TurnExit(const ExitPoint& pt, int32_t facing) {
	Num f1 = 0, f2 = 1;
	Forward(facing, f1, f2);
	return {f2 * pt.side + f1 * pt.fwd, -f1 * pt.side + f2 * pt.fwd};
}

int32_t NearestExit(std::span<const ExitPoint> points, int32_t facing, Num dx, Num dz) {
	int32_t nearest = -1;
	Num best = 0;
	for (size_t i = 0; i < points.size(); ++i) {
		const ExitPoint at = TurnExit(points[i], facing);
		const Num d = Sq(at.side * SQUARE - dx) + Sq(at.fwd * SQUARE - dz);
		// a tie keeps the first listed; facing north the last, which is the east side again (FAC-002 R8a (b), G0-FACEXIT [facing])
		if (nearest < 0 || d < best || (d == best && facing == 2)) { nearest = static_cast<int32_t>(i); best = d; }   // DESIGN: 2 = north
	}
	return nearest;
}

void WaysOut(std::span<const ExitPoint> points, int32_t facing, Num halfX, Num halfZ, Num gx, Num gz, std::vector<WayOut>& out) {
	out.clear();
	for (const ExitPoint& pt : points) {
		const ExitPoint at = TurnExit(pt, facing);
		const bool alongX = std::abs(at.side) > std::abs(at.fwd);
		WayOut w;
		w.dirX = alongX ? (at.side < 0 ? -1.0f : 1.0f) : 0.0f;
		w.dirZ = alongX ? 0.0f : (at.fwd < 0 ? -1.0f : 1.0f);
		const Num edge = alongX ? halfX : halfZ, across = (alongX ? at.fwd : at.side) * SQUARE;
		w.x = alongX ? w.dirX * (edge + WAY_PAST) : across;
		w.z = alongX ? across : w.dirZ * (edge + WAY_PAST);
		const Num along = gx * w.dirX + gz * w.dirZ, beside = std::abs((alongX ? gz : gx) - across);
		w.straight = along > edge && beside <= HALF_SQUARE;
		w.dist = Sq(w.x - gx) + Sq(w.z - gz);
		out.push_back(w);
	}
	// of two as near the one NearestExit picks, the first listed; facing north the last, which is the east side again (FAC-002 R8a (b))
	if (facing == 2) std::reverse(out.begin(), out.end());   // DESIGN: 2 = north
	std::stable_sort(out.begin(), out.end(), [](const WayOut& a, const WayOut& b) { return a.dist < b.dist; });
}

RallyOrder OwnRally(Num fx, Num fz, int32_t facing, bool shipyard) {
	Num f1 = 0, f2 = 1;
	Forward(facing, f1, f2);
	const Num ahead = (shipyard ? SHIPYARD_RALLY_AHEAD : DEFAULT_RALLY_AHEAD) * SQUARE;
	return MoveTo(fx + f1 * ahead, fz + f2 * ahead);
}

void MirroredPoints(Num sideX, Num sideZ, std::vector<ExitPoint>& out) {
	out.clear();
	out.push_back({sideX, sideZ});
	out.push_back({-sideX, sideZ});
}

int32_t MoveOffDelayFrames(Num delaySeconds, int32_t gameSpeed) {
	return static_cast<int32_t>(DetMath::RoundHalfUp(delaySeconds * static_cast<Num>(gameSpeed)));
}

bool EngineStepsOnly(std::span<const QueuedView> queue, Num fx, Num fz) {
	for (const QueuedView& c: queue) {
		const bool near = c.point && Sq(c.x - fx) + Sq(c.z - fz) <= ENGINE_NEAR * ENGINE_NEAR;
		if (!c.move || !near) return false;
	}
	return true;
}

void GroundExit(const GroundExitFacts& f, std::vector<ExitOrder>& out) {
	out.clear();
	Num f1 = 0, f2 = 1;
	Forward(f.facing, f1, f2);
	const Num sx = f2, sz = -f1;   // sideways: east for a south-facing factory
	const auto at = [&](Num side, Num fwd) { return MoveTo(f.fx + sx * side + f1 * fwd, f.fz + sz * side + f2 * fwd); };
	const Num exitSide = f.exitSide * SQUARE;
	const Num exitFwd = 0 * SQUARE + f.exitFwd * SQUARE;   // EXIT_FWD0 + EXIT_FWD * 8
	const Num facDepth = static_cast<Num>((f.facing % 2 == 0) ? f.facZsize : f.facXsize) * HALF_SQUARE;   // DESIGN: even facing (south, north) uses the z size (engine facing codes)
	const Num outLen = facDepth + static_cast<Num>(std::max(f.unitXsize, f.unitZsize)) * HALF_SQUARE + EXIT_CLEAR;
	std::vector<RallyOrder> orders;
	int32_t nExit = 1;
	size_t anchor = 0;   // the place of the patrol start in the orders; 0: none (the exit step is always first)
	if (!f.rally.empty()) {
		const RallyOrder& r1 = f.rally[0];
		if (!f.points.empty() && r1.point) {   // ECO-012 v10 R3d: the exit point nearest the first rally point
			// DESIGN (playtest bug 32, owner 2026-12-26: down the ramp, not through the building): the exit points turn with the
			// building, as its ramps do. The original adds them unturned (FactoryUnit.lua CalculateRollOffPoint)
			const ExitPoint turned = TurnExit(f.points[static_cast<size_t>(NearestExit(f.points, f.facing, r1.x - f.fx, r1.z - f.fz))], f.facing);
			const RallyOrder bp = MoveTo(f.fx + turned.side * SQUARE, f.fz + turned.fwd * SQUARE);
			// R3d: the unit is ordered to the nearer side point whenever the player has set a rally (ECO-012 case O: points at the
			// side axis, inside the front step, were dropped before)
			// PARITY (F1, FAF 3840 run P1-1797609653321339200): with a player rally the released unit goes to the side point and
			// then to the rally, with no step out of the front first; the step lay further forward than the side point, so the
			// unit backed about 0.32 factory depths to reach it
			orders.push_back(bp);
		} else {
			orders.push_back(at(0, outLen));   // DESIGN: no side point (no exit points, or a target rally): the step out of the front
		}
		for (size_t i = 0; i < f.rally.size(); ++i) {   // ORD-010 R7: the rally orders in their order
			const RallyOrder& o = f.rally[i];
			const bool valid = i < f.guardValid.size() ? f.guardValid[i] : true;
			if (o.kind == Kind::Guard && !valid) continue;
			// DS-000084 (parity: the original keeps the patrol's start in the factory's own queue, at the factory whose rally
			// it is, and the unit inherits it): a rally that begins with a patrol loops from that factory, not the exit point
			if (orders.size() == 1 && o.kind == Kind::Patrol) {
				RallyOrder start = MoveTo(f.rest ? f.restX : f.fx, f.rest ? f.restZ : f.fz);
				start.kind = Kind::Patrol;
				anchor = orders.size();
				orders.push_back(start);
			}
			orders.push_back(o);
		}
	} else {
		// no rally set (FAC-002 v7 R8): the factory's default rally lies straight ahead of its centre, turned with its facing (R8a (a));
		// the exit side is the map-axis side point nearest that rally, east on a tie (R8a (b)). First leg, from the build point with no
		// step out of the front, onto the centre line towards that side, ending at the footprint edge (R8b, internal: the move-off order);
		// then straight to the rally, where the unit rests (R8c: the corner is no stop). Then R10's assisted factory's rest point.
		const Num rx = f.fx + f1 * DEFAULT_RALLY_AHEAD * SQUARE;
		const Num rz = f.fz + f2 * DEFAULT_RALLY_AHEAD * SQUARE;
		// the factory's own exit points, turned with it as its ramps are (playtest bug 32); the move-off goes to the nearest to the
		// rally and completes as the centre passes the footprint edge on the way (MOVE_OFF_END): the order's goal radius
		Num ex = f.fx + ((rx < f.fx) ? -1 : 1) * MOVE_OFF_END * SQUARE, ez = f.fz;   // DESIGN: a factory without exit points
		if (const int32_t i = NearestExit(f.points, f.facing, rx - f.fx, rz - f.fz); i >= 0) {
			const ExitPoint turned = TurnExit(f.points[static_cast<size_t>(i)], f.facing);
			ex = f.fx + turned.side * SQUARE;
			ez = f.fz + turned.fwd * SQUARE;
		}
		orders.push_back(MoveTo(ex, ez));
		orders.push_back(MoveTo(rx, rz));
		if (f.rest) {
			Num b1 = 0, b2 = 1;
			Forward(f.restFacing, b1, b2);
			orders.push_back(MoveTo(f.restX + b2 * exitSide + b1 * exitFwd, f.restZ + (-b1) * exitSide + b2 * exitFwd));
		}
	}
	for (size_t i = 0; i < orders.size(); ++i)
		out.push_back({orders[i], i != 0, static_cast<int32_t>(i) < nExit, anchor != 0 && i == anchor});
}

bool SidePoint(Num fx, Num fz, int32_t facing, std::span<const ExitPoint> points, const RallyOrder& first, Num& x, Num& z) {
	return SidePoint(fx, fz, facing, points, first, ExitCorrection{}, x, z);
}

bool SidePoint(Num fx, Num fz, int32_t facing, std::span<const ExitPoint> points, const RallyOrder& first,
               const ExitCorrection& correction, Num& x, Num& z) {
	if (correction.fly || points.empty() || !first.point) return false;
	Num f1 = 0, f2 = 1;
	Forward(facing, f1, f2);
	const Num sx = f2, sz = -f1;
	const Num scale = correction.naval ? NAVAL_BASE + NAVAL_STEP * correction.sizeZ : static_cast<Num>(1);
	bool has = false;
	Num best = 0;
	for (const ExitPoint& pt: points) {
		const Num side = correction.naval ? correction.lateral : pt.side;
		Num fwd = correction.naval ? pt.fwd * scale : pt.fwd;
		if (correction.naval && std::fabs(fwd) < correction.clear) fwd = fwd < 0 ? -correction.clear : correction.clear;
		const Num wx = fx + (sx * side + f1 * fwd) * SQUARE;
		const Num wz = fz + (sz * side + f2 * fwd) * SQUARE;
		const Num d = Sq(wx - first.x) + Sq(wz - first.z);
		if (!has || d < best) {
			has = true;
			best = d;
			x = wx;
			z = wz;
		}
	}
	return true;
}

bool OverFactory(Num dx, Num dz, Num halfX, Num halfZ, Num hull) {
	return std::fabs(dx) < halfX + hull && std::fabs(dz) < halfZ + hull;
}

Num BuildSpin(const BuildSpinFacts& f) {
	if (f.points.empty() || (f.first != nullptr && !f.first->point)) return 0;
	if (f.own != nullptr) return *f.own;
	// DESIGN: L24568. A winged product flies along its nose, with no side
	// roll-off order. Face the default rally from the start so it does not
	// have to pivot at release or fly through the side of its factory.
	if (f.winged && f.first == nullptr) return 0;
	Num f1 = 0, f2 = 1;
	Forward(f.facing, f1, f2);
	const Num rx = f.first != nullptr ? f.first->x : f.fx + f1 * DEFAULT_RALLY_AHEAD * SQUARE;
	const Num rz = f.first != nullptr ? f.first->z : f.fz + f2 * DEFAULT_RALLY_AHEAD * SQUARE;
	const size_t nearest = static_cast<size_t>(NearestExit(f.points, f.facing, rx - f.fx, rz - f.fz));
	return nearest < f.spins.size() ? f.spins[nearest] : 0;
}

bool RebuildDrops(std::span<const QueueEntry> queue, std::span<const int32_t> rallyCmds, int32_t given, bool fly, bool side,
                  bool hasSideTag, int32_t sideTag, Num fx, Num fz, std::vector<int32_t>& drop, Num spot) {
	drop.clear();
	const int32_t q = static_cast<int32_t>(queue.size());
	if (given <= 0 || rallyCmds.size() != static_cast<size_t>(given)) return false;
	std::vector<int32_t> tail;   // the rally as it stands in the unit's queue
	for (size_t k = 0; k < rallyCmds.size(); ++k) {
		if (rallyCmds[k] == PATROL_CMD && (k == 0 || rallyCmds[k - 1] != PATROL_CMD)) tail.push_back(PATROL_CMD);
		tail.push_back(rallyCmds[k]);
	}
	const int32_t n = static_cast<int32_t>(tail.size());
	if (q < n) return false;
	for (int32_t k = 0; k < n; ++k) {   // the tail must still be the rally orders
		const QueueEntry& c = queue[static_cast<size_t>(q - n + k)];
		if (!(c.cmd == tail[static_cast<size_t>(k)] || c.cmd == WAYPOINT_CMD)) return false;
	}
	for (int32_t i = 0; i < q - n; ++i) {
		const QueueEntry& c = queue[static_cast<size_t>(i)];
		// A guard, wait or other inherited task cannot be a free-spot step.
		// Leave the whole queue to its owner, including any earlier moves.
		if ((!c.move && !c.waypoint) || !c.point) {
			drop.clear();
			return false;
		}
		bool keep = i == 0 && !fly && !side;
		const Num d = c.point ? Sq(c.x - fx) + Sq(c.z - fz) : 0;
		// the engine's own empty spot, farther out for a big product: a battleship sailed there first, 380 off (L23891). DESIGN: within an elmo
		const bool engines = spot > 0 && d > Sq(spot - 1) && d < Sq(spot + 1);
		if (c.point && d > ENGINE_NEAR * ENGINE_NEAR && c.cmd != WAYPOINT_CMD && !engines) keep = true;   // someone's order far off
		if (fly && c.move && c.point && d < LAUNCH_NEAR * LAUNCH_NEAR) keep = true;           // an aircraft's launch
		if (hasSideTag && c.tag == sideTag) keep = true;                                        // R3d's side-point move
		if (!keep) drop.push_back(c.tag);
	}
	return true;
}

bool PadFree(Num dist, Num sideA, Num sideB, Num fraction, bool destroyed) {
	if (destroyed) return true;
	return dist > fraction * LuaMax(sideA, sideB);
}

Num ShipExitOffset(Num base, Num step, Num length) { return base * (1 + step * length); }

int32_t NearestExit(std::span<const WorldPoint> exits, Num rx, Num rz) {
	int32_t best = -1;
	Num bd = 0;
	for (size_t i = 0; i < exits.size(); ++i) {
		const Num d = Sq(exits[i].x - rx) + Sq(exits[i].z - rz);
		if (best < 0 || d < bd) {
			best = static_cast<int32_t>(i);
			bd = d;
		}
	}
	return best;
}

Num PassLimit(Num rolloff, Num margin) { return rolloff + margin; }

} // namespace KT1::Core::Rally
