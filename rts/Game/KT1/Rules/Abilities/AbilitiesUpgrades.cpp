/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: command unit upgrades, as unit_cmd_upgrades.lua has them.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <set>

#include "Game/GameSetup.h"
#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Abilities/RegenField.h"
#include "Game/KT1/Core/Abilities/TeleportArrival.h"
#include "Game/KT1/Core/Abilities/TeleportLanding.h"
#include "Game/KT1/Core/Builders/AssistFocus.h"
#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Economy/TickPay.h"
#include "Game/KT1/Core/Abilities/TeleportPay.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/Lifecycle/Regen.h"
#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/PlantFall/PlantFallRule.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/TimedRules/TimedRulesApi.h"
#include "Game/KT1/Rules/Veterancy/VetApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Buffs/BuffApply.h"
#include "Game/KT1/Rules/Common/Sides.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace {
constexpr float STILL = Core::PerStep::Speed(0.01f, GAME_SPEED);   // DESIGN (unit_cmd_upgrades.lua): stationary, elmos a step of 30 a second
constexpr float HELPERS = 400;       // DESIGN (unit_cmd_upgrades.lua): elmos assisting builders are looked for in
constexpr int32_t REFUSE = 2;        // DESIGN: the answer's code
constexpr const char* SLOT_PARAMS[] = {"cmd_slot_left", "cmd_slot_right", "cmd_slot_back"};
constexpr const char* SLOT_NAMES[] = {"left", "right", "back"};
constexpr const char* KINDS[] = {"install", "remove", "teleport"};

bool Task(int32_t cmd, size_t names, AB::Task& kind, int32_t& which) {
	if (cmd > Abilities::INSTALL && cmd <= Abilities::INSTALL + static_cast<int32_t>(names)) {
		kind = AB::Task::Install;
		which = cmd - Abilities::INSTALL;
		return true;
	}
	if (cmd > Abilities::REMOVE && cmd <= Abilities::REMOVE + AB::SLOTS) {
		kind = AB::Task::Remove;
		which = cmd - Abilities::REMOVE - 1;
		return true;
	}
	kind = AB::Task::Teleport;
	which = 0;
	return cmd == Abilities::TELEPORT;
}
const char* Text(const Abilities::State& s, int32_t name) {
	return name >= 1 && static_cast<size_t>(name) <= s.names.size() ? s.names[static_cast<size_t>(name) - 1].c_str() : "";
}
const char* Of(const Abilities::State& s, const AB::TaskNow& t) {
	if (static_cast<AB::Task>(t.kind) == AB::Task::Install) return Text(s, t.name);
	return static_cast<AB::Task>(t.kind) == AB::Task::Remove ? SLOT_NAMES[t.slot] : "";
}
// 10-096: a build target's required engineering suite, by the tier keys the HUD reads (Core/HudBuild/Menu.h)
int32_t BuildTabOf(int32_t target) {
	const UnitDef* ud = unitDefHandler->GetUnitDefByID(target);
	if (ud == nullptr) return 0;
	std::optional<float> tier = DefParams::Num(*ud, "tier");
	if (!tier && !DefParams::Has(*ud, "tier")) {
		tier = DefParams::Num(*ud, "eco_tier");
		if (!tier && !DefParams::Has(*ud, "eco_tier")) tier = DefParams::Num(*ud, "techlevel");
	}
	return Core::HudBuild::RequiredSuite(tier, DefParams::Num(*ud, "cmd_suite"));
}
// 10-096: what a queued command does to the suite's reach; the slot copy walks the queue in order, so a removal
// after a queued install still drops the reach to the base
int SuiteStep(const Abilities::State& state, const AB::Upgraded& s, const Command& c, std::array<int32_t, AB::SLOTS>& slots) {
	const int32_t cmd = c.GetID();
	if (cmd > Abilities::INSTALL && cmd <= Abilities::INSTALL + static_cast<int32_t>(state.names.size())) {
		const int32_t which = cmd - Abilities::INSTALL;
		const AB::Upgrade* up = state.Find(s, which);
		if (up == nullptr || up->slot < 0 || up->slot >= AB::SLOTS) return 0;
		slots[static_cast<size_t>(up->slot)] = which;
		if (which == state.values.roles[AB::ENG2]) return 1;
		if (which == state.values.roles[AB::ENG3]) return 2;
		return 0;
	}
	if (cmd > Abilities::REMOVE && cmd <= Abilities::REMOVE + AB::SLOTS) {
		const int32_t slot = cmd - Abilities::REMOVE - 1;
		const int32_t held = slots[static_cast<size_t>(slot)];
		slots[static_cast<size_t>(slot)] = 0;
		if (held != 0 && (held == state.values.roles[AB::ENG2] || held == state.values.roles[AB::ENG3])) return -1;
	}
	return 0;
}
} // namespace

void Abilities::PublishSlots(int32_t id, const Upgraded& s) {
	CUnit* u = Doors::Unit(id);
	for (size_t k = 0; u != nullptr && k < AB::SLOTS; ++k) Doors::Param(*u, SLOT_PARAMS[k], static_cast<float>(s.slots[k]), Doors::INLOS);
	if (u == nullptr) return;
	std::string names;                             // leaf 18-152: what a card of this unit lists, seen by whoever sees it
	for (size_t k = 0; k < AB::SLOTS; ++k) if (const char* n = Text(state, s.slots[k]); *n != '\0') names += (names.empty() ? "" : ", ") + std::string(n);
	LuaRulesParams::Param& installed = u->modParams["cmd_installed"];
	installed.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_INLOS;
	installed.value.emplace<std::string>(names);
}

void Abilities::UpgradeCreated(int32_t id, int32_t def, int32_t team) {
	const CUnit* u = Doors::Unit(id);
	const AB::Def& d = state.Of(def);
	if (u == nullptr || d.upgrades == 0) return;
	Upgraded s;
	s.team = team;
	s.set = d.upgrades - 1;
	s.other = !d.command;
	s.baseRate = s.rate = s.other ? u->unitDef->buildSpeed : state.values.buildRate;
	state.units[id] = s;
	PublishSlots(id, s);
	Bones(id, s);   // CMD-008 v5: the base state, every enhancement bone hidden
	state.units[id].carrier = Register(id, def, true);
}

