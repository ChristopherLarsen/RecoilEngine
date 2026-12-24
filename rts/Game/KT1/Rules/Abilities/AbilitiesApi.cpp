/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities: torpedo approach (11-130) and the upgrades a captured unit keeps (ORD-012 R2).
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"

#include <algorithm>

#include "Game/KT1/Core/Abilities/RegenField.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Map/Ground.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"

namespace KT1 {

namespace AB = Core::Abilities;

uint32_t Abilities::LockedSwitches(int32_t unit) const {
	const auto it = state.units.find(unit);
	if (it == state.units.end()) return 0;
	const int32_t set = it->second.set;
	if (set < 0 || static_cast<size_t>(set) >= toggleLocks.size()) return 0;
	uint32_t taken = 0;
	for (const auto& [name, caps] : toggleLocks[static_cast<size_t>(set)])
		if (it->second.installed.count(name)) taken |= caps;
	return taken;
}

namespace AbilitiesApi {

bool Mends(int32_t drone, int32_t unit) {
	const auto* rule = Abilities::Find();
	return rule != nullptr && (rule->state.Given(drone, {CMD_REPAIR, static_cast<float>(unit)}) || rule->StationHelps(drone, unit));
}

int32_t HelpsTo(int32_t builder) {
	const Abilities* rule = Abilities::Find();
	if (rule == nullptr) return -1;
	const auto w = rule->state.assistingWork.find(builder);
	if (w != rule->state.assistingWork.end()) {
		const int32_t to = static_cast<int32_t>(w->second.target);
		return w->second.id == CMD_REPAIR && rule->StationHelps(builder, to) ? to : -1;
	}
	const auto owner = rule->state.droneOwner.find(builder);
	if (owner == rule->state.droneOwner.end()) return -1;
	const auto station = rule->state.stations.find(owner->second);
	if (station == rule->state.stations.end()) return -1;
	const auto given = station->second.given.find(builder);
	if (given == station->second.given.end() || given->second.id != CMD_REPAIR) return -1;
	const CUnit* pod = Doors::Living(builder);
	const CUnit* x = Doors::Living(static_cast<int32_t>(given->second.target));
	if (pod == nullptr || x == nullptr || x->beingBuilt || x->health < x->maxHealth) return -1;
	constexpr float HELPERS = 400;   // DESIGN: elmos, as an upgrade's helpers (AbilitiesUpgrades.cpp)
	return pod->pos.SqDistance2D(x->pos) <= HELPERS * HELPERS ? x->id : -1;
}

int32_t Payer(uint32_t consumer, uint32_t tag) {
	const auto* rule = Abilities::Find();
	if (rule == nullptr || !rule->Asks(consumer)) return -1;
	const auto it = rule->state.asks.find(static_cast<int32_t>(tag));
	if (it == rule->state.asks.end() || it->second.kind == static_cast<int32_t>(Core::Abilities::AskKind::Assist)) return -1;
	return it->second.unit;
}

bool HelpsInstall(int32_t builder, int32_t unit) {
	const auto* rule = Abilities::Find();
	return rule != nullptr && rule->HelpsInstall(builder, unit);
}

bool Enhancing(int32_t unit) {
	const Abilities* rule = Abilities::Find();
	if (rule == nullptr) return false;
	const auto it = rule->state.units.find(unit);
	return it != rule->state.units.end() && it->second.task
		&& static_cast<Core::Abilities::Task>(it->second.task->kind) != Core::Abilities::Task::Teleport;
}

bool PauseOnTransfer(int32_t unit) {
	const auto* rule = Abilities::Find();
	return rule && (rule->state.stations.count(unit) || rule->state.droneOwner.count(unit));
}

float ApproachRangeOf(const SimContext&, int32_t unit) {
	Abilities* r = Abilities::Find();
	if (r == nullptr) return 0.0f;
	const auto it = r->state.units.find(unit);
	if (it == r->state.units.end() || it->second.other) return 0.0f;   // a commander's fitted upgrades only (11-130)
	const CUnit* u = Doors::Unit(unit);
	if (u == nullptr) return 0.0f;
	const AB::Effects e = AB::EffectsOf(r->state, it->second);
	return e.torpedo && CGround::GetHeightReal(u->pos) < 0.0f ? e.torpedoRange : 0.0f;   // 11-130 review: torpedo-governed only, else no exemption
}

bool Installed(int32_t unit, const std::string& name) {
	const Abilities* r = Abilities::Find();
	if (r == nullptr || name.empty()) return false;
	const auto it = r->state.units.find(unit);
	return it != r->state.units.end() && AB::GatedOn(r->state, it->second, name);
}

uint32_t LockedSwitches(int32_t unit) {
	const Abilities* r = Abilities::Find();
	return r != nullptr ? r->LockedSwitches(unit) : 0;
}

float BuildRate(int32_t unit, float none) {
	const Abilities* r = Abilities::Find();
	if (r == nullptr) return none;
	const auto it = r->state.units.find(unit);
	return it != r->state.units.end() && it->second.rate > 0 ? it->second.rate : none;
}

std::optional<AB::CarriedUpgrades> CaptureUpgrades(int32_t unit) {
	const Abilities* r = Abilities::Find();
	if (r == nullptr) return std::nullopt;
	const auto it = r->state.units.find(unit);
	if (it == r->state.units.end()) return std::nullopt;
	return AB::CarriedUpgrades(it->second);
}

void RestoreUpgrades(int32_t unit, const AB::CarriedUpgrades& carried) {
	if (Abilities* r = Abilities::Find()) r->RestoreUpgrades(unit, carried);
}

void EndAura(int32_t unit) {
	Abilities* r = Abilities::Find();
	if (r == nullptr) return;
	const auto it = r->state.auras.find(unit);
	if (it == r->state.auras.end()) return;
	if (CUnit* u = Doors::Unit(unit)) {
		u->maxHealth = std::max(0.1f, u->maxHealth + AB::AuraHealthDelta(u->maxHealth, it->second.added, 1.0f));   // KT1 lint: allow direct-write the rule has no check mode
		if (u->health > u->maxHealth) Doors::Health(*u, u->maxHealth);
	}
	r->state.auras.erase(it);
}

} // namespace AbilitiesApi

void Abilities::RestoreUpgrades(int32_t unit, const AB::CarriedUpgrades& carried) {
	const auto it = state.units.find(unit);
	if (it == state.units.end()) return;
	Upgraded& u = it->second;
	carried.Restore(u);
	PublishSlots(unit, u);
	if (!u.installed.empty()) {
		Effects(unit, u);
		Flush();
	}
}

float Abilities::ApproachRangeOf(const SimContext& context, int32_t unit) {
	return AbilitiesApi::ApproachRangeOf(context, unit);
}

} // namespace KT1
