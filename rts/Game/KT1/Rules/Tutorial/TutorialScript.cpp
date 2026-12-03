/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Tutorial: see TutorialScript.h.

#include "Game/KT1/Rules/Tutorial/TutorialScript.h"

#include <algorithm>

#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"

namespace KT1::TutorialRule {
namespace {
namespace CT = Core::Tutorial;
namespace MF = MatchFacts;
using Data::Node;

std::optional<float> Maybe(const Node* n, const char* key) {
	const Node* v = MF::At(n, key);
	return v != nullptr ? std::optional<float>(MF::Number(v, 0)) : std::nullopt;
}
int32_t Count(const Node& n, const char* key) { return static_cast<int32_t>(MF::Number(&n, key, 1)); }
template<class F> void Each(const Node& n, const char* key, F&& read) {
	if (const Node* list = MF::At(&n, key)) for (const Node& v : list->items) read(v);
}

CT::Step ReadStep(const Node& n) {
	CT::Step out;
	out.id = MF::Text(&n, "id");
	out.kind = MF::Text(&n, "kind");
	out.ring = MF::Text(&n, "ring");
	out.unit = MF::Text(&n, "unit");
	out.n = Count(n, "n");
	out.radius = Maybe(&n, "radius");
	out.metal = Maybe(MF::At(&n, "grant"), "metal");
	out.energy = Maybe(MF::At(&n, "grant"), "energy");
	Each(n, "events", [&](const Node& v) { out.events.push_back(v.text); });
	Each(n, "needs", [&](const Node& v) { out.needs.push_back({MF::Text(&v, "unit"), MF::Text(&v, "back"), Count(v, "n")}); });
	Each(n, "give_on_skip", [&](const Node& v) {
		out.gives.push_back({MF::Text(&v, "unit"), MF::Text(&v, "at") == "mex", Maybe(&v, "dx"), MF::Number(&v, "dz", 0), Count(v, "count")});
	});
	return out;
}
} // namespace

CT::Script ReadScript(const Node& table) {
	CT::Script out;
	Each(table, "steps", [&](const Node& n) { out.steps.push_back(ReadStep(n)); });
	if (const Node* v = MF::At(&table, "values")) {
		CT::Values& values = out.values;
		values.markerDist = MF::Number(v, "marker_dist", 0);
		values.targetDist = MF::Number(v, "target_dist", 0);
		values.mexMinDist = MF::Number(v, "mex_min_dist", 0);
		values.nearDist = MF::Number(v, "near_dist", 0);
		values.ringRadius = MF::Number(v, "ring_radius", 0);
		values.targetUnit = MF::Text(v, "target_unit");
		values.targetCount = static_cast<int32_t>(MF::Number(v, "target_count", 0));
		values.checkEvery = std::max(1, static_cast<int32_t>(MF::Number(v, "check_every", 1)));
	}
	out.mapX = static_cast<float>(mapDims.mapx * SQUARE_SIZE);
	out.mapZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
	out.fps = GAME_SPEED;
	return out;
}

} // namespace KT1::TutorialRule