void Abilities::UpgradeDestroyed(int32_t u) {
	PadGone(u);
	state.units.erase(u);
	state.auras.erase(u);
	Rules::Buffs::Forget(u);
}

// CMD-008 v5: the model's enhancement pieces follow the installed set (unit.lua's ShowEnhancementBones)
void Abilities::Bones(int32_t id, const Upgraded& s) {
	CUnit* u = Doors::Unit(id);
	const S3DModel* model = u != nullptr ? u->unitDef->LoadModel() : nullptr;
	if (model == nullptr) return;
	std::vector<AB::BoneCall> calls;
	AB::BonesOf(state, s, calls);
	for (const AB::BoneCall& c : calls) {
		const size_t piece = model->FindPieceOffset(c.name);
		if (piece == size_t(-1) || !u->localModel.HasPiece(static_cast<unsigned>(piece))) continue;
		u->localModel.GetPiece(static_cast<unsigned>(piece))->SetScriptVisible(c.show);
	}
}

// CMD-008 v4: recomputed from the installed set, so install and removal are symmetric
void Abilities::Effects(int32_t id, Upgraded& s) {
	if (CUnit* u = Doors::Unit(id)) {   // PARITY: installed upgrades and their prerequisites are part of the unit's value (port 10-093)
		float mass = 0, energy = 0;
		for (const int32_t n : s.installed) {
			if (s.presetDone.count(n) != 0) continue;   // CMD-007 v3 §1.7: a preset's cost is in its def, not counted again
			if (const AB::Upgrade* up = state.Find(s, n)) { mass += up->mass; energy += up->energy; }
		}
		Doors::Param(*u, "cmd_value_mass", mass);
		Doors::Param(*u, "cmd_value_energy", energy);
	}
	Bones(id, s);   // CMD-008 v5: before the drones-only return, so every upgraded unit follows its set
	if (s.set >= 0 && static_cast<size_t>(s.set) < toggleCaps.size() && !toggleCaps[static_cast<size_t>(s.set)].empty()) {
		uint32_t managed = 0, installed = 0;
		for (const auto& [name, caps] : toggleCaps[static_cast<size_t>(s.set)]) {
			managed |= caps;
			if (s.installed.count(name)) installed |= caps;
		}
		Toggles::SyncUpgrades(id, managed, installed);
	}
	if (const float upkeep = AB::UpkeepOf(state, s); upkeep != s.upkeep) {   // PARITY: stealth/cloak upkeep, paid while a toggle is on
		Economy::AddUpkeep(Doors::Now(), id, {0.0f, upkeep - s.upkeep});
		s.upkeep = upkeep;
	}
	const AB::Effects e = AB::EffectsOf(state, s);
	const int32_t pulse = state.extraRoles[AB::PULSE];   // 13-094: the stun pulse runs in TimedRules
	if (!s.other) TimedRules::SetPulse(id, pulse != 0 && s.installed.count(pulse) != 0);
	if (s.set >= 0 && static_cast<size_t>(s.set) < stunUps.size())   // PARITY: the EMP charge gives the gun its stun while installed
		if (const auto on = AB::StunGate(stunUps[static_cast<size_t>(s.set)], s.installed)) TimedRules::SetStunEnabled(id, *on);
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	for (CWeapon* w : u->weapons) {   // 06-075: weapons a fitted upgrade brings, on while it is installed
		const auto it = w->weaponDef->customParams.find("enhancement");
		if (it != w->weaponDef->customParams.end()) w->kt1Off = !AB::GatedOn(state, s, it->second);   // KT1 lint: allow direct-write the rule has no check mode
	}
	Doors::EditDescDisabled(*u, SACRIFICE, !SacrificeOpen(*u));   // PARITY: the order comes and goes with its upgrade
	// R1: maximum and current health move by the same amount, scaled by the unit's level and aura as the original's are
	if (const float change = e.healthAdd - s.bonusHealth; change != 0) {
		const auto aura = state.auras.find(id);
		float none = 0;
		const float delta = AB::UpgradeHealthDelta(change, Veterancy::HealthFactor(id), u->maxHealth,
			aura != state.auras.end() ? aura->second.added : none);
		const float hp = u->health;
		constexpr float LEAST_HEALTH = 0.1f;            // DESIGN: as Spring.SetUnitMaxHealth
		u->maxHealth = std::max(LEAST_HEALTH, u->maxHealth + delta);   // KT1 lint: allow direct-write the rule has no check mode
		Doors::Health(*u, std::min(u->maxHealth, u->health));
		Doors::Health(*u, hp + delta);
		s.bonusHealth = e.healthAdd;
	}
	// recheck 02-095: the unit's own base (its cmd_regen param, as the Commander rule reads it) replaces the global one, so an
	// upgrade adds to its own regeneration
	float regen = s.other ? e.regen - state.values.regen : e.regen;
	if (const auto own = u->unitDef->customParams.find("cmd_regen"); !s.other && own != u->unitDef->customParams.end() && !own->second.empty())
		regen += std::strtof(own->second.c_str(), nullptr) - state.values.regen;
	Doors::Param(*u, "cmd_regen", regen);
	if (s.other) Doors::Param(*u, Core::Lifecycle::UPGRADE_REGEN_KEY, regen);   // DS-000266: a deputy heals in the unit's own update
	{   // 13-008: vision, radar, omni, splash and rate of fire from the installed upgrades' buffs
		std::vector<Core::Buffs::Buff> on;
		if (s.set >= 0 && static_cast<size_t>(s.set) < buffs.size()) AB::UpgradeBuffs(buffs[static_cast<size_t>(s.set)], s, on);
		Rules::Buffs::Set(*u, Rules::Buffs::UPGRADES, on);
	}
	s.rate = e.rate;
	const float approach = AB::ApproachRange(e, CGround::GetHeightReal(u->pos) < 0.0f);   // 11-130: submerged torpedo reach, else the guns'
	s.approachRange = approach;
	SiloApi::Upgraded(id);   // CMD-008 v6: after the weapons are gated and the build rate is set
	Note("effects", {static_cast<float>(id), e.rate, e.gunDamage, e.gunRange, e.shotRange, e.mass, e.energy, e.teleport ? 1.0f : 0.0f, approach});
	if (s.carrier) SetUpgrades(id, s.other ? state.DroneUpgrades(s) : e.drones);
	std::vector<std::string> on;
	for (const int32_t n : s.installed) on.emplace_back(Text(state, n));
	std::sort(on.begin(), on.end());
	std::string list;
	for (const std::string& n : on) list += (list.empty() ? "" : "+") + n;
	LOG("[M1J] {\"tag\":\"effects\",\"unit\":%d,\"frame\":%d,\"installed\":\"%s\",\"hp\":%.3f,\"max_hp\":%.3f,\"regen\":%.3f,\"rate\":%g,\"gun_damage\":%g,\"gun_range_mu\":%g,\"shot_range_mu\":%g,\"approach_mu\":%g}",
		id, gs->GetLuaSimFrame(), list.c_str(), u->health, u->maxHealth, e.regen, e.rate, e.gunDamage, e.gunRange / MU, e.shotRange / MU, approach / MU);
}

