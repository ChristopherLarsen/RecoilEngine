/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: explored memory (12-062, INT-006 v4). Per army, the map cells it has ever seen stay marked explored after vision
// leaves. The user side decides what to show at a cell by "explored or in current vision", merged over the viewer's allies.
// One bit per cell per army; marking is idempotent and only ever sets bits, so the order of marks never changes the result.
// No engine include.

#ifndef KT1_CORE_INTELCOVERAGE_EXPLORED_MAP_H
#define KT1_CORE_INTELCOVERAGE_EXPLORED_MAP_H

#include <cstdint>
#include <map>
#include <span>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::IntelCoverage {

constexpr uint32_t EXPLORED_SAVE_VERSION = 1;   // DESIGN: bump when what ExploredMap::Save writes changes

class ExploredMap {
public:
	// the map's size in elmos and the cell's side in elmos (data key; DESIGN default 32, a multiple of the engine's 8-elmo square)
	void Reset(float mapX, float mapZ, float cellElmos);
	bool Ready() const { return cols > 0; }
	int32_t Cols() const { return cols; }
	int32_t Rows() const { return rows; }

	// a circle of vision at (x, z) with radius r elmos: every cell whose centre lies inside becomes explored for the army
	// (a circle smaller than half a cell still marks the cell its centre is in). Returns the cells newly marked.
	int32_t Mark(int32_t army, float x, float z, float r, bool skipKnown = false);
	bool Explored(int32_t army, int32_t cx, int32_t cz) const;
	bool ExploredAt(int32_t army, float x, float z) const;
	// the user side: the viewer's army and its allies merged (explored by any of them)
	bool ExploredBy(std::span<const int32_t> armies, float x, float z) const;
	// what to draw at a point: 2 in current vision, 1 explored only, 0 never seen. inVision is the caller's own current test.
	static uint8_t Show(bool inVision, bool explored) { return inVision ? 2 : explored ? 1 : 0; }
	int32_t Count(int32_t army) const;           // explored cells of an army
	void Forget(int32_t army) { bits.erase(army); }   // the army is gone

	// the armies in ascending order, each its cells as a run list: the same state gives the same bytes
	void Save(Registry::Writer& w) const;
	bool Load(Registry::Reader& r);              // false, and the map left as it was, for a chunk that is cut short or wrong

private:
	int32_t CellOf(float v, int32_t n) const;
	std::vector<uint8_t>& Of(int32_t army);
	float cell = 0.0f;
	int32_t cols = 0, rows = 0;
	std::map<int32_t, std::vector<uint8_t>> bits;   // by army: one byte per 8 cells, row major
};

} // namespace KT1::Core::IntelCoverage

#endif
