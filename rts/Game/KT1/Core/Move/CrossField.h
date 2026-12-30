/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost: which units the give-way look at a crossing (CSupComGroundMoveType::UpdateCrossing) has to test in full.
// A copy of the quad field's lists for one ground step, with the few numbers that rule a unit out: out of reach, no mover,
// driving the same way, or not where the two lines can meet. It only leaves out units that the full test leaves out too
// (match option kt1crowdfast 8; 128 works out where the lines meet, instead of a bound on it). Engine-free; Unit is only passed through.

#ifndef KT1_CORE_MOVE_CROSS_FIELD_H
#define KT1_CORE_MOVE_CROSS_FIELD_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Move/CrowdOutside.h"

namespace KT1::Core::Move {

// kt1crowdfast 512, the looks worked out ahead: how far a unit's own update may take it from where it stood before the ground step, along x
// and along z, and how far its line may turn, for a list made before the step to hold. DESIGN: a push is seldom more; past it the unit is
// loose (CrossField::Set) or looks for itself, so these two numbers change the cost and never the result
constexpr float CROSS_SHIFT = 1.0f, CROSS_TURN = 0.02f;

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
	bool exact = false;   // kt1crowdfast 128
	float behindLook = -1.0f;   // how far ahead one driving the same way is looked at, less its half; negative: not at all (SupComBrakeBehind)
	float farLook = 0.0f, beside = 0.0f;   // the long look at one coming the other way: how far, and how far off its line beyond the two halves
};