// PARITY: a match may ban commander upgrades (port 10-042). DESIGN: by name, in the same list as banned units.
bool Abilities::Banned(const std::string& upgrade) {
	const auto& options = CGameSetup::GetModOptions();
	return Core::MatchOptions::UpgradeBanned({options.begin(), options.end()}, upgrade);
}

int32_t Abilities::AllowUpgrade(int32_t id, int32_t cmd, bool shifted) {
	AB::Task kind;
	int32_t which;
	if (!Task(cmd, state.names.size(), kind, which)) return 0;
	const auto it = state.units.find(id);
	const CUnit* u = Doors::Unit(id);
	if (it == state.units.end() || u == nullptr) return 1;
	if (kind == AB::Task::Install && Banned(Text(state, which))) return REFUSE;
	// UI-253/254: a replacement discards the queue. Only an appended task inherits preceding slot changes.
	Upgraded projected = it->second;
	if (shifted) {
		for (const Command& c : Doors::Queue(*u)) {
			AB::Task prior;
			int32_t index;
			if (Task(c.GetID(), state.names.size(), prior, index)) state.Project(projected, prior, index);
		}
	}
	// The owner 2027-01-01 (playtest of 1291, item 21): an upgrade that needs another one is locked until that one is done, also behind it in the queue.
	const bool unlocked = kind != AB::Task::Install || state.Unlocked(it->second, which);
	if (unlocked && state.CanStart(projected, kind, which)) return 0;
	if (kind != AB::Task::Install) return REFUSE;
	LOG("[M1J] {\"tag\":\"upgrade_refused\",\"unit\":%d,\"frame\":%d,\"name\":\"%s\"}", id, gs->GetLuaSimFrame(), Text(state, which));
	return REFUSE;
}

// 10-096: a build order's target tab against the installed suite and, for a shifted order, the queue's reach
bool Abilities::BuildCommandAllowed(int32_t id, int32_t target, bool shifted) const {
	const auto it = state.units.find(id);
	if (it == state.units.end() || it->second.other) return true;
	const CUnit* u = Doors::Unit(id);
	if (u == nullptr) return true;
	const int32_t tab = BuildTabOf(target);
	if (tab <= 0) return true;
	const auto installed = [&](AB::Role role) {
		const int32_t name = state.values.roles[static_cast<size_t>(role)];
		return name != 0 && it->second.installed.count(name) != 0;
	};
	std::vector<int> steps;
	if (shifted) {
		std::array<int32_t, AB::SLOTS> slots = it->second.slots;
		for (const Command& c : Doors::Queue(*u)) {
			const int step = SuiteStep(state, it->second, c, slots);
			if (step != 0) steps.push_back(step);
		}
	}
	return AB::BuildTabAllowed(tab, AB::ReachTab(AB::SuiteTab(installed(AB::ENG2), installed(AB::ENG3)), steps));
}

// 10-096: a command unit's queue after a suite change: a build order past the reach at its place is dropped
// (PARITY:faf-re PruneQueuedCommandsInvalidatedByUpgradeChange)
void Abilities::PruneSuiteBuilds(const CUnit& u, const Upgraded& s) {
	if (u.commandAI == nullptr) return;
	const CCommandQueue& q = u.commandAI->commandQue;
	const auto installed = [&](AB::Role role) {
		const int32_t name = state.values.roles[static_cast<size_t>(role)];
		return name != 0 && s.installed.count(name) != 0;
	};
	const int32_t suite = AB::SuiteTab(installed(AB::ENG2), installed(AB::ENG3));
	std::array<int32_t, AB::SLOTS> slots = s.slots;
	std::vector<int> steps;
	std::vector<float> invalid;
	for (const auto& c : q) {
		const int32_t cmd = c.GetID();
		if (cmd < 0 && !AB::BuildTabAllowed(BuildTabOf(-cmd), AB::ReachTab(suite, steps))) {
			const UnitDef* target = unitDefHandler->GetUnitDefByID(-cmd);
			LOG("[M1] queued build of %s dropped for unit %d: beyond the engineering suite", target != nullptr ? target->name.c_str() : "?", u.id);
			invalid.push_back(static_cast<float>(c.GetTag()));
			continue;
		}
		const int step = SuiteStep(state, s, c, slots);
		if (step != 0) steps.push_back(step);
	}
	// The active builder owns a target and command state. Removing by tag
	// finishes a cancelled front once, without restarting valid tail orders.
	if (!invalid.empty())
		if (auto* live = Doors::Living(u.id)) Doors::Order(*live, CMD_REMOVE, invalid, SHIFT_KEY);
}

