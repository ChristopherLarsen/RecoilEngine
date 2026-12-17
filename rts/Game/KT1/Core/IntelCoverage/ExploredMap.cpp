/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: explored memory (ExploredMap.h). Standard library only.

#include "ExploredMap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace KT1::Core::IntelCoverage {

namespace {
constexpr uint32_t MOST_ARMIES = 256;                    // DESIGN: above any army count
constexpr uint32_t MOST_CELLS = 1u << 24;                // DESIGN: 4096 x 4096 cells
}

void ExploredMap::Reset(float mapX, float mapZ, float cellElmos) {
	cell = cellElmos > 0.0f ? cellElmos : 32.0f;   // DESIGN: 32 elmos when the data names none
	cols = std::max(1, static_cast<int32_t>(std::ceil(mapX / cell)));
	rows = std::max(1, static_cast<int32_t>(std::ceil(mapZ / cell)));
	bits.clear();
}

int32_t ExploredMap::CellOf(float v, int32_t n) const {
	const int32_t c = static_cast<int32_t>(std::floor(v / cell));
	return std::clamp(c, 0, n - 1);
}

std::vector<uint8_t>& ExploredMap::Of(int32_t army) {
	std::vector<uint8_t>& v = bits[army];
	if (v.empty()) v.assign((static_cast<size_t>(cols) * rows + 7) / 8, 0);
	return v;
}

int32_t ExploredMap::Mark(int32_t army, float x, float z, float r, bool skipKnown) {
	if (!Ready() || army < 0 || !(r > 0.0f)) return 0;
	std::vector<uint8_t>& v = Of(army);
	int32_t fresh = 0;
	const auto set = [&](int32_t cx, int32_t cz) {
		const size_t i = static_cast<size_t>(cz) * cols + cx;
		const uint8_t m = static_cast<uint8_t>(1u << (i & 7));
		if (!(v[i >> 3] & m)) { v[i >> 3] |= m; ++fresh; }
	};
	set(CellOf(x, cols), CellOf(z, rows));   // the cell under the unit is always seen
	const int32_t x0 = CellOf(x - r, cols), x1 = CellOf(x + r, cols), z0 = CellOf(z - r, rows), z1 = CellOf(z + r, rows);
	const float r2 = r * r;
	// On a repeat visit only clear bits can contribute. Walk one byte at
	// a time, including partial bytes at both ends of unaligned rows.
	if (skipKnown) {
		for (int32_t cz = z0; cz <= z1; ++cz) {
			const size_t row = static_cast<size_t>(cz) * cols;
			const size_t last = row + x1;
			const float dz = (static_cast<float>(cz) + 0.5f) * cell - z;
			for (size_t b = (row + x0) >> 3; b <= (last >> 3); ++b) {
				unsigned todo = v[b] ^ 255u;
				if (!todo) continue;
				if (b == ((row + x0) >> 3)) todo &= 255u << ((row + x0) & 7);
				if (b == (last >> 3)) todo &= 255u >> (7 - (last & 7));
				while (todo) {
					const int32_t cx = static_cast<int32_t>((b << 3) + std::countr_zero(todo) - row);
					const float dx = (static_cast<float>(cx) + 0.5f) * cell - x;
					if (dx * dx + dz * dz < r2) set(cx, cz);
					todo &= todo - 1;
				}
			}
		}
		return fresh;
	}
	for (int32_t cz = z0; cz <= z1; ++cz) {
		const float dz = (static_cast<float>(cz) + 0.5f) * cell - z;
		for (int32_t cx = x0; cx <= x1; ++cx) {
			const float dx = (static_cast<float>(cx) + 0.5f) * cell - x;
			if (dx * dx + dz * dz < r2) set(cx, cz);   // strict edge as in the live vision cell index
		}
	}
	return fresh;
}

bool ExploredMap::Explored(int32_t army, int32_t cx, int32_t cz) const {
	if (!Ready() || cx < 0 || cz < 0 || cx >= cols || cz >= rows) return false;
	const auto it = bits.find(army);
	if (it == bits.end()) return false;
	const size_t i = static_cast<size_t>(cz) * cols + cx;
	return (it->second[i >> 3] >> (i & 7)) & 1;
}

bool ExploredMap::ExploredAt(int32_t army, float x, float z) const {
	return Ready() && Explored(army, CellOf(x, cols), CellOf(z, rows));
}

bool ExploredMap::ExploredBy(std::span<const int32_t> armies, float x, float z) const {
	for (const int32_t a : armies) if (ExploredAt(a, x, z)) return true;
	return false;
}

int32_t ExploredMap::Count(int32_t army) const {
	const auto it = bits.find(army);
	if (it == bits.end()) return 0;
	int32_t n = 0;
	for (const uint8_t b : it->second) n += std::popcount(static_cast<unsigned>(b));
	return n;
}

void ExploredMap::Save(Registry::Writer& w) const {
	w.F32(cell); w.I32(cols); w.I32(rows);
	uint32_t n = 0;
	for (const auto& p : bits) n += Count(p.first) > 0 ? 1 : 0;
	w.U32(n);
	for (const auto& [a, v] : bits) {
		if (Count(a) == 0) continue;
		w.I32(a);
		w.U32(static_cast<uint32_t>(v.size()));
		for (const uint8_t b : v) w.U8(b);
	}
}

bool ExploredMap::Load(Registry::Reader& r) {
	const float c = r.F32();
	const int32_t cl = r.I32(), rw = r.I32();
	const uint32_t n = r.U32();
	if (!r.Ok() || cl < 0 || rw < 0 || (cl == 0) != (rw == 0) || n > MOST_ARMIES
		|| (cl == 0 && n != 0) || !std::isfinite(c) || (cl > 0 && !(c > 0.0f))) return false;
	if (static_cast<uint64_t>(cl) * static_cast<uint64_t>(rw) > MOST_CELLS) return false;
	const size_t bytes = (static_cast<size_t>(cl) * rw + 7) / 8;
	std::map<int32_t, std::vector<uint8_t>> got;
	for (uint32_t k = 0; k < n; ++k) {
		const int32_t a = r.I32();
		const uint32_t len = r.U32();
		if (!r.Ok() || len != bytes || a < 0 || !got.try_emplace(a).second) return false;
		std::vector<uint8_t>& v = got[a];
		v.resize(bytes);
		for (uint8_t& b : v) b = r.U8();
		if (!r.Ok()) return false;
	}
	cell = c; cols = cl; rows = rw;
	bits = std::move(got);
	return true;
}

} // namespace KT1::Core::IntelCoverage
