/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Split commands and category selection (LuaUI/Widgets/hud_split.lua; owner design 2026-10-26). No engine include.

#ifndef KT1_CORE_INPUT_SPLIT_H
#define KT1_CORE_INPUT_SPLIT_H

#include "../HudKit/UnitText.h"

#include <array>
#include <set>

namespace KT1::Core::Input {

using Units = std::vector<int>;
using Parts = std::vector<Units>;

enum class Layer { Land, Air, Naval };
// what the split and the category keys read of a definition; role empty: none
struct Kind {
	int def = 0;
	Layer layer = Layer::Land;
	std::string role;
	int tier = 1;
	bool engineer = false, immobile = false;
};
struct DefExtra { bool canAssist = false; };   // fields HudKit::Def has not

inline Kind KindOf(const HudKit::Def& d, const DefExtra& extra) {
	Kind k;
	k.def = d.id;
	k.role = d.Param("ui_role");
	k.immobile = d.immobile;
	const auto outline = d.Param("icon_outline");
	const bool naval = outline == "ship" || outline == "sub" || outline == "carrier" || (d.floats && d.minWaterDepth > 0.0f);
	k.layer = d.canFly ? Layer::Air : naval ? Layer::Naval : Layer::Land;
	std::optional<float> tier;
	for (const char* key: {"tier", "eco_tier", "techlevel"}) if (d.params.contains(key)) {
		tier = d.Number(key);
		break;
	}
	if (!tier) if (const auto code = d.Param("eco_code"); code.size() > 1 && code[0] == 'T' && code[1] >= '0' && code[1] <= '9') tier = static_cast<float>(code[1] - '0');
	if (!tier) tier = d.Number("icon_tier");
	k.tier = static_cast<int>(tier.value_or(1.0f));
	k.engineer = (d.builder || extra.canAssist) && !d.factory && (d.canMove || d.canFly) && !d.CommandUnit();
	return k;
}

struct Member {
	int id = 0;
	float x = 0, z = 0;
	Kind kind;
};
using Members = std::vector<Member>;

// PARITY: the engineer the rest of a selection assists (port 10-015): the highest tier. DESIGN: a tie goes to the lowest id.
inline std::optional<int> LeadEngineer(const Members& units) {
	const Member* best = nullptr;
	for (const auto& u: units) {
		if (!u.kind.engineer) continue;
		if (best == nullptr || u.kind.tier > best->kind.tier || (u.kind.tier == best->kind.tier && u.id < best->id)) best = &u;
	}
	return best == nullptr ? std::nullopt : std::optional<int>(best->id);
}

enum class Mode { Next, Long, Short, Tier, Layer, Two, Four, Count };
inline constexpr std::array<const char*, static_cast<size_t>(Mode::Count)> MODES{"next", "long", "short", "tier", "layer", "two", "four"};

namespace SplitDetail {

// the longer side of the group's spread is x (ties too)
inline bool LongIsX(const Members& units) {
	float x0 = INFINITY, x1 = -INFINITY, z0 = INFINITY, z1 = -INFINITY;
	for (const auto& u: units) {
		x0 = std::min(x0, u.x);
		x1 = std::max(x1, u.x);
		z0 = std::min(z0, u.z);
		z1 = std::max(z1, u.z);
	}
	return x1 - x0 >= z1 - z0;
}
inline std::array<Members, 2> Halves(Members units, bool alongX) {
	std::sort(units.begin(), units.end(), [alongX](const Member& a, const Member& b) {
		const float va = alongX ? a.x : a.z, vb = alongX ? b.x : b.z;
		return va != vb ? va < vb : a.id < b.id;
	});
	const auto middle = units.begin() + static_cast<long>((units.size() + 1) / 2);
	return {Members(units.begin(), middle), Members(middle, units.end())};
}
inline Units Ids(const Members& list) {
	Units out;
	for (const auto& u: list) out.push_back(u.id);
	return out;
}
// one part per key; a key the function leaves out takes no part
template<class KeyOf, class Before>
Parts Grouped(const Members& units, KeyOf keyOf, Before before) {
	std::vector<std::pair<int, Units>> by;
	for (const auto& u: units) {
		const std::optional<int> key = keyOf(u);
		if (!key) continue;
		auto found = std::find_if(by.begin(), by.end(), [&](const auto& g) { return g.first == *key; });
		if (found == by.end()) found = by.insert(by.end(), {*key, {}});
		found->second.push_back(u.id);
	}
	std::sort(by.begin(), by.end(), before);
	Parts out;
	for (auto& [key, ids]: by) {
		std::sort(ids.begin(), ids.end());
		out.push_back(std::move(ids));
	}
	return out;
}

} // namespace SplitDetail

inline Parts PartsOf(Mode mode, const Members& units) {
	using namespace SplitDetail;
	const auto byKey = [](const auto& a, const auto& b) { return a.first < b.first; };
	switch (mode) {
		case Mode::Next: return Grouped(units, [](const Member& u) { return std::optional<int>(u.kind.def); },
			[](const auto& a, const auto& b) { return a.second.size() != b.second.size() ? a.second.size() > b.second.size() : a.first < b.first; });
		case Mode::Tier: return Grouped(units, [](const Member& u) { return u.kind.engineer ? std::optional<int>(u.kind.tier) : std::nullopt; }, byKey);
		case Mode::Layer: return Grouped(units, [](const Member& u) { return std::optional<int>(static_cast<int>(u.kind.layer)); }, byKey);
		default: break;
	}
	const bool longX = LongIsX(units);
	Parts out;
	if (mode == Mode::Four) {
		for (const auto& half: Halves(units, longX)) for (const auto& quarter: Halves(half, !longX)) if (!quarter.empty()) out.push_back(Ids(quarter));
		return out;
	}
	for (const auto& half: Halves(units, mode == Mode::Short ? !longX : longX)) out.push_back(Ids(half));
	return out;
}

inline bool SameUnits(const Units& a, const Units& b) { return a.size() == b.size() && std::set<int>(a.begin(), a.end()) == std::set<int>(b.begin(), b.end()); }

// the part pressed for: the same split again while its part is selected steps on; nothing: no part
class Splitter {
public:
	std::optional<Units> Press(Mode mode, const Members& selection) {
		if (selection.empty()) return std::nullopt;
		if (active && active->mode == mode && SameUnits(SplitDetail::Ids(selection), active->parts[active->at])) active->at = (active->at + 1) % active->parts.size();
		else {
			auto parts = PartsOf(mode, selection);
			if (parts.empty()) return std::nullopt;
			active = Cycle{mode, std::move(parts), 0};
		}
		return active->parts[active->at];
	}
	void Selected(const Units& selection) {
		if (active && !SameUnits(selection, active->parts[active->at])) active.reset();
	}

private:
	struct Cycle {
		Mode mode;
		Parts parts;
		size_t at = 0;
	};
	std::optional<Cycle> active;
};

enum class Category { Role, Tier, Engineers, Type };
inline bool Matches(Category c, const Kind* ref, const Kind& k) {
	if (c == Category::Engineers) return k.engineer;
	if (ref == nullptr) return false;
	if (c == Category::Role) return !ref->role.empty() && ref->role == k.role && ref->layer == k.layer;
	if (c == Category::Tier) return ref->tier == k.tier && ref->immobile == k.immobile;
	return ref->def == k.def;
}

} // namespace KT1::Core::Input

#endif