// R9: a builder guarding or repairing (11-034: or a drone given the repair of) the command unit
bool Abilities::Assists(int32_t b, const CUnit& u) const {
	const CUnit* x = Doors::Living(b);
	if (b == u.id || x == nullptr || x->beingBuilt || x->GetTransporter() != nullptr) return false;
	// 11-034: drones given the repair of the upgrading unit (its own pods, a station's) help as a guard does; the
	// engine ends a repair of a healthy unit at once, so the work given counts, not the queue
	// (PARITY:faf-re CUnitPodAssist: pods repair a host that is upgrading)
	const bool mends = state.Given(b, {CMD_REPAIR, static_cast<float>(u.id)}) || StationHelps(b, u.id);
	// an ally's builder helps too, paying its own part; station pods scan allies, so recheck in case of a transfer
	if (!Sides::Same(x->allyteam, u.allyteam)) return false;
	// Factory queues hold rally orders for future units.
	if (!x->unitDef->IsBuilderUnit() || x->unitDef->IsFactoryUnit()) return false;
	if (Core::Builders::RepairsInstall(Doors::Queue(*x), u.id, Doors::Building(*x), CMD_REPAIR)) return true;
	if (!x->unitDef->canAssist) return false;
	return Core::Builders::AssistsUpgrade(Doors::Queue(*x), u.id, mends, CMD_GUARD, CMD_MOVE, CMD_REPAIR);
}

// a builder stands where it can work on the unit: within its build distance of the body; a drone given the repair flies to it
bool Abilities::InAssistReach(const CUnit& b, const CUnit& u) const {
	const float dx = b.pos.x - u.pos.x, dz = b.pos.z - u.pos.z;
	if (state.Given(b.id, {CMD_REPAIR, static_cast<float>(u.id)})) return dx * dx + dz * dz <= HELPERS * HELPERS;
	return Core::Reach::Helps(dx, dz, b.unitDef->kt1ReachSide, u.unitDef->kt1ReachSide, b.unitDef->buildDistance,
		u.immobile ? u.buildeeRadius : u.buildeeRadius * 0.8f);   // as ExecuteGuard walks a guard up
}

// whether the builder may help this task now; while the unit is not paused it is marked as helping
bool Abilities::Joins(const CUnit& b, int32_t serial, bool paused) const {
	const CCommandQueue& q = Doors::Queue(b);
	const bool guards = !q.empty() && q.front().GetID() == CMD_GUARD;
	const float mark = static_cast<float>(serial);
	const bool joins = AB::HelpJoins(paused, guards, Doors::ParamOf(b, "cmd_helps_task", 0) == mark);
	if (joins && !paused)
		if (CUnit* live = Doors::Living(b.id)) Doors::Param(*live, "cmd_helps_task", mark);
	return joins;
}

// R9: who adds its build rate to the unit's install, each with its army
std::vector<Core::EconomyRules::Upgrade::TeamRate> Abilities::Helpers(const CUnit& u, int32_t serial, bool paused) const {
	std::vector<Core::EconomyRules::Upgrade::TeamRate> out;
	for (const int32_t b : Doors::InCylinder(u.pos.x, u.pos.z, HELPERS, Doors::NO_UNIT)) {
		const CUnit* x = Doors::Unit(b);
		if (x == nullptr || !Assists(b, u) || !InAssistReach(*x, u) || !Joins(*x, serial, paused)) continue;
		Core::EconomyRules::Upgrade::TeamRate h{x->team, Economy::Rate(Doors::Now(), b, x->unitDef->buildSpeed)};
		Economy::DiscountBuild(b, h.mass, h.energy);
		out.push_back(h);
	}
	return out;
}

// the step UpgradesFrame gives this install counts the builder's rate
bool Abilities::HelpsInstall(int32_t builder, int32_t id) const {
	const auto it = state.units.find(id);
	const CUnit* u = Doors::Living(id);
	const CUnit* b = Doors::Living(builder);
	if (it == state.units.end() || u == nullptr || b == nullptr || !it->second.task) return false;
	const TaskNow& t = *it->second.task;
	if (static_cast<AB::Task>(t.kind) != AB::Task::Install || !(u->speed.w < STILL)) return false;
	if (u->beingBuilt || u->GetTransporter() != nullptr) return false;
	const CCommandQueue& q = Doors::Queue(*u);
	const size_t at = !q.empty() && q.front().GetID() == CMD_WAIT ? 1 : 0;   // R6: paused, helpers go on
	if (q.size() <= at || static_cast<int32_t>(q.at(at).GetTag()) != t.tag) return false;
	return Assists(builder, *u) && InAssistReach(*b, *u) && Joins(*b, t.serial, at != 0);
}

// port 13-064: on the map, ground the unit's move class can use, no structure or prop in the way.
// PARITY:faf-re CUnitCallTeleport.cpp:83-179 (MO14): units do not count; the collision step pushes them apart after the jump
bool Abilities::CanLand(const CUnit& u, float x, float z) {
	const MoveDef* md = u.moveDef;
	if (!AB::LandingAxisFits(x, mapDims.mapx, md ? md->xsizeh : 0, md ? md->xsizeHi : 0, SQUARE_SIZE)
		|| !AB::LandingAxisFits(z, mapDims.mapy, md ? md->zsizeh : 0, md ? md->zsizeHi : 0, SQUARE_SIZE)) return false;
	if (!AB::LandingInBounds(Core::TerrainTypes::PathBounds(), x, z, md ? md->xsizeh : 0, md ? md->xsizeHi : 0,
		md ? md->zsizeh : 0, md ? md->zsizeHi : 0, SQUARE_SIZE)) return false;
	if (md == nullptr) return true;   // no move class (air): the bounds are the only rule
	const float3 pos(x, CGround::GetHeightReal(x, z), z);
	MoveTypes::CheckCollisionQuery query(md, pos);
	query.unit = &u;
	return md->TestMoveSquare(query, pos, ZeroVector);
}

