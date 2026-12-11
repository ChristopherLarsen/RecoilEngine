/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Quick-select keys: by domain, on screen, extractors, radars (port 17-148, 153, 154, 155). No engine include.

#ifndef KT1_CORE_INPUT_PICK_H
#define KT1_CORE_INPUT_PICK_H

#include "Split.h"

namespace KT1::Core::Input {

enum class Pick {
	All, Land, Air, Naval, NavalSonar, NavalNoSonar, AirNoTransport, Transports,
	Engineers, IdleEngineers, BuildingEngineers, Factories, Consumers,
	Extractors, IdleExtractors, UpgradingExtractors, Radars, Count
};
inline constexpr std::array<const char*, static_cast<size_t>(Pick::Count)> PICKS{
	"all", "land", "air", "naval", "naval_sonar", "naval_nosonar", "air_notransport", "transports",
	"engineers", "idle_engineers", "building_engineers", "factories", "consumers",
	"extractors", "idle_extractors", "upgrading_extractors", "radars"};

// what the keys read of one unit
struct PickFacts {
	Kind kind;
	bool factory = false, command = false, transport = false, sonar = false, radar = false, extractor = false;
	bool idle = false, working = false, upgrading = false, spending = false;
};

// DESIGN: the land, air and naval keys pick the army: mobile units without engineers and the command unit
inline bool Picked(Pick p, const PickFacts& u) {
	const bool army = !u.kind.immobile && !u.kind.engineer && !u.command;
	const bool air = army && u.kind.layer == Layer::Air, naval = army && u.kind.layer == Layer::Naval;
	switch (p) {
		case Pick::All: return true;
		case Pick::Land: return army && u.kind.layer == Layer::Land;
		case Pick::Air: return air;
		case Pick::Naval: return naval;
		case Pick::NavalSonar: return naval && u.sonar;
		case Pick::NavalNoSonar: return naval && !u.sonar;
		case Pick::AirNoTransport: return air && !u.transport;
		case Pick::Transports: return air && u.transport;
		case Pick::Engineers: return u.kind.engineer;
		case Pick::IdleEngineers: return u.kind.engineer && u.idle;
		case Pick::BuildingEngineers: return u.kind.engineer && u.working;
		case Pick::Factories: return u.factory;
		case Pick::Consumers: return u.spending;
		case Pick::Extractors: return u.extractor;
		case Pick::IdleExtractors: return u.extractor && !u.upgrading;
		case Pick::UpgradingExtractors: return u.extractor && u.upgrading;
		case Pick::Radars: return u.radar && u.kind.immobile;
		default: return false;
	}
}

// the idle extractor of the lowest tier, the nearest of those to the point
inline std::optional<int> NextExtractor(const std::vector<std::pair<Member, PickFacts>>& units, float x, float z) {
	const Member* best = nullptr;
	float bestAway = 0;
	for (const auto& [u, facts]: units) {
		if (!Picked(Pick::IdleExtractors, facts)) continue;
		const float away = (u.x - x) * (u.x - x) + (u.z - z) * (u.z - z);
		if (best == nullptr || u.kind.tier < best->kind.tier || (u.kind.tier == best->kind.tier && away < bestAway)) {
			best = &u;
			bestAway = away;
		}
	}
	return best == nullptr ? std::nullopt : std::optional<int>(best->id);
}

} // namespace KT1::Core::Input

#endif
