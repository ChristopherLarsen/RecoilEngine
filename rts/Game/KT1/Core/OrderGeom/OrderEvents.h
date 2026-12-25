/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the acknowledgement marks' list, the older marks' glyphs and the ETA labels' times (hud_orderlines.lua, the parts of
// hud/orderline_geom.lua it used). Engine-free.

#ifndef KT1_CORE_ORDERGEOM_ORDER_EVENTS_H
#define KT1_CORE_ORDERGEOM_ORDER_EVENTS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/OrderGeom/AckMark.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

constexpr int ID_INSERT = 1, ID_RECLAIM = 90, ID_STEP = 39401;   // the engine's and ord_orders' ids
constexpr LuaNumber SAME_PLACE = 16, SAME_TIME = 0.05f;   // DESIGN: elmos, seconds: one mark per place and frame
constexpr LuaNumber FORM_WINDOW = 3;                      // DESIGN: seconds a released formation's own slot orders are expected within
constexpr LuaNumber BUILD_LIFE = 0.7f;                    // DESIGN: a build order's mark, seconds

// A waypoint step is the rules' representation of a player move. Other internal
// commands (e.g. the intermediate move of an attack-move) have no waypoint.
inline int VisibleOrder(int id, int options) {
	constexpr int INTERNAL = 8; // engine CMD.OPT_INTERNAL
	if (id == ID_STEP) return 10; // CMD.MOVE
	return (options & INTERNAL) != 0 ? 0 : id; // STOP has no line
}

// Preview starts at the last drawable destination, using the same
// normalization as both line renderers. Skip inaccessible target ids.
template<class Commands, class Resolve>
bool LastDestination(const Commands& commands, Resolve resolve) {
	for (auto it = commands.rbegin(); it != commands.rend(); ++it) {
		if (FamilyOf(VisibleOrder(it->id, it->options)) == Fam::None) continue;
		if (resolve(*it)) return true;
	}
	return false;
}

// PARITY (audit-command-queue-display): Shift shows the queues of every unit the player can read, allies' too; my team
// first, then the allied teams in id order
template<class Allied>
inline std::vector<int> QueueTeams(int me, int count, Allied allied) {
	std::vector<int> out;
	if (me >= 0 && me < count) out.push_back(me);
	for (int t = 0; t < count; ++t) if (t != me && allied(t)) out.push_back(t);
	return out;
}

// Preserve team order within each priority. Only reorder when a draw cap applies.
template<class Selected>
inline void LimitArmy(std::vector<int>& units, size_t limit, int hover, Selected selected) {
	if (units.size() <= limit) return;
	std::stable_partition(units.begin(), units.end(), selected);
	if (const auto it = std::find(units.begin() + limit, units.end(), hover); it != units.end() && limit > 0)
		units[limit - 1] = hover;
	units.resize(limit);
}

// UI-153 R9: drop or redraw on the same frame as input changes. A steady
// selection still needs periodic travel-time updates while it moves.
struct EtaRefresh {
	int remaining = 0;
	unsigned selection = 0;
	int hover = -1;
	bool Due(bool visible, unsigned changes, int unit, int interval) {
		if (!visible) { remaining = 0; return false; }
		if (remaining > 1 && selection == changes && hover == unit) { --remaining; return false; }
		selection = changes;
		hover = unit;
		remaining = interval;
		return true;
	}
};

struct Ack {
	LuaNumber x = 0, y = 0, z = 0, t = 0;
	Fam fam = Fam::Movement;
	int cmd = 0, def = 0, team = 0;     // def: a build order's
	bool ground = false, hasDir = false, drawn = false;
	LuaNumber dx = 0, dz = 0;
	int facing = 0;
};

// a queued order can come wrapped in an INSERT at the queue's end: the inner one is the player's
struct OrderGiven { int cmd = 0; std::vector<float> params = {}; };
inline std::optional<OrderGiven> Acknowledged(int cmd, const std::vector<float>& params) {
	if (cmd != ID_INSERT) return OrderGiven{cmd, params};
	constexpr size_t HEAD = 3;          // position, order, options
	if (params.size() < 2 || params[0] != -1) return std::nullopt;
	const int inner = static_cast<int>(params[1]);
	if (inner == ID_STEP) return std::nullopt;   // the orders gadget's waypoint step
	return OrderGiven{inner, std::vector<float>(params.begin() + std::min(HEAD, params.size()), params.end())};
}