// what a unit's look at the crossing ones ends in
struct CrossChoice {
	float cap = -1.0f;
	int yieldTo = -1, headOnTo = -1;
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
		used = 0;
		frozen = false;
		loose.count = 0;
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
		if (frozen && !loose.Full() && !Within(At(head[id]), m)) {
			for (int i = head[id]; i >= 0; i = next[i])
				loose.Add(i, m);
		}
		for (int i = head[id]; i >= 0; i = next[i])
			Put(i, m);
	}

	// from here Wide may run on all threads, until the first Set. Its lists hold as long as Holds() is true
	void Freeze()
	{
		frozen = true;
		loose.count = 0;
	}
	bool Holds() const { return frozen && Fresh() && !loose.Full(); }

	// The entries of a quad that Near (with exact) may find in this ground step for a look that starts out as l, in the order of the
	// quad's list: whatever unit has moved up to CROSS_SHIFT and turned up to CROSS_TURN since, the looking one among them. The bounds
	// are those of Meeting, each wider by what the shift and the turn can change in it. Reads only: for all threads at once
	template<class Found> void Wide(int quad, const CrossLook& l, const Found& found) const
	{
		constexpr float WIDER = 0.1f;
		constexpr float SHIFT = CROSS_SHIFT * 2.83f + 0.01f;   // two units, each sqrt 2 times the shift
		constexpr float TURN = CROSS_TURN * 1.42f + 0.001f;    // one line's end
		constexpr float COS = TURN * 2.0f + 0.002f;            // the cosine or the sine between two lines
		const float ahead = l.half * 10.0f;

		for (int n = first[quad]; n < first[quad + 1]; ++n) {
			const Block& b = blocks[n];
			int keep[BLOCK];
			for (int i = 0; i < BLOCK; ++i) {
				const float dx = b.x[i] - l.x;
				const float dz = b.z[i] - l.z;
				const float reach = l.reach + b.r[i] + SHIFT + WIDER;
				const float off = SHIFT * 1.01f + reach * TURN + WIDER;   // of any way or distance beside a line
				const float cos = l.dirX * b.dirX[i] + l.dirZ * b.dirZ[i];
				const float det = l.dirX * b.dirZ[i] - l.dirZ * b.dirX[i];
				const float mine = dx * b.dirZ[i] - dz * b.dirX[i];
				const float lat = dx * l.dirZ - dz * l.dirX;
				const float size = std::fabs(det);
				// where the lines may cross at all, |cos| < 0.78: size is over 0.6 and keeps its sign
				const float a = std::copysign(1.0f, det) * mine;
				const float theirs = std::copysign(1.0f, det) * lat;
				const float halves = l.half + b.half[i];
				const float need = halves + l.margin;
				const float along = dx * l.dirX + dz * l.dirZ;
				const float way = -(dx * b.dirX[i] + dz * b.dirZ[i]);
				const int crosses = int(cos > -0.71f - COS) & int(a > need * (size - COS) - off) & int(a < (need + l.look) * (size + COS) + off)
					& int(theirs > -need * (size + COS) - off);
				const int nearBy = int(along < ahead + off) & int(std::fabs(lat) < halves + off);
				const int coming = int(along < l.farLook + off) & int(std::fabs(mine) < l.beside + halves + off);
				const int headOn = int(cos < -0.69f + COS) & ((int(along > -off) & nearBy) | (int(way > -off) & coming));
				const int behind = int(cos > l.maxCos - 0.001f - COS) & int(along > -off) & int(along < l.behindLook + b.half[i] + off) & int(std::fabs(lat) < halves + off);
				keep[i] = int(dx * dx + dz * dz < reach * reach) & int(b.half[i] >= 0.0f) & ((int(cos < l.maxCos + 0.001f + COS) & (crosses | headOn)) | behind);
			}
			int any = 0;
			for (int i = 0; i < BLOCK; ++i)
				any |= keep[i];
			if (any == 0)
				continue;
			for (int i = 0; i < BLOCK; ++i) {
				if (keep[i] != 0)
					found(n * BLOCK + i);
			}
		}
	}

	// one unit as it will be, tested as the copies are
	struct Block {
		float x[BLOCK] = {}, z[BLOCK] = {}, r[BLOCK] = {}, dirX[BLOCK] = {}, dirZ[BLOCK] = {};
		float half[BLOCK] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
		Unit* unit[BLOCK] = {};
	};
	class One {
	public:
		bool Keeps(const CrossMover& m, const CrossLook& l)
		{
			b.x[0] = m.x;
			b.z[0] = m.z;
			b.r[0] = m.r;
			b.dirX[0] = m.dirX;
			b.dirZ[0] = m.dirZ;
			b.half[0] = m.half;
			int keep = 0;
			MeetingOf(b, 0, l, keep);
			return keep != 0;
		}
	private:
		Block b;
	};
	Unit* UnitAt(int at) const { return blocks[at / BLOCK].unit[at % BLOCK]; }
	int QuadOf(int at) const { return int(std::upper_bound(first.begin(), first.end(), at / BLOCK) - first.begin()) - 1; }
	std::pair<int, int> EntriesIn(int quad) const { return {first[quad] * BLOCK, first[quad + 1] * BLOCK}; }
	CrossMover MoverOf(int id) const { return At(head[id]); }
	template<class Found> void EntriesOf(int id, const Found& found) const
	{
		for (int i = head[id]; i >= 0; i = next[i])
			found(i);
	}
	// whether a unit that is now `is` is in the lists Wide makes from its copy `was`
	static bool Within(const CrossMover& was, const CrossMover& is)
	{
		if (is.half < 0.0f)
			return true;   // left out by every look
		return was.half == is.half && was.r == is.r && std::fabs(was.x - is.x) <= CROSS_SHIFT && std::fabs(was.z - is.z) <= CROSS_SHIFT
			&& std::fabs(was.dirX - is.dirX) <= CROSS_TURN && std::fabs(was.dirZ - is.dirZ) <= CROSS_TURN;
	}

	// found(unit) as Near finds them quad by quad, from a list made by Wide. l: the look now; inQuads(quad): whether the look reads that quad.
	// entries go up, as the quads of a look do
	template<class InQuads, class Found> void Again(const int* entries, int count, const CrossLook& l, const InQuads& inQuads, const Found& found) const
	{
		int j = 0;
		const auto looseUpTo = [&](int end) {
			for (; j < loose.count && loose.entry[j] < end; ++j) {
				const float dx = loose.x[j] - l.x, dz = loose.z[j] - l.z, reach = l.reach + loose.r[j];
				if (dx * dx + dz * dz < reach * reach && Keeps(loose.entry[j], l) && inQuads(QuadOf(loose.entry[j])))
					found(UnitAt(loose.entry[j]));
			}
		};
		for (int k = 0; k < count; ++k) {
			looseUpTo(entries[k]);
			// one that is loose too comes twice: found leaves out the second
			if (Keeps(entries[k], l))
				found(UnitAt(entries[k]));
		}
		looseUpTo(used);
	}
	int Loose() const { return loose.count; }

	// nothing but the units' own updates has changed a unit or a list since Begin
	bool Fresh() const { return outside == crowdOutside; }

	// found(unit) for each entry of the quad that the full test may keep, in the order of the quad's list
	template<class Found> void Near(int quad, const CrossLook& l, const Found& found) const
	{
		// the full test compares the way a to where the lines meet with need = half + its half + margin: need < a <= need + look.
		// a = along - lat * cos / sin, and |cos| <= maxCos (0.71) bounds the second part by 1.0083 |lat|. The head-on test wants
		// cos < -0.7, 0 < along < 10 half and |lat| < both halves. Every bound here is a little wider, for the rounding
		constexpr float WIDER = 0.05f;
		const float low = l.half + l.margin - WIDER;
		const float high = l.half + l.margin + l.look + WIDER;
		const float ahead = l.half * 10.0f + WIDER;
		const float lane = l.half + WIDER;
		const float cosine = l.maxCos + 0.001f;

		if (l.exact) {
			Meeting(quad, l, found);
			return;
		}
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
				const float off = std::fabs(dx * b.dirZ[i] - dz * b.dirX[i]);   // of its line
				const int nearBy = int(along < ahead) & int(lat < lane + b.half[i]);
				const float way = -(dx * b.dirX[i] + dz * b.dirZ[i]);   // along the other's line, as GiveWayAmong measures it: a turned one can have it behind
				const int coming = int(along < l.farLook) & int(off < l.beside + lane + b.half[i]);
				const int headOn = int(cos < -0.69f) & ((int(along > -WIDER) & nearBy) | (int(way > -WIDER) & coming));
				const int behind = int(cos > l.maxCos - 0.001f) & int(along > -WIDER) & int(along < l.behindLook + b.half[i]) & int(lat < lane + b.half[i]);
				keep[i] = int(dx * dx + dz * dz < reach * reach) & int(b.half[i] >= 0.0f) & ((int(cos < cosine) & (crosses | headOn)) | behind);
			}
			Pass(b, keep, found);
		}
	}

