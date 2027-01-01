/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: AbilitiesState.h, as spc_abilities.lua and unit_cmd_upgrades.lua have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Abilities/AbilitiesState.h"

#include <algorithm>
#include <utility>

namespace KT1::Core::Abilities {

const Def& State::Of(int32_t def) const {
	static const Def& NONE = *new Def();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

const Upgrade* State::Find(const Upgraded& u, int32_t name) const {
	if (u.set < 0 || static_cast<size_t>(u.set) >= sets.size()) return nullptr;
	const auto& set = sets[static_cast<size_t>(u.set)];
	const auto it = set.find(name);
	return it != set.end() ? &it->second : nullptr;
}

// Release both sides of the link together. The live adapter also needs the
// former automatic order and docking flag when the drone survives the split.
std::optional<DetachedDrone> State::DetachDrone(int32_t id) {
	DetachedDrone link;
	const auto forget = [&](auto& group) {
		std::erase(group.drones, id);
		if (group.docked.erase(id) != 0) link.docked = true;
		if (const auto job = group.given.find(id); job != group.given.end()) {
			link.order = job->second;
			group.given.erase(job);
		}
	};
	if (const auto it = droneOwner.find(id); it != droneOwner.end()) {
		link.owner = it->second;
		droneOwner.erase(it);
		if (auto group = stations.find(link.owner); group != stations.end()) forget(group->second);
		if (handing) forget(*handing);
		return link;
	}
	const auto it = cmdDroneOwner.find(id);
	if (it == cmdDroneOwner.end()) return std::nullopt;
	link.owner = it->second;
	link.carrier = true;
	cmdDroneOwner.erase(it);
	if (auto group = carriers.find(link.owner); group != carriers.end()) {
		forget(group->second);
	}
	return link;
}

void State::HandOver(int32_t station) {
	const auto it = stations.find(station);
	if (it == stations.end()) return;
	handing = std::move(it->second);
	stations.erase(it);
}

// The work goes along: a drone still at it would otherwise seem to follow a player's order, which neither the switch nor a pause ends.
bool State::TakeOver(int32_t station) {
	if (!handing) return false;
	Station& s = stations[station];
	s.drones = std::move(handing->drones);
	s.given = std::move(handing->given);
	s.docked = std::move(handing->docked);
	handing.reset();
	for (const int32_t d : s.drones) droneOwner[d] = station;
	return true;
}

bool State::Given(int32_t drone, Work work) const {
	const auto has = [&](const auto& owners, const auto& groups) {
		const auto owner = owners.find(drone);
		if (owner == owners.end()) return false;
		const auto group = groups.find(owner->second);
		if (group == groups.end()) return false;
		const auto given = group->second.given.find(drone);
		return given != group->second.given.end() && given->second == work;
	};
	return has(droneOwner, stations) || has(cmdDroneOwner, carriers);
}

int32_t State::Want(const Carrier& c) const {
	const int32_t count = Of(c.def).count;
	return count >= 0 ? std::min(c.upgrades, count) : c.upgrades;
}

bool State::CanInstall(const Upgraded& u, int32_t name) const {
	const Upgrade* up = Find(u, name);
	if (up == nullptr || up->slot < 0 || up->slot >= SLOTS) return false;
	const int32_t cur = u.slots[static_cast<size_t>(up->slot)];
	return up->requires_ != 0 ? cur == up->requires_ : cur == 0;
}

bool State::Unlocked(const Upgraded& now, int32_t name) const {
	const Upgrade* up = Find(now, name);
	return up != nullptr && (up->requires_ == 0 || now.installed.count(up->requires_) != 0);
}

bool State::CanStart(const Upgraded& u, Task kind, int32_t which) const {
	if (kind == Task::Install) return CanInstall(u, which);
	if (kind == Task::Remove) return which >= 0 && which < SLOTS && u.slots[static_cast<size_t>(which)] != 0;
	return values.roles[TELE] != 0 && u.installed.count(values.roles[TELE]) != 0;
}

void State::Project(Upgraded& u, Task kind, int32_t which) const {
	if (!CanStart(u, kind, which)) return;
	if (kind == Task::Install) Install(u, *Find(u, which));
	if (kind == Task::Remove) {
		int32_t& held = u.slots[static_cast<size_t>(which)];
		if (const Upgrade* up = Find(u, held)) Empty(u, *up);
		held = 0;
	}
}

float State::RemovalWork(const Upgraded& u, int32_t slot) const {
	const Upgrade* up = slot >= 0 && slot < SLOTS ? Find(u, u.slots[static_cast<size_t>(slot)]) : nullptr;
	return up != nullptr && up->removeWork ? *up->removeWork : values.removeWork;
}

void State::Install(Upgraded& u, const Upgrade& up) const {
	u.slots[static_cast<size_t>(up.slot)] = up.name;
	u.installed.insert(up.name);
}

void State::Empty(Upgraded& u, const Upgrade& up) const {   // CMD-007 v3: a removed upgrade stops being its preset's, so a hand-made reinstall counts
	const auto gone = [&](int32_t n) {
		if (const Upgrade* was = Find(u, n); u.installed.erase(n) != 0 && was != nullptr && was->keepBuffs) ++u.kept[n];
		u.presetDone.erase(n);
	};
	if (up.removes.empty()) gone(up.name);
	for (const int32_t n : up.removes) gone(n);
}

// CMD-007 v3: a gate preset's upgrades, free and in order at completion. Checked on a copy first, so a
// name outside the set (or a slot that will not take it) refuses the whole preset and leaves u as it was.
// A prerequisite the slot does not yet hold is installed ahead of the upgrade that needs it.
int32_t State::InstallPreset(Upgraded& u, const Def& def) const {
	if (def.preset.empty()) return 0;
	Upgraded sim = u;
	std::vector<int32_t> todo;
	for (const int32_t name : def.preset) {
		std::vector<int32_t> chain;   // the name and its prerequisites, deepest last
		std::set<int32_t> seen;
		for (int32_t cur = name; cur != 0; ) {
			if (!seen.insert(cur).second) return 0;   // a cycle in the prerequisites
			const Upgrade* up = Find(sim, cur);
			if (up == nullptr || up->slot < 0 || up->slot >= SLOTS) return 0;
			chain.push_back(cur);
			cur = up->requires_;
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
			if (sim.installed.count(*it) != 0) continue;
			if (!CanInstall(sim, *it)) return 0;
			Install(sim, *Find(sim, *it));
			todo.push_back(*it);
		}
	}
	if (todo.empty()) return 0;
	for (const int32_t name : todo) {
		const Upgrade* up = Find(u, name);
		if (up == nullptr) return 0;   // validated on the copy above: the set has not moved
		Install(u, *up);
		u.presetDone.insert(name);
	}
	return static_cast<int32_t>(todo.size());
}

int32_t InstallPreset(State& s, Upgraded& u, const Def& def) { return s.InstallPreset(u, def); }

// SPC-016 R2: losing one pod with rebuild off strips one upgrade. An
// explicit slot removal still empties the entire chain through Empty().
bool State::DropDroneUpgrade(Upgraded& u) const {
	for (int32_t& held : u.slots) {
		const Upgrade* up = Find(u, held);
		if (up == nullptr || !up->drone) continue;
		u.installed.erase(held);
		u.presetDone.erase(held);
		held = u.installed.count(up->requires_) ? up->requires_ : 0;
		return true;
	}
	return false;
}

int32_t State::DroneUpgrades(const Upgraded& u) const {
	int32_t n = 0;
	for (const int32_t name : u.installed) {
		const Upgrade* up = Find(u, name);
		if (up != nullptr && up->drone) n++;
	}
	return n;
}

bool GatedOn(const State& s, const Upgraded& u, const std::string& gate) {
	if (gate.empty()) return true;
	for (const int32_t n : u.installed)
		if (n >= 1 && static_cast<size_t>(n) <= s.names.size() && s.names[static_cast<size_t>(n) - 1] == gate) return true;
	return false;
}

float UpkeepOf(const State& s, const Upgraded& u) {
	float e = 0;
	for (const int32_t n : u.installed)
		if (const Upgrade* up = s.Find(u, n)) e += up->upkeep;
	return e;
}

void UpgradeBuffs(const std::map<int32_t, std::vector<Buffs::Buff>>& set, const Upgraded& u, std::vector<Buffs::Buff>& out) {
	out.clear();
	for (const int32_t n : u.installed)
		if (const auto it = set.find(n); it != set.end()) out.insert(out.end(), it->second.begin(), it->second.end());
	for (const auto& [n, times] : u.kept) {
		const auto it = set.find(n);
		if (it == set.end()) continue;
		for (const Buffs::Buff& b : it->second) {
			if (b.affect == Buffs::Affect::Splash) out.insert(out.end(), static_cast<size_t>(times), b);
			else if (u.installed.count(n) == 0) out.push_back(b);
		}
	}
}

std::optional<bool> StunGate(const std::set<int32_t>& stunning, const std::set<int32_t>& installed) {
	if (stunning.empty()) return std::nullopt;
	return std::any_of(stunning.begin(), stunning.end(), [&](int32_t n) { return installed.count(n) != 0; });
}

Effects EffectsOf(const State& s, const Upgraded& u) {
	const Values& v = s.values;
	const auto Has = [&](Role r) -> const Upgrade* {
		const int32_t name = v.roles[static_cast<size_t>(r)];
		return name != 0 && u.installed.count(name) > 0 ? s.Find(u, name) : nullptr;
	};
	const auto HasExtra = [&](ExtraRole r) -> const Upgrade* {
		const int32_t name = s.extraRoles[static_cast<size_t>(r)];
		return name != 0 && u.installed.count(name) > 0 ? s.Find(u, name) : nullptr;
	};

	// PARITY: DS-000266: every installed upgrade counts by its own row, not only the ones with a fixed role. Health and
	// regeneration buffs add up along a chain (the original's ALWAYS stacking: both stages of the damage stabilization);
	// only the engineering suites (R1) and the self part of the regen auras (DS-000136) replace their first stage. Build
	// rate, gun range and production are absolute values in the original, so the later stage of a chain replaces them.
	const Upgrade* replaced[] = {Has(ENG3) != nullptr ? Has(ENG2) : nullptr, HasExtra(AURA_ADV) != nullptr ? HasExtra(AURA) : nullptr};
	const auto Later = [&](int32_t name, auto gives) {
		return std::any_of(u.installed.begin(), u.installed.end(), [&](int32_t n) {
			const Upgrade* up = s.Find(u, n);
			return up != nullptr && up->requires_ == name && gives(*up);
		});
	};
	Effects e;
	e.regen = v.regen;
	e.rate = u.baseRate;
	e.gunDamage = v.gunDamage;
	e.gunRange = v.gunRange;
	e.shotRange = v.shotRange;
	for (const int32_t name : u.installed) {
		const Upgrade* up = s.Find(u, name);
		if (up == nullptr) continue;
		if (up != replaced[0] && up != replaced[1]) {
			e.healthAdd += up->healthAdd;
			e.regen += up->regenAdd;
		}
		e.gunDamage += up->damageAdd;   // Each stage may add damage, including stages without a fixed role.
		if (up->rate && !Later(name, [](const Upgrade& n) { return n.rate.has_value(); })) e.rate = *up->rate;
		if (up->rangeUp && !Later(name, [](const Upgrade& n) { return n.rangeUp.has_value(); })) e.gunRange = e.shotRange = *up->rangeUp;
		if (!Later(name, [](const Upgrade& n) { return n.massAdd != 0 || n.energyAdd != 0; })) {
			e.mass += up->massAdd;
			e.energy += up->energyAdd;
		}
	}
	e.teleport = Has(TELE) != nullptr;
	e.torpedo = Has(TORP) != nullptr;   // 11-130: the torpedo tube, fitted
	e.torpedoRange = e.torpedo ? v.torpedoRange : 0.0f;
	e.drones = Has(DRONE2) != nullptr ? 2 : Has(DRONE1) != nullptr ? 1 : 0;   // REQ CMD-008 R6: one per drone upgrade in the chain
	return e;
}

// SPC-008 R2: the original guard scan's order in one place. Allies only, at rest, inside the reach
// (the target's radius added unless the reach is exact); the nearest unfinished, damaged, upgrading or missile-loading unit wins, and a
// reclaimable feature is taken only when no such unit is in reach.
std::optional<AssistPick> PickAssist(const std::vector<Fact>& facts, float reach, bool exact) {
	std::optional<AssistPick> work, reclaim;
	float workSq = 0, reclaimSq = 0;
	for (const Fact& f : facts) {
		if (!f.ally || f.moving) continue;   // PARITY:faf-re CUnitPodAssist.cpp:117-155: no word of aircraft
		const float r = exact ? reach : reach + f.radius;
		if (f.distSq > r * r) continue;
		if (f.building || f.damaged || f.helped) {
			if (!work || f.distSq < workSq) {
				workSq = f.distSq;
				work = AssistPick{f.building ? AssistKind::Build : AssistKind::Repair, f.id};
			}
		} else if (f.reclaimable && (!reclaim || f.distSq < reclaimSq)) {
			reclaimSq = f.distSq;
			reclaim = AssistPick{AssistKind::Reclaim, f.id};
		}
	}
	return work ? work : reclaim;
}

// CMD-008 v5: hide every bone the set's upgrades name, then show the installed upgrades' own (unit.lua
// ShowEnhancementBones). A bone two installed upgrades share stays shown while either of them is.
void BonesOf(const State& s, const Upgraded& u, std::vector<BoneCall>& out) {
	out.clear();
	if (u.set < 0 || static_cast<size_t>(u.set) >= s.sets.size()) return;
	for (const auto& entry : s.sets[static_cast<size_t>(u.set)]) {
		for (const std::string& bone : entry.second.showBones) out.push_back({bone, false});
		for (const std::string& bone : entry.second.hideBones) out.push_back({bone, false});
	}
	for (const int32_t name : u.installed) {
		const Upgrade* up = s.Find(u, name);
		if (up == nullptr) continue;
		for (const std::string& bone : up->showBones) out.push_back({bone, true});
	}
}

float ApproachRange(const Effects& e, bool submerged) {
	return submerged && e.torpedo ? e.torpedoRange : std::max(e.gunRange, e.shotRange);
}

int32_t Station::FreeDock() const
{
	for (int32_t k = 1;; ++k) {
		bool held = false;
		for (const auto& [drone, dock] : docked)
			if (dock == k) held = true;
		if (!held) return k;
	}
}

bool Station::Delegated(Work work) const
{
	for (const auto& [drone, order] : given)
		if (order == work) return true;
	return false;
}

std::optional<Work> NearestPodWork(std::span<const PodCandidate> candidates) {
	std::optional<Work> best;
	float bestSq = 0;
	for (const PodCandidate& c : candidates) {
		if (!c.eligible) continue;
		if (!best || c.distSq < bestSq) { best = c.work; bestSq = c.distSq; }
	}
	return best;
}

bool RepairedItself(bool underConstruction, bool damaged, bool upgrading) { return underConstruction || damaged || upgrading; }

bool CanSacrifice(const Def& donor, bool allied, bool air, bool underConstruction, bool upgrading, bool damaged) {
	return donor.shareM && donor.shareE && *donor.shareM >= 0 && *donor.shareE >= 0 && allied && !air && (underConstruction || upgrading || damaged);
}

bool SacrificeOpen(const State& s, int32_t unit, const std::string& gate) {
	if (gate.empty()) return true;
	const auto it = s.units.find(unit);
	return it != s.units.end() && GatedOn(s, it->second, gate);
}

float Sacrificed(float build, float costM, float costE, float shareM, float shareE, float siteM, float siteE) {
	std::optional<float> frac;
	if (siteM > 0) frac = costM * shareM / siteM;
	if (siteE > 0) {
		const float e = costE * shareE / siteE;
		frac = frac ? std::min(*frac, e) : e;
	}
	return std::min(1.0f, build + std::max(0.0f, frac.value_or(0.0f)));
}

std::optional<Kind> StationKind(const std::optional<Kind>& configured, const std::optional<Kind>& droneDef) {
	return configured ? configured : droneDef;
}

} // namespace KT1::Core::Abilities
