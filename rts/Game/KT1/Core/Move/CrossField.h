/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost: which units the give-way look at a crossing (CSupComGroundMoveType::UpdateCrossing) has to test in full.
// A copy of the quad field's lists for one ground step, with the few numbers that rule a unit out: out of reach, no mover,
// driving the same way, or not where the two lines can meet. It only leaves out units that the full test leaves out too
// (match option kt1crowdfast 8). Engine-free; Unit is only passed through.

#ifndef KT1_CORE_MOVE_CROSS_FIELD_H
#define KT1_CORE_MOVE_CROSS_FIELD_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Move/CrowdOutside.h"

namespace KT1::Core::Move {

struct CrossMover {
	float x = 0.0f, z = 0.0f, r = 0.0f;
	float dirX = 0.0f, dirZ = 0.0f;   // the line it travels along, length 1
	float half = -1.0f;               // its half footprint; negative: no mover, or no ground traffic
};

// the look of one unit: its place, line and half footprint, and the constants of the full test
struct CrossLook {
	float x, z, reach;
	float dirX, dirZ, half;
	float maxCos, margin, look;
};

// whether a line's direction is one; the bounds below need length 1
inline bool CrossLine(float x, float z) { return std::fabs(x * x + z * z - 1.0f) < 0.001f; }

template<class Unit> class CrossField {
public:
	static constexpr int BLOCK = 8;   // entries side by side, so that the compiler tests several at once

	void Begin(size_t units, size_t quads)
	{
		blocks.clear();
		next.clear();
		first.assign(1, 0);
		first.reserve(quads + 1);
		head.assign(units, -1);
		copied.resize(units);
		strays.clear();
		build++;
		used = 0;
		outside = crowdOutside;
	}
	bool Has(int id) const { return head[id] >= 0; }
	void Add(int id, Unit* unit, const CrossMover& m)
	{
		if (used == int(blocks.size()) * BLOCK) {
			blocks.emplace_back();
			next.resize(next.size() + BLOCK, -1);
		}
		blocks[used / BLOCK].unit[used % BLOCK] = unit;
		Put(used, m);
		if (head[id] < 0)
			copied[id] = m;
		next[used] = head[id];
		head[id] = used++;
	}
	// the unit's copy again, in another quad
	void AddAgain(int id, Unit* unit)
	{
		const Block& b = blocks[head[id] / BLOCK];
		const int i = head[id] % BLOCK;
		Add(id, unit, {b.x[i], b.z[i], b.r[i], b.dirX[i], b.dirZ[i], b.half[i]});
	}
	void EndQuad()
	{
		used = int(blocks.size()) * BLOCK;
		first.push_back(int(blocks.size()));
	}

	// a unit's own update is done
	void Set(int id, const CrossMover& m)
	{
		for (int i = head[id]; i >= 0; i = next[i])
			Put(i, m);
		const CrossMover& o = copied[id];
		if (m.half >= 0.0f && strays.size() <= MAX_STRAYS && (m.half != o.half || m.r != o.r || Strays(m.x - o.x, m.z - o.z, m.dirX - o.dirX, m.dirZ - o.dirZ)))
			strays.push_back(id);
	}

	// nothing but the units' own updates has changed a unit or a list since Begin
	bool Fresh() const { return outside == crowdOutside; }

	// found(unit) for each entry of the quad that the full test may keep, in the order of the quad's list
	template<class Found> void Near(int quad, const CrossLook& l, const Found& found) const
	{
		const Bounds w(l, 0.0f, 0.0f);
		for (int n = first[quad]; n < first[quad + 1]; ++n) {
			const Block& b = blocks[n];
			int keep[BLOCK];
			for (int i = 0; i < BLOCK; ++i) {
				keep[i] = Keep(b, i, l, w);
			}
			int any = 0;
			for (int i = 0; i < BLOCK; ++i)
				any |= keep[i];
			if (any == 0)
				continue;
			for (int i = 0; i < BLOCK; ++i) {
				if (keep[i] != 0)
					found(b.unit[i]);
			}
		}
	}

	// Looks made before the units' updates, which may run on several threads: what a look finds later is among these, as long as neither unit has
	// gone further than MOVE or turned its line by more than TURN since. A unit that has is a stray: a look that may find one is made anew.
	static constexpr float MOVE = 4.0f;
	static constexpr float TURN = 0.1f;
	static constexpr size_t MAX_STRAYS = 32;
	struct Ahead {
		struct At { int quad, entry; };
		CrossLook look;
		std::vector<At> found;   // by quad, in the order of its list
		uint32_t build = 0;
	};

	// by unit id: who may look ahead, a mover as it was copied
	const CrossMover& Copied(int id) const { return copied[id]; }

	// of one quad; quads in ascending order, those within the look's reach + MOVE
	void LookAhead(int quad, const CrossLook& l, Ahead& to) const
	{
		const Bounds w(l, MOVE * 2.0f, TURN);
		for (int n = first[quad]; n < first[quad + 1]; ++n) {
			int keep[BLOCK];
			for (int i = 0; i < BLOCK; ++i)
				keep[i] = Keep(blocks[n], i, l, w);
			for (int i = 0; i < BLOCK; ++i) {
				if (keep[i] != 0)
					to.found.push_back({quad, n * BLOCK + i});
			}
		}
	}
	void BeginAhead(const CrossLook& l, Ahead& to) const
	{
		to.look = l;
		to.found.clear();
		to.build = build;
	}

	// found(unit) as Near for each of `quads` (ascending), from the look ahead; false: not to be had from it, and nothing was found
	template<class Quads, class Found> bool FromAhead(const Ahead& from, const CrossLook& l, const Quads& quads, const Found& found) const
	{
		const CrossLook& o = from.look;
		if (from.build != build || strays.size() > MAX_STRAYS || l.half != o.half || l.reach != o.reach || Strays(l.x - o.x, l.z - o.z, l.dirX - o.dirX, l.dirZ - o.dirZ))
			return false;
		const Bounds w(l, 0.0f, 0.0f);
		for (const int id: strays) {
			if (Keep(blocks[head[id] / BLOCK], head[id] % BLOCK, l, w) != 0)
				return false;
		}
		auto quad = quads.begin();
		for (const typename Ahead::At& at: from.found) {
			while (quad != quads.end() && *quad < at.quad)
				++quad;
			if (quad == quads.end())
				break;
			const Block& b = blocks[at.entry / BLOCK];
			if (*quad == at.quad && Keep(b, at.entry % BLOCK, l, w) != 0)
				found(b.unit[at.entry % BLOCK]);
		}
		return true;
	}

private:
	struct Block {
		float x[BLOCK] = {}, z[BLOCK] = {}, r[BLOCK] = {}, dirX[BLOCK] = {}, dirZ[BLOCK] = {};
		float half[BLOCK] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
		Unit* unit[BLOCK] = {};
	};
	// the bounds of a look, wider by how far the two units may still move against each other and how far each line may still turn
	struct Bounds {
		// the full test compares the way a to where the lines meet with need = half + its half + margin: need < a <= need + look.
		// a = along - lat * cos / sin, and |cos| <= maxCos (0.71) bounds the second part by 1.0083 |lat|. The head-on test wants
		// cos < -0.7, 0 < along < 10 half and |lat| < both halves. Every bound here is a little wider, for the rounding
		static constexpr float WIDER = 0.05f;
		float low, high, ahead, lane, cosine, facing, move, turn;
		Bounds(const CrossLook& l, float move, float turn)
			: low(l.half + l.margin - WIDER), high(l.half + l.margin + l.look + WIDER), ahead(l.half * 10.0f + WIDER), lane(l.half + WIDER),
			  cosine(l.maxCos + 0.001f + turn * (2.0f + turn)), facing(-0.69f + turn * (2.0f + turn)), move(move), turn(turn) {}
	};
	static int Keep(const Block& b, int i, const CrossLook& l, const Bounds& w)
	{
		const float dx = b.x[i] - l.x;
		const float dz = b.z[i] - l.z;
		const float reach = l.reach + b.r[i] + w.move;
		// how far a place along or beside the line may still shift
		const float shift = w.move + reach * w.turn;
		const float along = dx * l.dirX + dz * l.dirZ;
		const float lat = std::fabs(dz * l.dirX - dx * l.dirZ) - shift;
		const float slant = (lat + shift * 2.0f) * 1.01f;
		const float cos = l.dirX * b.dirX[i] + l.dirZ * b.dirZ[i];
		const int crosses = int(along + shift >= w.low - slant) & int(along - shift <= w.high + b.half[i] + slant);
		const int headOn = int(cos < w.facing) & int(along + shift > -Bounds::WIDER) & int(along - shift < w.ahead) & int(lat < w.lane + b.half[i]);
		return int(dx * dx + dz * dz < reach * reach) & int(b.half[i] >= 0.0f) & int(cos < w.cosine) & (crosses | headOn);
	}
	static bool Strays(float dx, float dz, float dirX, float dirZ)
	{
		return !(dx * dx + dz * dz <= MOVE * MOVE * 0.98f && dirX * dirX + dirZ * dirZ <= TURN * TURN * 0.98f);
	}
	void Put(int at, const CrossMover& m)
	{
		Block& b = blocks[at / BLOCK];
		const int i = at % BLOCK;
		b.x[i] = m.x;
		b.z[i] = m.z;
		b.r[i] = m.r;
		b.dirX[i] = m.dirX;
		b.dirZ[i] = m.dirZ;
		b.half[i] = m.half;
	}

	std::vector<Block> blocks;
	std::vector<int> first;   // by quad: its first block
	std::vector<int> head;    // by unit id: its last entry, or -1
	std::vector<int> next;    // by entry: the same unit's entry before it, or -1
	std::vector<CrossMover> copied;   // by unit id, of those in the field: as it was at Begin
	std::vector<int> strays;          // ids
	uint32_t build = 0;
	int used = 0;
	uint32_t outside = 0;
};

} // namespace KT1::Core::Move

#endif
