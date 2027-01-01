/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core OrderGeom: how strongly a builder's order line shows after an order was given, engine-free. Playtest 1290 bug 26 (owner
// 2026-12-31): full at the order, gone SECONDS later. A new order is a tag not in the unit's queue a frame ago, so going on to the
// next queued job shows no line, and neither does selecting a builder that has work.

#ifndef KT1_CORE_ORDERGEOM_ORDER_FADE_H
#define KT1_CORE_ORDERGEOM_ORDER_FADE_H

#include <algorithm>
#include <map>
#include <optional>
#include <vector>

namespace KT1 {
namespace Core {
namespace OrderGeom {

class OrderFade {
public:
	static constexpr float SECONDS = 0.25f;   // DESIGN (owner 2026-12-31)

	// a frame: Begin, Strength of each selected builder, End; a unit not asked about in a frame is forgotten
	void Begin() { for (auto& [unit, s]: units) s.asked = false; }
	float Strength(int unit, const std::vector<unsigned>& tags, float now) {
		const auto [it, fresh] = units.try_emplace(unit);
		State& s = it->second;
		s.asked = true;
		if (!fresh) for (const unsigned t: tags)
			if (std::find(s.tags.begin(), s.tags.end(), t) == s.tags.end()) { s.at = now; break; }
		s.tags = tags;
		return s.at ? std::clamp(1.0f - (now - *s.at) / SECONDS, 0.0f, 1.0f) : 0.0f;
	}
	void End() { std::erase_if(units, [](const auto& u) { return !u.second.asked; }); }

private:
	struct State { std::vector<unsigned> tags; std::optional<float> at; bool asked = true; };
	std::map<int, State> units;
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