// PARITY:lua/ui/game/commandmode.lua:689-719 (OnCommandIssued), faf-re moho/sim/CWldSession.cpp:9177, 10102: the interface marks an
// order as the player issues it, never one the game gives. player: who gave it, -1 a rule or a script. A rule's order counts where it
// stands for the player's (inPlace): a formation's first slot orders, one given while the player's is asked, and the pickup that replaces a load.
constexpr int ID_PICKUP = 39406;   // Core/Orders CUSTOM_PICKUP
inline bool LeavesMark(int player, int cmd, bool inPlace) { return player >= 0 || cmd == ID_PICKUP || inPlace; }

// the unit vector from the units' centre to the mark; none within 1 elmo
inline bool Direction(const std::vector<std::array<LuaNumber, 2>>& units, Ack& m) {
	if (units.empty()) return false;
	LuaNumber cx = 0, cz = 0;
	for (const auto& u : units) { cx += u[0]; cz += u[1]; }
	const auto n = static_cast<LuaNumber>(units.size());
	const LuaNumber dx = m.x - cx / n, dz = m.z - cz / n;
	const LuaNumber len = std::sqrt(dx * dx + dz * dz);
	if (len < 1) return false;
	m.dx = dx / len; m.dz = dz / len;
	return m.hasDir = true;
}

struct AckBook {
	std::vector<Ack> list;
	std::unordered_map<int, LuaNumber> formed;   // a released formation's units: their slot orders leave no mark

	bool Slot(int unit, int cmd, LuaNumber now) {
		const auto it = formed.find(unit);
		if (it == formed.end()) return false;
		const bool move = MarkKindOf(cmd) == MarkKind::Move || MarkKindOf(cmd) == MarkKind::AMove;
		const bool recent = now - it->second < FORM_WINDOW;
		if (!recent || move) formed.erase(it);
		return recent && move;
	}
	bool Same(LuaNumber x, LuaNumber z, LuaNumber now) const {
		return std::any_of(list.begin(), list.end(), [&](const Ack& m) {
			return std::fabs(m.x - x) < SAME_PLACE && std::fabs(m.z - z) < SAME_PLACE && now - m.t < SAME_TIME;
		});
	}
};

// UI-153 v5 R6: the acknowledgement's glyph: an icon of the HUD atlas or a polygon, unit half size
enum class AckGlyph { Move, Attack, Patrol, Guard, Repair, Reclaim, Capture, Load, Unload, Ferry, Nuke, Teleport, Tactical, Special, Sacrifice, Generic };
inline AckGlyph GlyphOf(int id) {
	switch (id) {
		case 10: return AckGlyph::Move;
		case 16: case 20: case 21: case 39404: return AckGlyph::Attack;        // FIGHT ATTACK AREA_ATTACK attack-move
		case 15: return AckGlyph::Patrol;
		case 25: case 39415: return AckGlyph::Guard;
		case 40: case 110: case 125: return AckGlyph::Repair;                  // REPAIR RESTORE RESURRECT
		case 90: return AckGlyph::Reclaim;
		case 130: return AckGlyph::Capture;
		case 75: case 76: return AckGlyph::Load;                               // LOAD_UNITS LOAD_ONTO
		case 80: case 81: return AckGlyph::Unload;
		case 39402: return AckGlyph::Ferry;
		case 39511: return AckGlyph::Nuke;
		case 39260: return AckGlyph::Teleport;
		case 39510: return AckGlyph::Tactical;
		case 105: return AckGlyph::Special;                                    // MANUALFIRE
		case 39520: return AckGlyph::Sacrifice;
		default: return AckGlyph::Generic;
	}
}
struct AtlasCell { LuaNumber x, y; };
inline std::optional<AtlasCell> IconOf(AckGlyph g) {        // pixels in LuaUI/skin/img/hudicons.png
	switch (g) {
		case AckGlyph::Move: return AtlasCell{2, 2};
		case AckGlyph::Attack: return AtlasCell{202, 2};
		case AckGlyph::Patrol: return AtlasCell{302, 2};
		case AckGlyph::Guard: return AtlasCell{102, 52};
		case AckGlyph::Repair: return AtlasCell{2, 102};
		case AckGlyph::Reclaim: return AtlasCell{102, 102};
		case AckGlyph::Capture: return AtlasCell{202, 102};
		default: return std::nullopt;
	}
}
using Polygon = std::vector<std::array<LuaNumber, 2>>;
inline Polygon Star(int points, LuaNumber inner, const SegTrig& trig) {
	Polygon p;
	for (int i = 0; i < points; ++i) {
		const LuaNumber r = i % 2 == 0 ? 1 : inner, a = static_cast<LuaNumber>(i) * trig.pi / static_cast<LuaNumber>(points / 2);
		p.push_back({trig.sin(a) * r, trig.cos(a) * r});
	}
	return p;
}
inline Polygon PolygonOf(AckGlyph g, const SegTrig& trig) {  // DESIGN
	switch (g) {
		case AckGlyph::Load: return {{0, -1}, {1, 0.8f}, {-1, 0.8f}};
		case AckGlyph::Unload: return {{0, 1}, {1, -0.8f}, {-1, -0.8f}};
		case AckGlyph::Ferry: return {{-1, 0}, {-0.4f, 0.7f}, {-0.4f, 0.25f}, {0.4f, 0.25f}, {0.4f, 0.7f}, {1, 0}, {0.4f, -0.7f}, {0.4f, -0.25f}, {-0.4f, -0.25f}, {-0.4f, -0.7f}};
		case AckGlyph::Teleport: return {{0, 1}, {0.7f, 0}, {0, -1}, {-0.7f, 0}};
		case AckGlyph::Tactical: return {{0, 1}, {0.8f, -0.2f}, {0.3f, -0.2f}, {0.3f, -1}, {-0.3f, -1}, {-0.3f, -0.2f}, {-0.8f, -0.2f}};
		case AckGlyph::Special: return {{0, 1}, {0.25f, 0.25f}, {1, 0}, {0.25f, -0.25f}, {0, -1}, {-0.25f, -0.25f}, {-1, 0}, {-0.25f, 0.25f}};
		case AckGlyph::Sacrifice: return Star(10, 0.45f, trig);
		case AckGlyph::Nuke: return Star(12, 0.5f, trig);
		default: return {{0, 0.5f}, {0.5f, 0}, {0, -0.5f}, {-0.5f, 0}};
	}
}