void Abilities::Begin(int32_t f, int32_t id, Upgraded& s, int32_t cmd, int32_t tag, const float* params) {
	AB::Task kind;
	int32_t which;
	Task(cmd, state.names.size(), kind, which);
	CUnit* u = Doors::Unit(id);
	// A prior command may have been removed after admission. Recheck before charging for any task.
	if (!state.CanStart(s, kind, which) || (kind == AB::Task::Install && Banned(Text(state, which)))) {
		LOG("[M1] upgrade task %d dropped for unit %d at its start", cmd, id);
		Doors::Order(*u, CMD_REMOVE, {static_cast<float>(tag)});
		return;
	}
	TaskNow t;
	if (kind == AB::Task::Teleport) {   // MO14: the place is chosen now, before anything is paid; without one the order fails
		const AB::Landing land = AB::FindLanding(params[0], params[2], [u](float x, float z) { return CanLand(*u, x, z); });
		// PARITY:faf-re CUnitCallTeleport.cpp:624, 645-648: the script is handed the place found, so that one is tested and priced
		if (!land.found || !AB::GoalInPlay(Core::TerrainTypes::PathBounds(), land.x, land.z, mapDims.mapx * SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE, MU)) {
			LOG("[M1] teleport of unit %d to %.0f, %.0f refused: no place to land", id, params[0], params[2]);
			Doors::Order(*u, CMD_REMOVE, {static_cast<float>(tag)});
			return;
		}
		t.x = land.x; t.z = land.z; t.placed = true;
	}
	t.tag = tag;
	t.kind = static_cast<int32_t>(kind);
	t.serial = state.nextSerial++;
	const float me = static_cast<float>(id);
	const AB::Values& v = state.values;
	// Replacing a move can leave its navigator running under the new order.
	// Every task waits for the unit to stand still, a removal too (PARITY: EnhanceTask.lua:40-60; CMD-007 v4 R4, case K).
	if (u->moveType != nullptr && u->commandAI != nullptr) u->commandAI->StopMove();
	if (kind == AB::Task::Install) {
		const AB::Upgrade& up = *state.Find(s, which);
		t.name = which;
		t.work = up.work; t.mass = up.mass; t.energy = up.energy;
		Doors::Param(*u, "cmd_upgrading", 1, Doors::INLOS);
		Doors::Param(*u, "cmd_upgrade_progress", 0);   // leaves 18-067, 18-073: what allies are shown
		Doors::Param(*u, "cmd_upgrade_done", 0);
		LuaRulesParams::Param& named = u->modParams["cmd_upgrade_name"];
		named.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;
		named.value.emplace<std::string>(Text(state, which));
	} else if (kind == AB::Task::Remove) {
		t.slot = which;
		t.work = state.RemovalWork(s, which); t.mass = v.removeMass; t.energy = v.removeEnergy;
	} else {   // CMD-008 v4 R5: cost and time from the distance in map units
		// PARITY:lua shared/teleport.lua:43, 60: VDist3 from where the unit stands now to the place found (the queue counts in the UI's price only)
		const float d = AB::JumpDistance(u->pos.x, u->pos.y, u->pos.z, t.x, CGround::GetHeightReal(t.x, t.z), t.z) / MU;
		t.energy = std::min(v.flat + v.kE * math::pow(d, v.exponent), v.capE);
		t.time = std::min(v.delay + v.kT * math::pow(d, v.exponent), v.capT);
		LOG("[M1J] {\"tag\":\"teleport_start\",\"unit\":%d,\"frame\":%d,\"d_mu\":%.3f,\"energy\":%.3f,\"time\":%.3f}", id, f, d, t.energy, t.time);
		Note("teleport_start", {me, u->pos.x, u->pos.z, t.x, t.z, t.time});
	}
	s.task = t;
	u->kt1TaskHold = AB::HoldsStill(kind, !s.other);
	// port 23-001: the task's start one-shot and lane (an install or removal is an enhancement)
	if (kind == AB::Task::Teleport) {
		Cues::Raise("teleport_start", id);
		Cues::UnitLoop(id, Core::Cues::LANE_TELEPORT, true);
	} else {
		Cues::Raise("enhance_start", id);
		Cues::UnitLoop(id, Core::Cues::LANE_ENHANCE, true);
	}
	LOG("[M1J] {\"tag\":\"task_start\",\"unit\":%d,\"frame\":%d,\"kind\":\"%s\",\"name\":\"%s\"}", id, f, KINDS[t.kind], Of(state, t));
}

void Abilities::Cancel(int32_t f, int32_t id, Upgraded& s, const char* reason) {   // no refund (CMD-007, EV-18)
	const TaskNow t = *s.task;
	LOG("[M1J] {\"tag\":\"task_cancelled\",\"unit\":%d,\"frame\":%d,\"kind\":\"%s\",\"name\":\"%s\",\"progress\":%.6f,\"spent_mass\":%.3f,\"spent_energy\":%.3f,\"why\":\"%s\"}",
		id, f, KINDS[t.kind], Of(state, t), t.progress, t.spentM, t.spentE, reason);
	s.task.reset();
	// port 23-001: a cancelled task fails its one-shot and loses its lane
	if (static_cast<AB::Task>(t.kind) == AB::Task::Teleport) {
		Cues::Raise("teleport_fail", id);
		Cues::UnitLoop(id, Core::Cues::LANE_TELEPORT, false);
	} else {
		Cues::Raise("enhance_fail", id);
		Cues::UnitLoop(id, Core::Cues::LANE_ENHANCE, false);
	}
	if (CUnit* u = Doors::Unit(id)) {
		u->kt1TaskHold = false;
		Doors::Param(*u, "cmd_upgrading", 0, Doors::INLOS);
		if (static_cast<AB::Task>(t.kind) == AB::Task::Install) Doors::Param(*u, "cmd_upgrade_progress", 0);
	}
	if (static_cast<AB::Task>(t.kind) == AB::Task::Teleport) Note("teleport_cancel", {static_cast<float>(id)});
}

namespace {
// DS-000260: the arrival's blast at the unit's new place, as the silo's split warhead deals its own
struct Arrival {
	CUnit& by;
	const float3 at;
	const float radius, damage, fell;
	const Doors::Reached reached;

	Arrival(CUnit& u, float r, float amount, float fellReach)
		: by(u), at(u.pos), radius(r), damage(amount), fell(fellReach), reached(Doors::InBlast(at.x, at.y, at.z, r)) {}

