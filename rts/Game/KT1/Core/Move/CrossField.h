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

// Which looks a quad's movers can all be left out of by their lines alone: those along `x, z` or near it. `from` is the least cosine to it.
// A mover is left out when its line is within acos(cosine) of the look's. With every mover's line within A of (x, z), that holds for each
// look within acos(cosine) - A of (x, z), so from the cosine of that difference on
struct LineCone {
	float x = 0.0f, z = 0.0f;
	float least = 2.0f;   // the least cosine of a mover's line to (x, z); 2: no mover yet
	float from = -2.0f;   // -2: every look, 2: none

	void Add(float dirX, float dirZ, float cosine)
	{
		if (least > 1.5f) {
			x = dirX;
			z = dirZ;
			least = 1.0f;
		}
		const float c = x * dirX + z * dirZ;
		if (c >= least && from > -1.5f)
			return;
		least = std::min(least, c);
		// a little narrower than it is, for the rounding and for lines not quite of length 1
		const float cosA = std::clamp(least - 0.002f, -1.0f, 1.0f);
		const float wide = std::clamp(cosine + 0.002f, -1.0f, 1.0f);
		from = (cosA <= wide)? 2.0f: wide * cosA + std::sqrt((1.0f - wide * wide) * (1.0f - cosA * cosA)) + 0.002f;
	}
	bool LeavesOut(float dirX, float dirZ) const { return x * dirX + z * dirZ >= from; }
};

// whether a line's direction is one; the bounds below need length 1
inline bool CrossLine(float x, float z) { return std::fabs(x * x + z * z - 1.0f) < 0.001f; }

template<class Unit> class CrossField {
public:
	static constexpr float LEAST_COS = 0.001f;   // over maxCos, for the rounding
	static constexpr int BLOCK = 8;   // entries side by side, so that the compiler tests several at once

	// cosine: CrossLook::maxCos of the looks to come
	void Begin(size_t units, size_t quads, float cosine)
	{
		maxCos = cosine;
		cones.assign(quads, {});
		quadOf.clear();
		blocks.clear();
		next.clear();
		first.assign(1, 0);
		first.reserve(quads + 1);
		head.assign(units, -1);
		used = 0;
		outside = crowdOutside;
	}
	bool Has(int id) const { return head[id] >= 0; }
	void Add(int id, Unit* unit, const CrossMover& m)
	{
		if (used == int(blocks.size()) * BLOCK) {
			blocks.emplace_back();
			quadOf.push_back(int(first.size()) - 1);
			next.resize(next.size() + BLOCK, -1);
		}
		blocks[used / BLOCK].unit[used % BLOCK] = unit;
		Put(used, m);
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
	}

	// nothing but the units' own updates has changed a unit or a list since Begin
	bool Fresh() const { return outside == crowdOutside; }

	// found(unit) for each entry of the quad that the full test may keep, in the order of the quad's list
	// lines: leave a quad out by its cone
	template<class Found> void Near(int quad, const CrossLook& l, bool lines, const Found& found) const
	{
		if (lines && cones[quad].LeavesOut(l.dirX, l.dirZ))
			return;
		// the full test compares the way a to where the lines meet with need = half + its half + margin: need < a <= need + look.
		// a = along - lat * cos / sin, and |cos| <= maxCos (0.71) bounds the second part by 1.0083 |lat|. The head-on test wants
		// cos < -0.7, 0 < along < 10 half and |lat| < both halves. Every bound here is a little wider, for the rounding
		constexpr float WIDER = 0.05f;
		const float low = l.half + l.margin - WIDER;
		const float high = l.half + l.margin + l.look + WIDER;
		const float ahead = l.half * 10.0f + WIDER;
		const float lane = l.half + WIDER;
		const float cosine = l.maxCos + LEAST_COS;

		for (int n = first[quad]; n < first[quad + 1]; ++n) {
			const Block& b = blocks[n];
			int keep[BLOCK];
			for (int i = 0; i < BLOCK; ++i) {
				const float dx = b.x[i] - l.x;
				const float dz = b.z[i] - l.z;
				const float reach = l.reach + b.r[i];
				const float along = dx * l.dirX + dz * l.dirZ;
				const float lat = std::fabs(dz * l.dirX - dx * l.dirZ);
				const float slant = lat * 1.01f;
				const float cos = l.dirX * b.dirX[i] + l.dirZ * b.dirZ[i];
				const int crosses = int(along >= low - slant) & int(along <= high + b.half[i] + slant);
				const int headOn = int(cos < -0.69f) & int(along > -WIDER) & int(along < ahead) & int(lat < lane + b.half[i]);
				keep[i] = int(dx * dx + dz * dz < reach * reach) & int(b.half[i] >= 0.0f) & int(cos < cosine) & (crosses | headOn);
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

private:
	struct Block {
		float x[BLOCK] = {}, z[BLOCK] = {}, r[BLOCK] = {}, dirX[BLOCK] = {}, dirZ[BLOCK] = {};
		float half[BLOCK] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
		Unit* unit[BLOCK] = {};
	};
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
		if (m.half >= 0.0f)
			cones[quadOf[at / BLOCK]].Add(m.dirX, m.dirZ, maxCos + LEAST_COS);
	}

	std::vector<Block> blocks;
	std::vector<int> quadOf;  // by block
	std::vector<LineCone> cones;   // by quad: the lines its movers have had since Begin
	float maxCos = 1.0f;
	std::vector<int> first;   // by quad: its first block
	std::vector<int> head;    // by unit id: its last entry, or -1
	std::vector<int> next;    // by entry: the same unit's entry before it, or -1
	int used = 0;
	uint32_t outside = 0;
};

} // namespace KT1::Core::Move

#endif