// orderline_geom Curve + Eta: the seconds to each leg's end along the centripetal curve through the start and every waypoint
struct Pt { LuaNumber x, z, workSeconds = 0; };
inline LuaNumber Between(Pt a, Pt b) { return std::sqrt((b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z)); }
inline std::vector<LuaNumber> Eta(const std::vector<Pt>& pts, LuaNumber speed) {
	std::vector<LuaNumber> out;
	const int m = static_cast<int>(pts.size());
	if (m < 2 || speed <= 0) return out;
	constexpr LuaNumber STEP = 32;      // DESIGN: elmos per curve piece
	constexpr int MOST = 24;            // DESIGN: pieces per leg
	constexpr LuaNumber LEAST = 1e-4f;  // DESIGN
	const auto at = [&](int i) -> Pt {
		if (i < 0) return {2 * pts[0].x - pts[1].x, 2 * pts[0].z - pts[1].z};
		if (i >= m) return {2 * pts[m - 1].x - pts[m - 2].x, 2 * pts[m - 1].z - pts[m - 2].z};
		return pts[i];
	};
	const auto knot = [&](Pt a, Pt b) { return std::max(std::sqrt(Between(a, b)), LEAST); };
	const auto mix = [](Pt a, Pt b, LuaNumber ta, LuaNumber tb, LuaNumber t) {
		const LuaNumber u = (tb - t) / (tb - ta), v = (t - ta) / (tb - ta);
		return Pt{a.x * u + b.x * v, a.z * u + b.z * v};
	};
	LuaNumber d = 0, work = 0;
	for (int i = 0; i + 1 < m; ++i) {
		const Pt p0 = at(i - 1), p1 = pts[i], p2 = pts[i + 1], p3 = at(i + 2);
		const LuaNumber t0 = 0, t1 = t0 + knot(p0, p1), t2 = t1 + knot(p1, p2), t3 = t2 + knot(p2, p3);
		const int n = std::max(1, std::min(MOST, static_cast<int>(std::ceil(Between(p1, p2) / STEP))));
		Pt last = p1;
		for (int k = 1; k <= n; ++k) {
			Pt c = p2;
			if (k < n) {
				const LuaNumber t = t1 + (t2 - t1) * static_cast<LuaNumber>(k) / static_cast<LuaNumber>(n);
				const Pt a1 = mix(p0, p1, t0, t1, t), a2 = mix(p1, p2, t1, t2, t), a3 = mix(p2, p3, t2, t3, t);
				c = mix(mix(a1, a2, t0, t2, t), mix(a2, a3, t1, t3, t), t1, t2, t);
			}
			d += Between(last, c);
			last = c;
		}
		// 20-048: the label is arrival at this site. Its build time delays
		// every later arrival, including another order at the same location.
		out.push_back(d / speed + work);
		work += pts[i + 1].workSeconds;
	}
	return out;
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
