/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudUnitPanelReads.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <set>
#include <vector>

#include "DrawView.h"
#include "HudData.h"
#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/Game.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Lua/LuaHandle.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1 {
namespace {

std::optional<float> Number(const DrawView& view, int id, const char* name) {
	float value = 0;
	if (view.UnitRulesParam(id, name, value) && std::isfinite(value)) return value;
	return std::nullopt;
}

float ShieldCapacity(const DrawView& view, int defId) {
	std::string_view param;
	if (!view.UnitDefParam(defId, "shd_max_health", param)) return 0.0f;
	const std::string text(param);
	char* end = nullptr;
	const float value = static_cast<float>(std::strtod(text.c_str(), &end));
	if (end == text.c_str() || !std::isfinite(value) || value <= 0.0f) return 0.0f;
	while (std::isspace(static_cast<unsigned char>(*end))) ++end;
	return *end == '\0' ? value : 0.0f;
}

Core::HudUnitPanel::Task Work(const DrawView& view, const UnitStatus& unit, std::vector<CommandView>& queue) {
	using Task = Core::HudUnitPanel::Task;
	if (unit.hasBuild && unit.beingBuilt) return Task::Forming;
	if (!unit.hasOrders) return Task::Unknown;
	if (unit.building) {
		UnitStatus target;
		if (unit.buildTarget >= 0 && view.Status(unit.buildTarget, target) && target.hasBuild && !target.beingBuilt) return Task::Repair;
		return Task::Build;
	}
	// A factory's outgoing orders are a rally, not its present activity.
	const auto* def = unitDefHandler->GetUnitDefByID(unit.defId);
	if (def != nullptr && def->IsFactoryUnit()) return Task::Idle;
	if (!unit.commandCount) return HudCanIdle(unit.defId) ? Task::Idle : Task::None;
	if (!view.UnitCommands(unit.id, 1, queue) || queue.empty()) return Task::Unknown;
	const auto& cmd = queue.front();
	switch (cmd.id) {
		case CMD_MOVE: return Task::Move;
		case CMD_PATROL: return Task::Patrol;
		case CMD_ATTACK: case CMD_AREA_ATTACK: return Task::Attack;
		case CMD_FIGHT: return cmd.options & INTERNAL_ORDER ? Task::Active : Task::Move;
		case CMD_GUARD: return Task::Assist;
		case CMD_RECLAIM: return Task::Reclaim;
		case CMD_CAPTURE: return Task::Capture;
		case CMD_REPAIR: return Task::Repair;
		case CMD_WAIT: return Task::Hold;
		default: return cmd.id < 0 ? Task::Build : Task::Active;
	}
}

} // namespace

bool HudCanIdle(int defId) {
	const auto* def = unitDefHandler != nullptr ? unitDefHandler->GetUnitDefByID(defId) : nullptr;
	return def == nullptr || Core::HudUnitPanel::CanIdle(!def->IsImmobileUnit(), def->IsBuilderUnit() || def->IsFactoryUnit(), def->HasWeapons());
}

std::optional<float> ReadHudUpgrade(int unit) {
	const DrawView view;
	const bool factory = Number(view, unit, "eco_upgrade_state") == 2.0f;  // DESIGN: running, not queued
	const bool commander = Number(view, unit, "cmd_upgrading") == 1.0f;
	return Core::HudUnitPanel::UpgradeProgress(factory, factory ? Number(view, unit, "eco_upgrade_progress") : std::nullopt,
		commander, commander ? Number(view, unit, "cmd_upgrade_progress") : std::nullopt);
}

std::string ReadHudReclaim(int unit) {
	const DrawView view;
	UnitStatus status;
	if (gu == nullptr || !view.Status(unit, status) || !status.hasBuild) return {};
	// 18-179: allied visibility of a rules parameter alone does not entitle
	// another player to this unit's lifetime totals.
	const bool own = status.team == gu->myTeam;
	if (!own && !gu->spectating) return {};
	auto metal = Number(view, unit, "kt1_reclaimed_m");
	auto energy = Number(view, unit, "kt1_reclaimed_e");
	// BuildSteps creates the counters on the first gain. An engineer with a
	// readable private record starts at zero, even before it has worked.
	if (!metal && !energy && status.readAsAlly && unitDefHandler != nullptr) {
		const auto* def = unitDefHandler->GetUnitDefByID(status.defId);
		if (def && def->IsBuilderUnit() && def->canReclaim && !def->IsFactoryUnit() && !def->customParams.contains("command_unit"))
			metal = energy = 0.0f;
	}
	return Core::HudUnitPanel::ReclaimLine(own, gu->spectating, metal, energy);
}

