/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the classic order lines (D12, the port of game-build hud_orderlines.lua's classic look with
// hud/orderline_geom.lua's grouping, and the waypoint decal glyphs of its Segs). Engine-free.
// Units with the same queued orders share one line from the group's centre (UI-153 v3 R7); each leg runs to its
// waypoint, which draws its order kind's decal (owner design decision 2026-11-17). Arithmetic in the Lua's float.

#ifndef KT1_CORE_ORDERGEOM_CLASSIC_LINES_H
#define KT1_CORE_ORDERGEOM_CLASSIC_LINES_H

#include <array>
#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

using DetMath::LuaNumber;

// hud_orderlines FAMILY (and orderline_geom PALETTE keys)
enum class Fam : int { None = -1, Movement = 0, Hostile, Construction, Logistics, Special, Default, COUNT };

// orderline_geom PALETTE.new, DESIGN (rgb; the 4th value some carry is not read by the classic look)
inline const std::array<float, 3>& PaletteNew(Fam f) {
	static const std::array<float, 3> COL[] = {
		// logistics: PARITY commandgraphparams.lua default_TransportColors 654bc2 (overlay-transport-line-colour; was 0.6, 0.1, 1)
		// movement: PARITY:G0-ORDLINE move colour_rgb (UI-153 v11 R20: move and patrol one cyan-teal family; was blue 0, 0.58, 1)
		{2.0f / 255.0f, 242.0f / 255.0f, 241.0f / 255.0f}, {1.0f, 0.16f, 0.12f}, {1.0f, 0.82f, 0.0f}, {101.0f / 255.0f, 75.0f / 255.0f, 194.0f / 255.0f}, {0.1f, 0.9f, 0.3f}, {0.82f, 0.84f, 0.88f},
	};
	return COL[static_cast<int>(f) < 0 ? static_cast<int>(Fam::Default) : static_cast<int>(f)];
}

// orderline_geom PALETTE.old, DESIGN (Options: orderhues "old")
inline const std::array<float, 3>& PaletteOld(Fam f) {
	static const std::array<float, 3> COL[] = {
		{0.45f, 0.9f, 0.4f}, {1.0f, 0.35f, 0.25f}, {0.92f, 0.86f, 0.7f}, {0.95f, 0.85f, 0.3f}, {0.95f, 0.42f, 0.85f}, {0.82f, 0.84f, 0.88f},
	};
	return COL[static_cast<int>(f) < 0 ? static_cast<int>(Fam::Default) : static_cast<int>(f)];
}

// GEOM.Kind(id, FAMILY, NODRAW) with hud_orderlines' FAMILY and GEOM.NoDraw: a build order (id < 0) is construction;
// stop, self-destruct, the waits and stockpile draw nothing; the listed kinds have their family; other ids under
// SCRIPTED_MIN (10000) draw the default style, scripted ones nothing.
inline Fam FamilyOf(int id) {
	if (id < 0) return Fam::Construction;
	switch (id) {
		case 0: case 65: case 5: case 6: case 7: case 8: case 9: case 100: return Fam::None;   // STOP SELFD WAIT.. STOCKPILE
		case 20: case 16: case 21: case 39404: case 39510: case 39511: return Fam::Hostile;     // ATTACK FIGHT AREA_ATTACK AMOVE launches
		case 105: case 39520: return Fam::Special;                                              // MANUALFIRE, sacrifice
		case 10: case 15: return Fam::Movement;                                                 // MOVE PATROL
		case 75: case 80: case 76: case 81: case 39402: case 39260: return Fam::Logistics;      // loads, unloads, ferry, teleport
		case 25: case 39415: case 90: case 40: case 130: case 110: case 125: case 39500: return Fam::Construction;   // GUARD RECLAIM REPAIR CAPTURE RESTORE RESURRECT dock
		default: return id >= 10000 ? Fam::None : Fam::Default;
	}
}

// ack_mark.lua M.Kind (without the ground attack): the waypoint decal's kind
enum class MarkKind : int { None = -1, Move, Attack, AMove, Patrol, Guard, Repair, Capture, Load, Unload, Ferry };
inline MarkKind MarkKindOf(int id) {
	switch (id) {
		case 10: return MarkKind::Move;
		case 20: return MarkKind::Attack;
		case 16: case 39404: return MarkKind::AMove;
		case 15: return MarkKind::Patrol;
		case 25: case 39415: return MarkKind::Guard;
		case 40: return MarkKind::Repair;
		case 130: return MarkKind::Capture;
		case 75: case 76: return MarkKind::Load;     // LOAD_UNITS, LOAD_ONTO (UI-156 G: the mark on the transport)
		case 80: case 81: return MarkKind::Unload;   // UNLOAD_UNITS, UNLOAD_UNIT
		case 39402: return MarkKind::Ferry;
		default: return MarkKind::None;
	}
}
// hud_orderlines RINGED
inline bool Ringed(MarkKind k) {
	return k == MarkKind::Move || k == MarkKind::AMove || k == MarkKind::Patrol || k == MarkKind::Guard || k == MarkKind::Repair ||
	       k == MarkKind::Ferry;
}

struct Seg { LuaNumber x1, z1, x2, z2; };

// the engine's trig, as the Lua's math.cos / math.sin
struct SegTrig {
	LuaNumber (*cos)(LuaNumber a);
	LuaNumber (*sin)(LuaNumber a);
	LuaNumber pi;
};

// hud_orderlines Segs(kind, r, nil): the glyph's ground segments (no chevron without a direction), then AM.GlyphScale
inline std::vector<Seg> Segs(MarkKind kind, LuaNumber r, const SegTrig& trig) {
	std::vector<Seg> s;
	auto L = [&s](LuaNumber a, LuaNumber b, LuaNumber c, LuaNumber d) { s.push_back({a, b, c, d}); };
	switch (kind) {
		case MarkKind::Attack: {
			const LuaNumber h = r, k = r * 0.45f;
			const LuaNumber Q[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
			for (const auto& q : Q) {
				L(q[0] * h, q[1] * h, q[0] * (h - k), q[1] * h);
				L(q[0] * h, q[1] * h, q[0] * h, q[1] * (h - k));
			}
		} break;
		case MarkKind::Repair:
			L(-0.5f * r, 0, 0.5f * r, 0); L(0, -0.5f * r, 0, 0.5f * r);
			break;
		case MarkKind::Capture: {
			const LuaNumber h = r;
			L(-h, -h, h, -h); L(h, -h, h, h); L(h, h, -h, h); L(-h, h, -h, -h);
			L(0, 0.55f * r, 0, -0.55f * r); L(0, -0.55f * r, -0.3f * r, -0.2f * r); L(0, -0.55f * r, 0.3f * r, -0.2f * r);
		} break;
		case MarkKind::Unload:
			L(-0.7f * r, 0.5f * r, 0.7f * r, 0.5f * r); L(-0.7f * r, 0.5f * r, -0.7f * r, 0.15f * r); L(0.7f * r, 0.5f * r, 0.7f * r, 0.15f * r);
			L(0, 0.3f * r, 0, -0.6f * r); L(0, -0.6f * r, -0.3f * r, -0.25f * r); L(0, -0.6f * r, 0.3f * r, -0.25f * r);
			break;
		case MarkKind::Ferry:
			for (int i = 0; i <= 3; ++i) {
				const LuaNumber a = static_cast<LuaNumber>(i) * trig.pi / 2 + 0.785f;
				const LuaNumber c = trig.cos(a), sn = trig.sin(a);
				L(c * 1.2f * r, sn * 1.2f * r, c * 0.7f * r, sn * 0.7f * r);
			}
			L(-0.9f * r, 0, 0.9f * r, 0);
			break;
		case MarkKind::Load: {
			const LuaNumber DZ[2] = {-0.25f, 0.35f};
			for (const LuaNumber dz : DZ) {
				L(-0.7f * r, (dz - 0.25f) * r, 0, (dz + 0.15f) * r); L(0, (dz + 0.15f) * r, 0.7f * r, (dz - 0.25f) * r);
			}
		} break;
		default: break;   // move and attack-move: the chevron needs a direction (none on a waypoint); patrol, guard: ring only
	}
	if (kind == MarkKind::Load || kind == MarkKind::Unload) {   // AM.GlyphScale: 1 / 0.7
		const LuaNumber g = 1 / 0.7f;
		for (Seg& q : s) { q.x1 *= g; q.z1 *= g; q.x2 *= g; q.z2 *= g; }
	}
	return s;
}

// one queued order with a place (hud_orderlines Entries' leg)
struct Leg {
	int id = 0;
	Fam fam = Fam::Default;
	LuaNumber x = 0.0f, y = 0.0f, z = 0.0f;
	bool hasTarget = false;     // a one-param order: its unit or feature id
	LuaNumber target = 0.0f;
};

struct Entry {
	int unit = -1;
	LuaNumber x = 0.0f, y = 0.0f, z = 0.0f;
	std::vector<Leg> legs;
	bool factory = false;
	bool air = false;
};

struct Group {
	std::vector<int> members;   // entry indices, in join order
	int n = 0;
	LuaNumber x = 0.0f, z = 0.0f;
	std::vector<Leg> legs;      // the leader's legs (members[0]) at the mean points
	int leader = -1;            // the member nearest the centre (entry index)
};

struct GroupLook {
	LuaNumber groupR = 64.0f;        // DESIGN (orderline_geom GROUP_R): grid cell of the lookup
	LuaNumber shareR = 8.0f;         // DESIGN (SHARE_R): order points this close are the same point
	LuaNumber groupSpread = 800.0f;  // DESIGN (GROUP_SPREAD): members this far from the centre draw their own line
};

// orderline_geom Fit
inline void Fit(Group& g, const std::vector<Entry>& entries) {
	const int n = static_cast<int>(g.members.size());
	g.n = n;
	if (n == 0) return;
	LuaNumber sx = 0, sz = 0;
	std::vector<std::array<LuaNumber, 3>> sum;
	for (const int mi : g.members) {
		const Entry& m = entries[mi];
		sx = sx + m.x; sz = sz + m.z;
		for (size_t i = 0; i < m.legs.size(); ++i) {
			if (i >= sum.size()) sum.push_back({0, 0, 0});
			sum[i][0] = sum[i][0] + m.legs[i].x;
			sum[i][1] = sum[i][1] + m.legs[i].y;
			sum[i][2] = sum[i][2] + m.legs[i].z;
		}
	}
	const LuaNumber fn = static_cast<LuaNumber>(n);
	g.x = sx / fn; g.z = sz / fn;
	const Entry& lead = entries[g.members[0]];
	g.legs.clear();
	for (size_t i = 0; i < sum.size() && i < lead.legs.size(); ++i) {
		Leg l = lead.legs[i];
		l.x = sum[i][0] / fn; l.y = sum[i][1] / fn; l.z = sum[i][2] / fn;
		g.legs.push_back(l);
	}
	LuaNumber best = HUGE_VALF;
	for (const int mi : g.members) {
		const Entry& m = entries[mi];
		const LuaNumber dx = m.x - g.x, dz = m.z - g.z;
		const LuaNumber d = dx * dx + dz * dz;
		if (d < best) { best = d; g.leader = mi; }
	}
}

// orderline_geom Groups (NewGrouper, Add only): entries grouped in order; a factory, or an entry without legs, alone
inline std::vector<Group> Groups(const std::vector<Entry>& entries, const GroupLook& look = {}) {
	std::vector<Group> list;
	using Cell = std::tuple<bool, std::vector<int>, LuaNumber, LuaNumber>;   // sig (air, ids), floor(x / R), floor(z / R)
	std::map<Cell, std::vector<int>> cells;                                  // -> group indices in insertion order
	auto Sig = [](const Entry& e) { std::vector<int> s; for (const Leg& l : e.legs) s.push_back(l.id); return s; };
	auto Near = [&look](const Group& g, const Entry& e) {
		const LuaNumber dx = e.x - g.x, dz = e.z - g.z;
		if (dx * dx + dz * dz > look.groupSpread * look.groupSpread) return false;
		for (size_t i = 0; i < e.legs.size(); ++i) {
			if (i >= g.legs.size()) return false;
			const Leg& l = g.legs[i];
			const LuaNumber ax = e.legs[i].x - l.x, az = e.legs[i].z - l.z;
			if (ax * ax + az * az > look.shareR * look.shareR) return false;
			if (e.legs[i].hasTarget != l.hasTarget || (l.hasTarget && e.legs[i].target != l.target)) return false;
		}
		return true;
	};
	for (int ei = 0; ei < static_cast<int>(entries.size()); ++ei) {
		const Entry& e = entries[ei];
		int found = -1;
		std::vector<int> sig;
		const bool keyed = !e.legs.empty() && !e.factory;
		if (keyed) {
			sig = Sig(e);
			const LuaNumber cx = std::floor(e.legs[0].x / look.groupR), cz = std::floor(e.legs[0].z / look.groupR);
			for (int dx = -1; dx <= 1 && found < 0; ++dx) {
				for (int dz = -1; dz <= 1 && found < 0; ++dz) {
					const auto it = cells.find(Cell{e.air, sig, cx + static_cast<LuaNumber>(dx), cz + static_cast<LuaNumber>(dz)});
					if (it == cells.end()) continue;
					for (const int gi : it->second) {
						if (list[gi].n > 0 && Near(list[gi], e)) { found = gi; break; }
					}
				}
			}
		}
		if (found >= 0) {
			list[found].members.push_back(ei);
		} else {
			found = static_cast<int>(list.size());
			list.push_back(Group{});
			list.back().members.push_back(ei);
			if (keyed) cells[Cell{e.air, sig, std::floor(e.legs[0].x / look.groupR), std::floor(e.legs[0].z / look.groupR)}].push_back(found);
		}
		Fit(list[found], entries);
	}
	return list;
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