	int32_t Shield() const {
		const float pos[3] = {at.x, at.y, at.z};
		return ShieldsApi::Blast(pos, radius, damage, Core::Shields::EVERY_ARMY, by.id);
	}
	const std::vector<int32_t>& Units() const { return reached.units; }
	const std::vector<int32_t>& Features() const { return reached.features; }
	float Shelter(int32_t blast, int32_t id) const { return ShieldsApi::Shelter(blast, id, damage); }
	void Unit(int32_t id, float left) const {
		CUnit* hit = Doors::Living(id);
		if (hit == nullptr) return;
		const Core::Damage::AreaHit area(id);
		Doors::Damage(*hit, left, &by);
		LOG("[M1J] {\"tag\":\"teleport_hit\",\"unit\":%d,\"victim\":%d,\"frame\":%d,\"damage\":%g}", by.id, id, gs->GetLuaSimFrame(), left);
	}
	void Feature(int32_t id) const {
		CFeature* t = featureHandler.GetFeature(id);   // an earlier one's fall may have removed it
		if (t != nullptr) t->DoDamage(DamageArray(damage), ZeroVector, &by, Doors::NO_UNIT, Doors::NO_UNIT);   // KT1 lint: allow direct-write no check mode
	}
	void Fell() const {
		if (PlantFall* trees = PlantFall::Find()) trees->Push(at.x, at.z, fell, gs->GetLuaSimFrame());
	}
};
}

bool Abilities::Teleport(int32_t id, const TaskNow& t) {
	const AB::Values& v = state.values;
	CUnit* u = Doors::Unit(id);
	const float me = static_cast<float>(id);
	if (u == nullptr || u->isDead) return false;
	const AB::Landing land = AB::EndLanding(t.placed, t.x, t.z, [u](float x, float z) { return CanLand(*u, x, z); });
	if (!land.found) return false;
	const float lx = land.x, lz = land.z;
	Note("teleport_jump", {me, u->pos.x, u->pos.z, lx, lz, v.arrivalRadius});
	Doors::Place(*u, lx, lz);
	LOG("[M1] unit %d teleported to %.0f, %.0f, frame %d", id, lx, lz, gs->GetLuaSimFrame());
	AB::Arrive(id, v.arrivalDamage, Arrival(*u, v.arrivalRadius, v.arrivalDamage, AB::ARRIVAL_FELL_MU * MU));   // CMD-008 v5 R5: own units included
	return true;
}

void Abilities::Complete(int32_t id, Upgraded& s) {
	const TaskNow t = *s.task;
	const int32_t f = gs->GetLuaSimFrame();
	if (static_cast<AB::Task>(t.kind) == AB::Task::Install) {
		state.Install(s, *state.Find(s, t.name));
		PublishSlots(id, s);
		if (CUnit* done = Doors::Unit(id)) Doors::Param(*done, "cmd_upgrade_done", 1);
		LOG("[M1] upgrade %s installed on unit %d, frame %d", Text(state, t.name), id, f);
	} else if (static_cast<AB::Task>(t.kind) == AB::Task::Remove) {
		const int32_t cur = s.slots[static_cast<size_t>(t.slot)];
		if (const AB::Upgrade* up = state.Find(s, cur)) state.Empty(s, *up);
		s.slots[static_cast<size_t>(t.slot)] = 0;
		PublishSlots(id, s);
		LOG("[M1] slot %s emptied on unit %d (removed %s), frame %d", SLOT_NAMES[t.slot], id, Text(state, cur), f);
	} else {
		if (!Teleport(id, t)) {
			Cancel(f, id, s, "no free landing");
			if (CUnit* live = Doors::Living(id)) Doors::Order(*live, CMD_REMOVE, {static_cast<float>(t.tag)});
			return;
		}
		if (state.units.count(id) == 0) return;   // the arrival's damage came back to it
	}
	LOG("[M1J] {\"tag\":\"task_done\",\"unit\":%d,\"frame\":%d,\"kind\":\"%s\",\"name\":\"%s\"}", id, f, KINDS[t.kind], Of(state, t));
	Effects(id, s);
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	Doors::Order(*u, CMD_REMOVE, {static_cast<float>(t.tag)});
	// port 23-001: the task's end one-shot and lane off (a teleport's after Teleport() has placed the unit)
	if (static_cast<AB::Task>(t.kind) == AB::Task::Teleport) {
		Cues::Raise("teleport_end", id);
		Cues::UnitLoop(id, Core::Cues::LANE_TELEPORT, false);
	} else {
		Cues::Raise("enhance_end", id);
		Cues::UnitLoop(id, Core::Cues::LANE_ENHANCE, false);
	}
	s.task.reset();
	u->kt1TaskHold = false;
	Doors::Param(*u, "cmd_upgrading", 0, Doors::INLOS);
}

void Abilities::Progress(int32_t id, int32_t serial, float dp, float factor) {
	const auto it = state.units.find(id);
	if (it == state.units.end() || !it->second.task || it->second.task->serial != serial) return;
	TaskNow& t = *it->second.task;
	const bool teleport = static_cast<AB::Task>(t.kind) == AB::Task::Teleport;
	float counted = dp * factor;
	if (teleport) counted = AB::TeleportGrant(t, dp, factor);
	else t.pend = t.pend - dp;
	if (Doors::Living(id) == nullptr) return;   // review 2026-11-25 #2: a settle after the death
	const float step = dp * factor;
	t.spentM = t.spentM + t.mass * step;
	t.spentE = t.spentE + t.energy * step;
	t.progress = std::min(1.0f, t.progress + counted);
	if (static_cast<AB::Task>(t.kind) == AB::Task::Install)
		if (CUnit* u = Doors::Unit(id)) Doors::Param(*u, "cmd_upgrade_progress", t.progress);
	if (t.progress >= 1 - AB::DONE) Complete(id, it->second);   // R8: full effect at 1
}

