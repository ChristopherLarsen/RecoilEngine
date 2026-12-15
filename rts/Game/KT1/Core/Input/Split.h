/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Split commands and category selection (LuaUI/Widgets/hud_split.lua; owner design 2026-10-26). No engine include.

#pragma once

#include "../HudKit/UnitText.h"

#include <array>
#include <map>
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
	std::string faction = {};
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
	k.engineer = (d.builder || extra.canAssist) && !d.factory && !d.MobileFactory() && (d.canMove || d.canFly) && !d.CommandUnit();
	if (k.engineer) k.faction = HudKit::ClassOf(d).faction;
	return k;
}

struct Member {
	int id = 0;
	float x = 0, z = 0;
	Kind kind;
};
using Members = std::vector<Member>;

// REQ UI-194: count factions only among the highest-tier engineers. DESIGN: the lowest id breaks a tie
// between factions and identifies the engineer everyone outside that group assists.
struct AssistPlan { Units keep, assist; };
inline AssistPlan FilterEngineers(const Members& units) {
	std::optional<int> tier;
	std::map<std::string, size_t> counts;
	for (const auto& u: units) {
		if (!u.kind.engineer) continue;
		if (!tier || u.kind.tier > *tier) {
			tier = u.kind.tier;
			counts.clear();
		}
		if (u.kind.tier == *tier) ++counts[u.kind.faction];
	}
	if (!tier) return {};
	const auto top = [&](const Member& u) { return u.kind.engineer && u.kind.tier == *tier; };
	const Member* lead = nullptr;
	for (const auto& u: units) {
		if (!top(u)) continue;
		if (!lead || counts.at(u.kind.faction) > counts.at(lead->kind.faction)
			|| (counts.at(u.kind.faction) == counts.at(lead->kind.faction) && u.id < lead->id)) lead = &u;
	}
	AssistPlan plan;
	plan.keep.push_back(lead->id);
	for (const auto& u: units) {
		if (u.id == lead->id) continue;
		if (top(u) && u.kind.faction == lead->kind.faction) plan.keep.push_back(u.id);
		else plan.assist.push_back(u.id);
	}
	return plan;
}

// Mouse: two halves along the line from the group's centre to the pointer (the half nearest the pointer first); Groups: n equal
// groups along the longer side (leaf 17-197)
enum class Mode { Next, Long, Short, Tier, Layer, Two, Four, Mouse, Groups, Count };
inline constexpr std::array<const char*, static_cast<size_t>(Mode::Count)> MODES{"next", "long", "short", "tier", "layer", "two", "four", "mouse", "groups"};
struct Arg {
	float dx = 0, dz = 0;   // Mouse: where the pointer is from the group's centre
	int n = 2;              // Groups: how many parts
};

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
// the units in order of their position along (dx, dz), the largest first
inline Members AlongPointer(Members units, float dx, float dz) {
	std::sort(units.begin(), units.end(), [dx, dz](const Member& a, const Member& b) {
		const float va = a.x * dx + a.z * dz, vb = b.x * dx + b.z * dz;
		return va != vb ? va > vb : a.id < b.id;
	});
	return units;
}
// n parts of near-equal size from a sorted list; the first parts take the extra units
inline std::vector<Members> Chunks(const Members& sorted, int n) {
	std::vector<Members> out;
	const size_t count = sorted.size(), parts = static_cast<size_t>(std::max(n, 1));
	size_t at = 0;
	for (size_t i = 0; i < parts && at < count; ++i) {
		const size_t take = count / parts + (i < count % parts ? 1 : 0);
		if (take == 0) continue;
		out.emplace_back(sorted.begin() + static_cast<long>(at), sorted.begin() + static_cast<long>(at + take));
		at += take;
	}
	return out;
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

inline Parts PartsOf(Mode mode, const Members& units, const Arg& arg = {}) {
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
	if (mode == Mode::Mouse) {
		if (units.empty() || (arg.dx == 0.0f && arg.dz == 0.0f)) return out;   // no pointer direction: no split
		for (const auto& half: Chunks(AlongPointer(units, arg.dx, arg.dz), 2)) out.push_back(Ids(half));
		return out;
	}
	if (mode == Mode::Groups) {
		if (arg.n < 2) return out;
		Members sorted = units;
		std::sort(sorted.begin(), sorted.end(), [longX](const Member& a, const Member& b) {
			const float va = longX ? a.x : a.z, vb = longX ? b.x : b.z;
			return va != vb ? va < vb : a.id < b.id;
		});
		for (const auto& part: Chunks(sorted, arg.n)) out.push_back(Ids(part));
		return out;
	}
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
	std::optional<Units> Press(Mode mode, const Members& selection, const Arg& arg = {}) {
		if (selection.empty()) return std::nullopt;
		if (active && active->mode == mode && active->n == arg.n && SameUnits(SplitDetail::Ids(selection), active->parts[active->at])) active->at = (active->at + 1) % active->parts.size();
		else {
			auto parts = PartsOf(mode, selection, arg);
			if (parts.empty()) return std::nullopt;
			active = Cycle{mode, std::move(parts), 0, arg.n};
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
		int n = 2;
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