std::string ReadHudVeterancy(int unit) {
	const DrawView view;
	auto section = Core::HudKit::VeteranSection({Number(view, unit, "vet_level").value_or(0), Number(view, unit, "vet_xp").value_or(0),
		Number(view, unit, "vet_prev").value_or(0), Number(view, unit, "vet_next")});
	if (!section.empty()) return section;
	const auto reclaimed = ReadHudReclaim(unit);
	if (reclaimed.empty()) return {};
	return "<div class=\"ic-vet\">Reclaimed " + reclaimed + "</div>";
}

std::optional<HudUnitPanelFacts> ReadHudUnitPanel(lua_State* ui, int expectedLead, bool summarize) {
	if (game == nullptr || gu == nullptr || unitDefHandler == nullptr) return std::nullopt;
	const DrawView view;
	const auto viewer = view.Viewer();
	if (CLuaHandle::GetHandleFullRead(ui) != viewer.fullView) return std::nullopt;
	if (!viewer.fullView && (CLuaHandle::GetHandleReadTeam(ui) != viewer.team
			|| CLuaHandle::GetHandleReadAllyTeam(ui) != viewer.allyTeam)) return std::nullopt;

	const auto& selected = selectedUnitsHandler.selectedUnits;
	if (selected.empty() || *selected.begin() != expectedLead) return std::nullopt;

	HudUnitPanelFacts facts;
	facts.selection.count = static_cast<int>(selected.size());
	std::set<int> types;
	std::vector<CommandView> queue;
	UnitStatus lead;
	for (const int id: selected) {
		UnitStatus unit;
		if (!view.Status(id, unit) || unit.defId <= 0) return std::nullopt;
		if (id == expectedLead) lead = unit;
		if (summarize) {
			// Both counters are private or in LOS. Never interpret a contact's
			// undisclosed counter as a known zero for the whole selection.
			facts.knownStats &= unit.readAsAlly || unit.inLos;
			facts.summary.Add(Work(view, unit, queue), static_cast<int>(Number(view, id, "kills").value_or(0)),
				static_cast<int>(Number(view, id, "vet_level").value_or(0)));
		}
		types.insert(unit.defId);
		if (unit.hasHealth) {
			facts.selection.hp += std::clamp(unit.health, 0.0f, std::max(0.0f, unit.maxHealth));
			facts.selection.maxHp += unit.maxHealth;
		}
		const float capacity = ShieldCapacity(view, unit.defId);
		if (capacity > 0.0f) {
			if (const auto shield = Number(view, id, "shield_health"))
				facts.selection.AddShield(*shield, capacity, Number(view, id, "shield_up") == 1.0f);
		}
	}
	facts.selection.types = static_cast<int>(types.size());
	if (facts.selection.count > 1) return facts;

	// LuaUnitDefs publishes these unchanged; the Lua UI's shared text formatter consumes them.
	if (const auto* def = unitDefHandler->GetUnitDefByID(lead.defId)) {
		facts.buildSpeed = def->buildSpeed;
		facts.reclaimSpeed = def->reclaimSpeed;
	}
	if (lead.hasOrders && !summarize) {
		if (view.UnitCommands(expectedLead, 1, queue) && !queue.empty()) {
			const auto& command = queue.front();
			if (command.options & INTERNAL_ORDER) {
				// LuaUI's hidden_steps.lua owns visibility for an internal queue prefix.
				facts.orderUsesLua = true;
			} else {
				bool assist = false;
				const float targetId = command.params[0];
				if (command.id == CMD_GUARD && command.nParams > 0 && targetId >= 0 && targetId < view.UnitCapacity()) {
					UnitStatus target;
					if (view.Status(static_cast<int>(targetId), target)) {
						if (const auto* def = unitDefHandler->GetUnitDefByID(target.defId))
							assist = def->buildSpeed > 0.0f;
					}
				}
				facts.order = HudUnitPanelOrder{command.id, assist};
			}
		}
	}

	auto& activity = facts.activity;
	activity.active = lead.building || lead.commandCount > 0;
	activity.canIdle = HudCanIdle(lead.defId);
	if (lead.buildTarget >= 0) {
		UnitStatus target;
		if (view.Status(lead.buildTarget, target)) {
			if (target.hasBuild) {
				const auto job = Core::HudUnitPanel::TargetJob(target.buildProgress, target.health, target.maxHealth);
				activity.job = job.part;
				activity.repairing = job.repairing;
			}
			if (const auto* def = unitDefHandler->GetUnitDefByID(target.defId)) activity.building = HudData::UnitName(def->name, def->humanName);
		}
	}
	if (!activity.job && lead.hasBuild && lead.buildProgress < 1.0f) {
		activity.job = lead.buildProgress;
		activity.constructing = true;
	}
	if (!activity.job) {
		activity.job = ReadHudUpgrade(expectedLead);
		activity.upgrading = activity.job.has_value();
	}
	activity.hold = Number(view, expectedLead, "hold_reason");
	activity.reclaimFull = Number(view, expectedLead, "reclaim_full");
	activity.work = Number(view, expectedLead, "work_pct");
	return facts;
}

} // namespace KT1