private:
	// the units that went further or turned more than a list made ahead allows for: every later look tests them itself
	struct LooseUnits {
		static constexpr int MOST = 64;   // DESIGN: more cost as much as the look they save
		int count = 0;
		int entry[MOST + 1] = {};   // going up
		float x[MOST + 1] = {}, z[MOST + 1] = {}, r[MOST + 1] = {};
		bool Full() const { return count > MOST; }
		void Add(int at, const CrossMover& m)
		{
			if (Full())
				return;
			int i = count++;
			for (; i > 0 && entry[i - 1] > at; --i) {
				entry[i] = entry[i - 1];
				x[i] = x[i - 1];
				z[i] = z[i - 1];
				r[i] = r[i - 1];
			}
			entry[i] = at;
			x[i] = m.x;
			z[i] = m.z;
			r[i] = m.r;
		}
	};
	CrossMover At(int at) const
	{
		const Block& b = blocks[at / BLOCK];
		const int i = at % BLOCK;
		return {b.x[i], b.z[i], b.r[i], b.dirX[i], b.dirZ[i], b.half[i]};
	}

	template<class Found> static void Pass(const Block& b, const int (&keep)[BLOCK], const Found& found)
	{
		int any = 0;
		for (int i = 0; i < BLOCK; ++i)
			any |= keep[i];
		if (any == 0)
			return;
		for (int i = 0; i < BLOCK; ++i) {
			if (keep[i] != 0)
				found(b.unit[i]);
		}
	}
	// Meeting's test of one entry
	bool Keeps(int at, const CrossLook& l) const
	{
		int keep = 0;
		MeetingOf(blocks[at / BLOCK], at % BLOCK, l, keep);
		return keep != 0;
	}
	// As Near, by the full test's own sums. det is the sine between the lines; a and b, the ways of this unit and the other to where they
	// meet, are left times |det|, so nothing is divided: need < a <= need + look and b > -need, with |cos| <= maxCos and cos >= -0.7.
	// The head-on test wants cos < -0.7, 0 < along < 10 half and |lat| < both halves. Each bound a little wider, for the rounding
	[[gnu::always_inline]] static inline void MeetingOf(const Block& b, int i, const CrossLook& l, int& keep)
	{
		constexpr float WIDER = 0.05f;
		const float ahead = l.half * 10.0f + WIDER;
		const float cosine = l.maxCos + 0.001f;
		const float dx = b.x[i] - l.x;
		const float dz = b.z[i] - l.z;
		const float reach = l.reach + b.r[i];
		const float cos = l.dirX * b.dirX[i] + l.dirZ * b.dirZ[i];
		const float det = l.dirX * b.dirZ[i] - l.dirZ * b.dirX[i];
		const float mine = dx * b.dirZ[i] - dz * b.dirX[i];
		const float lat = dx * l.dirZ - dz * l.dirX;
		const float size = std::fabs(det);
		const float a = std::copysign(1.0f, det) * mine;
		const float theirs = std::copysign(1.0f, det) * lat;
		const float need = (l.half + b.half[i] + l.margin) * size;
		const float along = dx * l.dirX + dz * l.dirZ;
		const int crosses = int(cos > -0.71f) & int(a > need - WIDER) & int(a < need + l.look * size + WIDER) & int(theirs > -need - WIDER);
		const int nearBy = int(along < ahead) & int(std::fabs(lat) < l.half + b.half[i] + WIDER);
		const float way = -(dx * b.dirX[i] + dz * b.dirZ[i]);   // along the other's line, as GiveWayAmong measures it: a turned one can have it behind
		const int coming = int(along < l.farLook) & int(std::fabs(mine) < l.beside + l.half + b.half[i] + WIDER);
		const int headOn = int(cos < -0.69f) & ((int(along > -WIDER) & nearBy) | (int(way > -WIDER) & coming));
		const int behind = int(cos > l.maxCos - 0.001f) & int(along > -WIDER) & int(along < l.behindLook + b.half[i]) & int(std::fabs(lat) < l.half + b.half[i] + WIDER);
		keep = int(dx * dx + dz * dz < reach * reach) & int(b.half[i] >= 0.0f) & ((int(cos < cosine) & (crosses | headOn)) | behind);
	}
	template<class Found> void Meeting(int quad, const CrossLook& l, const Found& found) const
	{
		for (int n = first[quad]; n < first[quad + 1]; ++n) {
			const Block& b = blocks[n];
			int keep[BLOCK];
			for (int i = 0; i < BLOCK; ++i)
				MeetingOf(b, i, l, keep[i]);
			Pass(b, keep, found);
		}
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
	int used = 0;
	uint32_t outside = 0;
	bool frozen = false;
	LooseUnits loose;
};

} // namespace KT1::Core::Move

#endif