void Abilities::StepTask(int32_t id, Upgraded& s, const std::map<int32_t, float>& fixed, bool paused) {
	TaskNow& t = *s.task;
	const CUnit* u = Doors::Unit(id);
	if (!(u->speed.w < STILL)) return;   // R4: progress only once stationary
	const auto fx = fixed.find(s.team);   // a fixed-time army: that long, free
	const bool teleport = static_cast<AB::Task>(t.kind) == AB::Task::Teleport;
	if (paused && !teleport && fx != fixed.end()) return;   // a fixed-time army's own clock stops with its pause
	float dp;
	std::vector<Core::EconomyRules::Upgrade::TeamRate> helpers;
	float own = 0;
	if (teleport) dp = AB::TeleportAsk(t, FPS);
	else if (fx != fixed.end()) dp = static_cast<AB::Task>(t.kind) == AB::Task::Remove ? 1.0f : 1 / (fx->second * FPS);   // a removal at once
	else {   // R4, R9; CMD-007 R7: the shared removal work is done in one step
		own = paused ? 0.0f : Economy::Rate(Doors::Now(), id, s.rate);   // paused, the helpers alone
		helpers = Helpers(*u, t.serial, paused);
		float rate = own;
		for (const auto& h : helpers) rate += h.rate;
		dp = AB::WorkStep(rate, t.work, FPS);
		// God Mode: an enhancement takes that long, at the normal cost; with nobody at work it still waits
		const float quick = Doors::BuildSeconds(s.team);
		if (quick > 0 && dp > 0 && static_cast<AB::Task>(t.kind) == AB::Task::Install) dp = 1 / (quick * FPS);
	}
	if (!teleport) dp = std::min(dp, 1 - t.progress - t.pend);               // SIM-RATE-001 R9
	if (!(dp > AB::LEAST)) return;
	t.pend = t.pend + dp;
	if (fx != fixed.end() && !teleport) { Progress(id, t.serial, dp, 1); return; }
	const bool free = fx != fixed.end();                       // GG.Eco.Request: pays nothing
	if (free || teleport) {
		Request({static_cast<int32_t>(AB::AskKind::Task), id, t.serial, 0, dp}, s.team, free ? 0.0f : t.mass * dp, free ? 0.0f : t.energy * dp);
		return;
	}
	// each army helping pays its rate's part of the step; a grant may complete the task, so nothing reads it after the loop
	const float mass = t.mass, energy = t.energy;
	const int32_t serial = t.serial;
	float fm = 1, fe = 1;
	Economy::DiscountBuild(id, fm, fe);
	for (const auto& p : Core::EconomyRules::Upgrade::PartsByTeam(s.team, own, helpers, dp, fm, fe))
		Request({static_cast<int32_t>(AB::AskKind::Task), id, serial, 0, p.part}, p.team, mass * p.part * p.mass, energy * p.part * p.energy);
}

// the front order decides what runs (R4, R6); a wait in front of it pauses it (R6)
void Abilities::UpgradesFrame(int32_t f, const std::map<int32_t, float>& fixed) {
	std::vector<int32_t> ids;
	for (const auto& [id, s] : state.units) ids.push_back(id);
	for (const int32_t id : ids) {
		const auto it = state.units.find(id);
		const CUnit* u = Doors::Living(id);
		if (it == state.units.end() || u == nullptr) continue;
		Upgraded& s = it->second;
		if (!s.presetPending.empty()) {   // CMD-007 v3: stashed at UnitFinished, applied here, a tick later, for free
			const std::vector<int32_t> pending = s.presetPending;
			s.presetPending.clear();
			int32_t banned = 0;
			for (const int32_t name : pending) {
				std::set<int32_t> seen;
				for (int32_t cur = name; cur != 0 && seen.insert(cur).second; ) {
					if (Banned(Text(state, cur))) { banned = cur; break; }
					const AB::Upgrade* up = state.Find(s, cur);
					cur = up != nullptr ? up->requires_ : 0;
				}
				if (banned != 0) break;
			}
			if (banned != 0) {
				LOG("[M1J] {\"tag\":\"preset_refused\",\"unit\":%d,\"frame\":%d,\"name\":\"%s\"}", id, gs->GetLuaSimFrame(), Text(state, banned));
			} else {
				AB::Def presetDef;
				presetDef.preset = pending;
				if (AB::InstallPreset(state, s, presetDef) != 0) { PublishSlots(id, s); Effects(id, s); }
				else LOG("[M1J] {\"tag\":\"preset_refused\",\"unit\":%d,\"frame\":%d,\"name\":\"%s\"}", id, gs->GetLuaSimFrame(), Text(state, pending.front()));
			}
			if (state.units.count(id) == 0) continue;
		}
		if (!s.other) {   // 11-130: the approach follows the layer and the fitted upgrades
			PruneSuiteBuilds(*u, s);   // 10-096: a queued build past the suite's reach goes
			if (!state.units.contains(id) || Doors::Living(id) != u) continue;
			const float approach = AB::ApproachRange(AB::EffectsOf(state, s), CGround::GetHeightReal(u->pos) < 0.0f);
			if (approach != s.approachRange) {
				s.approachRange = approach;
				if (approach > 0.0f)
					if (CUnit* live = Doors::Unit(id)) live->maxRange = approach;   // KT1 lint: allow direct-write the rule has no check mode
			}
		}
		const CCommandQueue& q = Doors::Queue(*u);
		AB::Task kind;
		int32_t which;
		const size_t names = state.names.size();
		const bool first = !q.empty() && Task(q.front().GetID(), names, kind, which);
		const bool paused = !first && q.size() > 1 && q.front().GetID() == CMD_WAIT && Task(q.at(1).GetID(), names, kind, which);
		int32_t cmd = 0, tag = 0;
		std::array<float, 3> params{};   // DESIGN: x, y, z
		if (first || paused) {
			const Command& c = first ? q.front() : q.at(1);
			cmd = c.GetID();
			tag = static_cast<int32_t>(c.GetTag());
			for (size_t k = 0; k < params.size() && k < c.GetNumParams(); ++k) params[k] = c.GetParam(static_cast<unsigned>(k));
		}
		// Transport leaves the task at the front. Preserve its tag and progress but do not activate it, charge the player or move a passenger independently.
		// 13-095: orders accepted during the pod descent are reissued on landing
		// with new tags. Starting early would spend resources twice.
		const bool arriving = first && u->UsingScriptMoveType() && Doors::ParamOf(*u, "cmd_arriving", 0) != 0;
		const auto plan = AB::PlanTask(s.task.has_value(), first, paused, s.task && tag == s.task->tag,
			arriving || u->beingBuilt || u->GetTransporter() != nullptr);   // RR-6: a stun does not hold it (PARITY:lua EnhanceTask.lua:69-88, a pause alone does)
		if (plan.cancel) Cancel(f, id, s);
		if (plan.begin && cmd == TELEPORT && (q.front().GetNumParams() < params.size()
			|| !std::isfinite(params[0]) || !std::isfinite(params[2]))) {
			if (CUnit* live = Doors::Living(id)) Doors::Order(*live, CMD_REMOVE, {static_cast<float>(tag)});
			continue;
		}
		if (plan.begin) {
			Begin(f, id, s, cmd, tag, params.data());
		}
		if (plan.step && s.task) StepTask(id, s, fixed, paused);
	}
}

