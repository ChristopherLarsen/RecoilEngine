/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: build reasons (Reasons.h).

#include "Reasons.h"

#include <algorithm>

namespace KT1::Core::EconomyRules::Reasons {

Reason Pick(bool restricted, const std::optional<float>& need, bool capped) {
	if (restricted) return Reason::Restricted;
	if (need) return Reason::Tier;
	if (capped) return Reason::Cap;
	return Reason::None;
}

void Reasons::Reset(Settings now) {
	settings = std::move(now);
	slots.assign(static_cast<size_t>(std::max(settings.period, 0)), {});
	slotAt.clear();
	units.clear();
	caps.clear();
}

void Reasons::Created(UnitId unit, bool hasOptions) {
	if (!hasOptions || unit < 0 || slots.empty() || slotAt.count(unit) != 0) return;
	std::vector<UnitId>& list = slots[unit % settings.period];
	list.push_back(unit);
	slotAt[unit] = list.size() - 1;
}

void Reasons::Destroyed(UnitId unit) {
	units.erase(unit);
	const auto it = slotAt.find(unit);
	if (it == slotAt.end()) return;
	const size_t at = it->second;
	std::vector<UnitId>& list = slots[unit % settings.period];
	const UnitId last = list.back();
	list[at] = last;
	slotAt[last] = at;
	list.pop_back();
	slotAt.erase(unit);
}

void Reasons::Caps(const std::vector<bool>& atCap) { caps = atCap; }

Capped Reasons::CapOf(int team) const {
	if (team < 0 || static_cast<size_t>(team) >= caps.size()) return Capped::Unknown;
	return caps[team] ? Capped::Yes : Capped::No;
}

void Reasons::Pass(int frame, const std::string& restricted, World& world) {
	if (slots.empty()) return;
	const std::vector<UnitId>& list = slots[frame % settings.period];
	for (size_t i = 0; i < list.size(); ++i) Look(frame, list[i], restricted, world);
}

// a builder whose inputs are those of its last look is skipped, except once in `refresh` steps
void Reasons::Look(int frame, UnitId unit, const std::string& restricted, World& world) {
	int def = NONE;
	int team = NONE;
	if (!world.Builder(unit, def, team)) return;
	const std::optional<float> need = world.Needed(unit);
	const Signature now{need, CapOf(team), restricted};
	Unit& state = units[unit];
	const bool same = state.last && *state.last == now && frame % settings.refresh >= settings.period;
	state.last = now;
	if (same) return;
	world.Looked(unit, def, team, need);
	Redo(unit, def, need, now.capped == Capped::Yes, state, world);
}

void Reasons::Redo(UnitId unit, int def, const std::optional<float>& limits, bool capped, Unit& state, World& world) {
	for (const int option : world.Options(def)) {
		const int index = world.Find(unit, option);
		if (index == NONE) continue;
		const std::optional<float> need = limits ? world.NeededFor(unit, option) : std::nullopt;
		const Reason reason = Pick(world.Restricted(option), need, capped);
		const auto was = state.shown.find(option);
		if (reason == (was == state.shown.end() ? Reason::None : was->second)) continue;
		auto own = state.original.find(option);
		if (own == state.original.end())
			own = state.original.emplace(option, world.Tooltip(unit, index, option)).first;
		std::string tooltip = own->second;
		if (reason == Reason::Restricted) tooltip = settings.textRestricted;
		else if (reason == Reason::Cap) tooltip = settings.textCap;
		else if (reason == Reason::Tier) {
			const auto text = settings.textTier.find(*need);
			if (text != settings.textTier.end()) tooltip = text->second;
		}
		world.Edit(unit, index, option, reason, tooltip);
		state.shown[option] = reason;
	}
}

} // namespace KT1::Core::EconomyRules::Reasons
