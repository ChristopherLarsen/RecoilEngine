/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

// One builder's build work in execution order, shared by the info card's job line (first-minute item 1)
// and the build-site lines (item 2). The engine keeps a build order at the queue front while it is
// being built, so the job under construction is counted once: as "building", never also as "waiting".

#include <cmath>
#include <optional>
#include <vector>

namespace KT1::Core::HudBuild {

struct QueuedBuild { int def = 0; float x = 0, z = 0; };      // a build order (def = -order id), elmos
struct Construction { int def = 0; float x = 0, z = 0; };     // what the builder is building now

enum class TargetState { Current, Next, Waiting };
struct BuildTarget { int def = 0; float x = 0, z = 0; TargetState state = TargetState::Waiting; };

struct BuilderQueue {
	std::vector<BuildTarget> targets;      // execution order; the first is the primary target
	int building = 0, waiting = 0;
	int Total() const { return building + waiting; }
	const BuildTarget* Primary() const { return targets.empty() ? nullptr : &targets.front(); }
};

constexpr float SAME_SITE = 64.0f;        // DESIGN: elmos between an order and the unit raised from it

inline bool SameSite(const QueuedBuild& o, const Construction& c) {
	return o.def == c.def && std::fabs(o.x - c.x) <= SAME_SITE && std::fabs(o.z - c.z) <= SAME_SITE;
}

inline BuilderQueue OrderBuilds(const std::vector<QueuedBuild>& orders, const std::optional<Construction>& now) {
	BuilderQueue out;
	size_t from = 0;
	if (now) {
		out.targets.push_back({now->def, now->x, now->z, TargetState::Current});
		out.building = 1;
		if (!orders.empty() && SameSite(orders.front(), *now)) from = 1;   // the front order is the job itself
	}
	for (size_t i = from; i < orders.size(); ++i) {
		const auto state = out.targets.empty() ? TargetState::Next : TargetState::Waiting;
		out.targets.push_back({orders[i].def, orders[i].x, orders[i].z, state});
	}
	out.waiting = static_cast<int>(out.targets.size()) - out.building;
	return out;
}

} // namespace KT1::Core::HudBuild