// 13-049 / 13-010: a fitted regen aura buffs allied mobile units near the command unit every period (REPLACE: a new
// pulse restarts the buff); a buff raises max health by its share (no fill) and heals each frame until it ends
void Abilities::AurasFrame(int32_t f) {
	const auto setMax = [](CUnit& u, float delta) {
		u.maxHealth = std::max(0.1f, u.maxHealth + delta);   // KT1 lint: allow direct-write the rule has no check mode
		if (u.health > u.maxHealth) Doors::Health(u, u.maxHealth);
	};
	const int32_t adv = state.extraRoles[AB::AURA_ADV], base = state.extraRoles[AB::AURA];
	constexpr int privateLos = LuaRulesParams::RULESPARAMLOS_PRIVATE;
	for (const auto& [id, s] : state.units) {
		if (s.other) continue;
		CUnit* src = Doors::Living(id);
		if (src == nullptr || src->beingBuilt) continue;
		const bool advanced = adv != 0 && s.installed.contains(adv);
		const int grade = advanced ? 2 : (base != 0 && s.installed.contains(base) ? 1 : 0);
		const int prior = static_cast<int>(Doors::ParamOf(*src, "kt1_aura_grade", 0));
		if (prior != grade) Doors::Param(*src, "kt1_aura_grade", static_cast<float>(grade), privateLos);
		if (grade == 0 || !AB::AuraDue(f, static_cast<int>(Doors::ParamOf(*src, "kt1_aura_next", 0)), prior, grade)) continue;
		Doors::Param(*src, "kt1_aura_next", static_cast<float>(f + AB::PulseInterval()), privateLos);
		const auto& d = advanced ? AB::ADVANCED_REGEN_AURA : AB::REGEN_AURA;
		std::vector<int32_t> near = Doors::InCylinder(src->pos.x, src->pos.z, AB::AuraRadius(d, MU));
		std::sort(near.begin(), near.end());
		for (const int32_t t : near) {
			CUnit* u = Doors::Living(t);
			if (t == id || u == nullptr || u->beingBuilt || !teamHandler.AlliedTeams(src->team, u->team)) continue;
			if (u->unitDef->IsImmobileUnit()) continue;
			// PARITY:XSL0001_unit.bp:285,471 UnitCategory: units built by a factory, a gate or an engineer, so no commander and no
			// energy being
			if (DefParams::Is(*u->unitDef, "command_unit", "1") || DefParams::Is(*u->unitDef, "mch_no_gift", "1")) continue;
			// nor a drone (UEA0001, UEA0003, XEA3204 have none of those categories)
			if (DefParams::Is(*u->unitDef, "spc_eng_drone", "1") || DefParams::Text(*u->unitDef, "parity_code").starts_with("T0-AIR-POD-")
				|| DefParams::Text(*u->unitDef, "parity_code").starts_with("T3-AIR-DRONE-")) continue;
			if (!AB::AuraReaches(DefParams::Text(*u->unitDef, "eco_code"))) continue;
			if (!AB::AuraAccepted(f, static_cast<int>(Doors::ParamOf(*u, "kt1_advanced_aura_until", 0)), advanced)) continue;
			const float tier = DefParams::Num(*u->unitDef, "tier").value_or(DefParams::Num(*u->unitDef, "techlevel").value_or(1.0f));
			const AB::Tech tech = AB::TechOfTier(tier, DefParams::Is(*u->unitDef, "icon_cmd", "support"));   // PARITY:Blueprints.lua:883-886 a deputy is SUBCOMMANDER
			AB::AuraBuff& b = state.auras[t];
			setMax(*u, AB::AuraHealthDelta(u->maxHealth, b.added, d.healthMult));
			const float baseRegen = u->unitDef->autoHeal / (UNIT_SLOWUPDATE_RATE * INV_GAME_SPEED);   // hp/s the unit already heals
			b.regen = AB::RegenFromField(d, u->unitDef->health, tech, baseRegen);
			b.until = f + AB::AuraDuration();
			if (advanced) Doors::Param(*u, "kt1_advanced_aura_until", static_cast<float>(b.until), privateLos);
		}
	}
	for (auto it = state.auras.begin(); it != state.auras.end(); ) {
		CUnit* u = Doors::Unit(it->first);
		if (u == nullptr || u->isDead) { it = state.auras.erase(it); continue; }
		if (f >= it->second.until) {   // the buff ends: its max health goes
			setMax(*u, AB::AuraHealthDelta(u->maxHealth, it->second.added, 1.0f));
			it = state.auras.erase(it);
			continue;
		}
		const float hp = AB::AuraHealed(u->health, u->maxHealth, it->second.regen, FPS);
		if (hp != u->health) Doors::Health(*u, hp);
		++it;
	}
}

// installs or removes an upgrade's effects at once, without the task (tests)
void Abilities::Now(int32_t id, int32_t name, bool remove) {
	const auto it = state.units.find(id);
	const AB::Upgrade* up = it != state.units.end() ? state.Find(it->second, name) : nullptr;
	if (up == nullptr) return;
	Upgraded& s = it->second;
	if (remove) {
		state.Empty(s, *up);
		s.slots[static_cast<size_t>(up->slot)] = 0;
	} else {
		state.Install(s, *up);
		if (up->requires_ != 0) s.installed.insert(up->requires_);
	}
	PublishSlots(id, s);
	Effects(id, s);
}

} // namespace KT1
