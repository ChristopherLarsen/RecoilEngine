/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: transport room (CargoRoom.h), as spc_cargo.lua has it. Float maths in the Lua's order.

#include "Game/KT1/Core/Cargo/CargoRoom.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace KT1::Core::Cargo {

namespace {
constexpr float EPS = 1e-6f;   // DESIGN (the Lua's EPS): room counters are fractions (carry_use 0.25 ...)
constexpr int32_t SMALL = 0;
}

Room Used(const Transport& t, const RoomModel& m) {
	Room u{};
	for (const int32_t a : t.aboard) {
		const int32_t z = (a >= 0 && a < CLASSES) ? a : SMALL;   // Lua: alloc[c] = sizeOf[cDef] or "small"
		for (int32_t k = 0; k < CLASSES; ++k) u[k] = u[k] + m.use[z][k];
	}
	return u;
}

int32_t Place(const Transport& t, int32_t size, const Room& extra, const RoomModel& m) {
	if (size < 0 || size >= CLASSES) return NO_SIZE;
	const Room u = Used(t, m);
	const Room& need = m.need[size];
	for (int32_t k = 0; k < CLASSES; ++k) {
		// Lua: need[k] > 0 and sl[k] - u[k] - (extra and extra[k] or 0) >= need[k] - EPS
		if (need[k] > 0 && t.slots[k] - u[k] - extra[k] >= need[k] - EPS) return size;
	}
	return NO_SIZE;
}

bool TakePlace(Transport& t, int32_t size, const RoomModel& m)
{
	if (t.hasSlots ? Place(t, size, Room{}, m) == NO_SIZE : static_cast<int32_t>(t.aboard.size()) >= t.capacity)
		return false;
	t.aboard.push_back(size);
	return true;
}

void SelectLoad(const Transport& t, std::span<const int32_t> sizes, const RoomModel& m, std::vector<int32_t>& taken,
	std::vector<int32_t>& left) {
	taken.clear();
	left.clear();
	const int32_t n = static_cast<int32_t>(sizes.size());
	if (!t.hasSlots) {
		// Lua: room = math.max(0, (transportCapacity or 1) - #aboard)
		const int32_t room = std::max<int32_t>(0, t.capacity - static_cast<int32_t>(t.aboard.size()));
		for (int32_t i = 0; i < n; ++i) (static_cast<int32_t>(taken.size()) < room ? taken : left).push_back(i);
		return;
	}
	Room extra{};
	for (int32_t i = 0; i < n; ++i) {
		const int32_t p = Place(t, sizes[i], extra, m);
		if (p != NO_SIZE) {
			for (int32_t k = 0; k < CLASSES; ++k) extra[k] = extra[k] + m.use[p][k];
			taken.push_back(i);
		} else {
			left.push_back(i);
		}
	}
}

std::vector<int32_t> LoadOrder(std::span<const int32_t> sizes, std::span<const float> dist2) {
	std::vector<int32_t> order(sizes.size());
	for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int32_t>(i);
	std::stable_sort(order.begin(), order.end(), [&](int32_t a, int32_t b) {
		return sizes[a] != sizes[b] ? sizes[a] > sizes[b] : dist2[a] < dist2[b];
	});
	return order;
}

bool Reserve(const Transport& t, std::span<const int32_t> pending, int32_t size, const RoomModel& m) {
	std::vector<int32_t> sizes(pending.begin(), pending.end()), taken, left;
	sizes.push_back(size);
	SelectLoad(t, sizes, m, taken, left);
	return std::find(taken.begin(), taken.end(), static_cast<int32_t>(sizes.size()) - 1) != taken.end();
}

bool Full(const Transport& t, const RoomModel& m) {
	if (!t.hasSlots) return static_cast<int32_t>(t.aboard.size()) >= t.capacity;
	const Room u = Used(t, m);
	for (int32_t z = 0; z < CLASSES; ++z) {
		for (int32_t k = 0; k < CLASSES; ++k) {
			if (m.need[z][k] > 0 && t.slots[k] - u[k] >= m.need[z][k] - EPS) return false;
		}
	}
	return true;
}

std::vector<int32_t> SpreadLoad(std::span<const Transport> ts, std::span<const LoadUnit> units, const RoomModel& m) {
	const int32_t nt = static_cast<int32_t>(ts.size()), nu = static_cast<int32_t>(units.size());
	std::vector<int32_t> out(static_cast<size_t>(nu), -1);
	std::vector<int32_t> tOrder(static_cast<size_t>(nt)), uOrder(static_cast<size_t>(nu));
	for (int32_t i = 0; i < nt; ++i) tOrder[i] = i;
	for (int32_t i = 0; i < nu; ++i) uOrder[i] = i;
	// the small room a transport offers: its small slots, or its engine capacity when it has none
	const auto smallRoom = [&](int32_t i) { return ts[i].hasSlots ? ts[i].slots[SMALL] : static_cast<float>(ts[i].capacity); };
	std::stable_sort(tOrder.begin(), tOrder.end(), [&](int32_t a, int32_t b) { return smallRoom(a) > smallRoom(b); });
	std::stable_sort(uOrder.begin(), uOrder.end(), [&](int32_t a, int32_t b) { return units[a].dist2 < units[b].dist2; });
	for (const int32_t ti : tOrder) {
		Transport t = ts[ti];                  // a copy: the units placed so far count as aboard
		for (int32_t z = CLASSES - 1; z >= 0; --z) {
			for (const int32_t ui : uOrder) {
				if (out[ui] >= 0 || units[ui].size != z) continue;
				if (units[ui].command && !t.carriesCommand) continue;
				if (!TakePlace(t, z, m)) continue;
				out[ui] = ti;
			}
		}
	}
	return out;
}

std::vector<int32_t> CallTransports(std::span<const Candidate> cands, float x, float z, float radius) {
	std::vector<int32_t> out;
	for (const Candidate& c : cands) if (c.selected) out.push_back(c.id);
	if (!out.empty()) return out;
	std::vector<std::pair<float, int32_t>> near;
	for (const Candidate& c : cands) {
		const float dx = c.x - x, dz = c.z - z, d2 = dx * dx + dz * dz;
		if (c.idle && d2 <= radius * radius) near.emplace_back(d2, c.id);
	}
	std::stable_sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
	for (const auto& n : near) out.push_back(n.second);
	return out;
}

std::optional<int32_t> UnloadTarget(std::span<const int32_t> aboard, std::optional<int32_t> named)
{
	if (aboard.empty()) return std::nullopt;
	if (!named) return aboard.back();
	if (std::find(aboard.begin(), aboard.end(), *named) == aboard.end()) return std::nullopt;
	return named;
}

std::vector<Cell> UnloadSpots(int32_t rings) {
	std::vector<Cell> out{Cell{}};
	for (int32_t k = 1; k <= rings; ++k) {
		std::vector<Cell> ring;
		for (int32_t z = -k; z <= k; ++z)
			for (int32_t x = -k; x <= k; ++x)
				if (std::max(std::abs(x), std::abs(z)) == k) ring.push_back(Cell{x, z});
		std::stable_sort(ring.begin(), ring.end(), [](const Cell& a, const Cell& b) { return a.x * a.x + a.z * a.z < b.x * b.x + b.z * b.z; });
		out.insert(out.end(), ring.begin(), ring.end());
	}
	return out;
}

} // namespace KT1::Core::Cargo
