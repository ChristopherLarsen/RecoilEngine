/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the neighbour-link look of scripts/pm/link.lua (owner 2026-11-06, T1-PGEN-A; visual only), stepped where the
// Lua's Link.Tick ran: inside the unit's anim Loop tick (LUA-FREE S36). No engine include.
//
// The Lua: at the first tick the four plugs (conn_n/e/s/w) move in by TRAVEL at once and the lamps (lamp_n/e/s/w) hide. Each tick,
// for each side in N, E, S, W order, the side wants a link when the unit is not under construction and a finished, living unit of the
// same kind stands in the cell beside that side; on a change the plug moves out (to 0) or back in over TIME and the lamp shows or
// hides. The adapter answers the neighbour question (Offset gives the cell beside a side); Tick makes the piece calls in the Lua's order.
// Probes: link.mask (the linked sides, "NESW" order), link.n/e/s/w (1 linked, 0 not).

#ifndef KT1_CORE_UNITANIM_LINK_H
#define KT1_CORE_UNITANIM_LINK_H

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::UnitAnim {

constexpr int N_LINK_SIDE = 4;    // DESIGN: n, e, s, w
constexpr int N_LINK_PIECE = 8;   // DESIGN: the four plugs, then the four lamps
enum LinkOp { LK_MOVE_NOW, LK_MOVE, LK_SHOW, LK_HIDE };

struct LinkCall {
	LinkOp op;
	int piece;         // 0..3 the plug of side n, e, s, w; 4..7 its lamp
	int axis = 0;      // the move axis (0 x, 1 y, 2 z, as the engine's unit script)
	float dest = 0;    // LK_MOVE, LK_MOVE_NOW
	float speed = 0;   // LK_MOVE: elmos per second
};

struct LinkState {
	bool started = false;
	bool on[N_LINK_SIDE] = {false, false, false, false};
};

// what the saved game keeps of one unit's link look: its piece numbers (-1: the model has none), its cell and the state
struct LinkSaved {
	int32_t pieces[N_LINK_PIECE] = {-1, -1, -1, -1, -1, -1, -1, -1};
	float cell = 0;
	LinkState s;
};

namespace Link {
	constexpr const char* PIECE_NAMES[N_LINK_PIECE] = {
		"conn_n", "conn_e", "conn_s", "conn_w", "lamp_n", "lamp_e", "lamp_s", "lamp_w",
	};

	// The model is visited in piece index order, as in GetUnitPieceMap. A later piece of the same name wins.
	// The lookup supplies the script slot, or -1 if the script does not map that model piece.
	template<typename Lookup>
	inline void BindPiece(LinkSaved& link, std::string_view name, int32_t index, const Lookup& scriptSlot) {
		for (int slot = 0; slot < N_LINK_PIECE; ++slot) {
			if (name == PIECE_NAMES[slot]) {
				link.pieces[slot] = scriptSlot(index);
				return;
			}
		}
	}

	// Model x runs to the east of a building that faces south. A model whose conn_e stands on the other side has the two names the wrong
	// way round (T1-PGEN-Z): its plugs and lamps change places, so each one moves into the hull and answers the neighbour on its own side.
	inline void EastIsEast(LinkSaved& link, float connEastX) {
		constexpr int E = 1, W = 3;
		if (link.pieces[E] < 0 || link.pieces[W] < 0 || connEastX >= 0) return;
		std::swap(link.pieces[E], link.pieces[W]);
		std::swap(link.pieces[N_LINK_SIDE + E], link.pieces[N_LINK_SIDE + W]);
	}

	constexpr float TRAVEL = 1.28f;    // PARITY: pm/link.lua LINK_TRAVEL, elmos (owner request 2026-11-06)
	constexpr float TIME = 0.5f;       // PARITY: pm/link.lua LINK_TIME, seconds (owner request)
	constexpr float CELL_PER_XSIZE = 8;     // DESIGN: pm/link.lua cell = xsize * 8 (elmos per footprint square)
	constexpr int DEFAULT_XSIZE = 2;        // DESIGN: pm/link.lua (X.ud.xsize or 2)
	constexpr float NEAR = 0.3f;            // DESIGN: pm/link.lua, the search radius as a share of the cell
	constexpr char KEYS[N_LINK_SIDE + 1] = "NESW";   // DESIGN: the mask letters in side order

	// pm/link.lua SIDES: the move axis, the sign of the Move that pulls the plug in, and the neighbour's local direction (x east, z south)
	struct Side { int axis; float sign; int dx, dz; };
	constexpr Side SIDES[N_LINK_SIDE] = {
		{2, 1.0f, 0, -1},    // n: z_axis, +1
		{0, -1.0f, 1, 0},    // e: x_axis, -1
		{2, -1.0f, 0, 1},    // s: z_axis, -1
		{0, 1.0f, -1, 0},    // w: x_axis, +1
	};

	inline float Cell(int xsize) { return float(xsize) * CELL_PER_XSIZE; }
	inline float Radius(float cell) { return cell * NEAR; }

	// the world offset of the cell beside a side, with c, sn the heading's cosine and sine rounded to -1, 0 or 1 (structures turn
	// in quarter steps): pm/link.lua NeighbourOn
	inline void Offset(int side, int c, int sn, float cell, float& wx, float& wz) {
		const Side& s = SIDES[side];
		wx = float(s.dx * c + s.dz * sn) * cell;
		wz = float(-s.dx * sn + s.dz * c) * cell;
	}

	// one Link.Tick: want[k] is whether side k has a link now (not under construction and a neighbour there)
	inline void Tick(LinkState& s, const bool want[N_LINK_SIDE], std::vector<LinkCall>& out) {
		if (!s.started) {   // created retracted, instantly
			s.started = true;
			for (int k = 0; k < N_LINK_SIDE; ++k) {
				out.push_back({LK_MOVE_NOW, k, SIDES[k].axis, SIDES[k].sign * TRAVEL, 0});
				out.push_back({LK_HIDE, N_LINK_SIDE + k});
			}
		}
		const float speed = TRAVEL / TIME;
		for (int k = 0; k < N_LINK_SIDE; ++k) {
			if (want[k] == s.on[k]) continue;
			s.on[k] = want[k];
			out.push_back({LK_MOVE, k, SIDES[k].axis, want[k] ? 0.0f : SIDES[k].sign * TRAVEL, speed});
			out.push_back({want[k] ? LK_SHOW : LK_HIDE, N_LINK_SIDE + k});
		}
	}

	inline std::string Mask(const LinkState& s) {
		std::string m;
		for (int k = 0; k < N_LINK_SIDE; ++k) if (s.on[k]) m += KEYS[k];
		return m;
	}
} // namespace Link

} // namespace KT1::Core::UnitAnim

#endif
