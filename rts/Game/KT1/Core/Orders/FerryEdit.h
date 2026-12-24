/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: a player drags or deletes a point of a ferry route (MO11). No engine include.
//
// PARITY:faf-re (read for reference) ui/UiRuntimeTypes.cpp:21189-21200, 21696-21763: every point of the route is a node of the
// command graph, the beacon too. The order is shared, so all its transports follow. A trip under way is bound to the points' own
// orders (CUnitFerryTask.cpp:736-738, 849-850; CUnitUnloadUnits.cpp:284): a point still ahead moves at once, an unload that has
// begun and the flight back do not. A deleted point ends no leg. A rider keeps the place it read when it set out
// (CUnitWaitForFerryTask.cpp:209-228).

#ifndef KT1_CORE_ORDERS_FERRY_EDIT_H
#define KT1_CORE_ORDERS_FERRY_EDIT_H

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "Game/KT1/Core/Orders/OrdersState.h"

namespace KT1::Core::Orders {

constexpr size_t FERRY_POINT = 3;   // DESIGN (engine fact): x, y, z

struct FerryPointEdit {
	int32_t place = 0;              // 0: the beacon; from 1: the points it flies to, the last one the route's end
	bool remove = false;
	std::array<float, FERRY_POINT> to{};
};

// the points after the beacon, the end last
inline std::vector<float> FerryPoints(const FerryRoute& r) {
	std::vector<float> points = r.via;
	points.insert(points.end(), {r.ex, r.ey, r.ez});
	return points;
}
// points: not empty
inline void SetFerryPoints(FerryRoute& r, std::span<const float> points) {
	const auto end = points.last(FERRY_POINT);
	r.ex = end[0];
	r.ey = end[1];
	r.ez = end[2];
	r.via.assign(points.begin(), points.end() - FERRY_POINT);
}

// the points after the beacon with the edit of one of them (place 1 or more) done; nullopt: no such point
inline std::optional<std::vector<float>> EditedFerryPoints(const FerryRoute& r, const FerryPointEdit& e) {
	std::vector<float> points = FerryPoints(r);
	if (e.place < 1 || static_cast<size_t>(e.place) > points.size() / FERRY_POINT) return std::nullopt;
	const auto at = points.begin() + static_cast<std::ptrdiff_t>((e.place - 1) * FERRY_POINT);
	if (e.remove) points.erase(at, at + FERRY_POINT);
	else std::copy(e.to.begin(), e.to.end(), at);
	return points;
}

// A trip under way: queued: the points it still flies to, the drop last; route: the route's points before the edit. The points to
// fly now; nullopt: its orders stay. The leg it is on goes on when its point is deleted.
inline std::optional<std::vector<float>> EditedFerryTrip(std::span<const float> queued, std::span<const float> route, const FerryPointEdit& e) {
	const size_t left = queued.size() / FERRY_POINT, all = route.size() / FERRY_POINT;
	const auto same = [&](size_t q, size_t r) {
		return queued[q * FERRY_POINT] == route[r * FERRY_POINT] && queued[q * FERRY_POINT + 2] == route[r * FERRY_POINT + 2];
	};
	if (e.place < 1 || left == 0) return std::nullopt;
	// which point of the route each queued one is: the run of them nearest the end. A deleted point it still flies to is no longer
	// in the route, so without a match the first is left out
	for (size_t skip = 0; skip < std::min<size_t>(left, 2); ++skip) {   // DESIGN: only the leg it is on can be a deleted point
		const size_t run = left - skip;
		if (run > all) continue;
		for (size_t from = all - run + 1; from-- > 0;) {
			bool match = true;
			for (size_t i = 0; i < run && match; ++i) match = same(skip + i, from + i);
			if (!match) continue;
			const size_t point = static_cast<size_t>(e.place - 1);
			if (point < from || point >= from + run) return std::nullopt;   // flown already, or not in this trip
			const size_t at = skip + point - from;
			std::vector<float> out(queued.begin(), queued.begin() + static_cast<std::ptrdiff_t>(left * FERRY_POINT));
			const auto it = out.begin() + static_cast<std::ptrdiff_t>(at * FERRY_POINT);
			if (!e.remove) std::copy(e.to.begin(), e.to.end(), it);
			else if (at == 0) return std::nullopt;
			else out.erase(it, it + FERRY_POINT);
			return out;
		}
	}
	return std::nullopt;
}

// Has the unload begun: a unit of the trip is down, or the transport is at the drop
inline bool FerryUnloadBegun(const FerryRoute& r, size_t carried, float dx, float dz, float near) {
	return carried < r.trip.size() || dx * dx + dz * dz <= near * near;
}

// ---- the riders' places ----------------------------------------------------------------------------------------------

inline const FerrySpot* FerrySpotOf(const State& s, UnitId unit, UnitId marker) {
	const auto it = std::find_if(s.ferrySpots.begin(), s.ferrySpots.end(), [&](const FerrySpot& k) { return k.unit == unit && k.marker == marker; });
	return it != s.ferrySpots.end() ? &*it : nullptr;
}
// the beacon leaves (x, y, z): the riders on their way to it, or waiting there, keep the place they set out for
inline void KeepFerrySpots(State& s, UnitId marker, std::span<const UnitId> riders, float x, float y, float z) {
	for (const UnitId u : riders) if (FerrySpotOf(s, u, marker) == nullptr) s.ferrySpots.push_back({u, marker, x, y, z});
}
// the unit is ordered to the beacon anew, or is no rider any more
inline void DropFerrySpot(State& s, UnitId unit) {
	std::erase_if(s.ferrySpots, [unit](const FerrySpot& k) { return k.unit == unit; });
}

} // namespace KT1::Core::Orders

#endif
