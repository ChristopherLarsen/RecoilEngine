/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: CueSim.h. Movement is looked at every step with the unit pass's move step, else one share of the units a
// step; build loops once per check period; shots and impacts come from the sim events.
// The build-beam rule is gamedata/fx_build_logic.lua BeamOn.

#include "CueSim.h"

#include <cmath>
#include <string>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Cues/CueEvents.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/SimEvents.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1::Cues {
namespace {

using Core::SimHost::Event;
using Core::SimHost::EventType;
namespace Cue = Core::Cues;

constexpr float RANGE_SLACK = 24.0f;   // DESIGN: elmos beyond build distance plus target radius still at work (fx_build_logic.lua)

int CheckKeyOf(float v) { return static_cast<int>(std::floor(v * CHECK_GRID)); }

CueSim* active = nullptr;

// one answer per value the manager reads (snd_events answers the same names): x under the cue's own name
void CheckCue(const std::string& cue, const Subject& s) {
	const auto answer = [&s](const std::string& what, float value) {
		Check::Native(NAME, what.c_str(), s.unit, CheckKeyOf(s.pos.x), CheckKeyOf(s.pos.z), value);
	};
	answer(cue, s.pos.x);
	answer(cue + "/y", s.pos.y);
	answer(cue + "/team", static_cast<float>(s.team));
	answer(cue + "/def", static_cast<float>(s.def));
	answer(cue + "/weapon", static_cast<float>(s.weapon));
	answer(cue + "/variant", static_cast<float>(s.variant.size()));
}

// as snd_events: with the unit pass's move step on (mod option unitpass_move), starts and stops come every step, from the
// speed the last unit update left; without it the gadget looked at one share of the units a step
bool MovesEveryStep() {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find("unitpass_move");
	return it != options.end() && it->second == "1";   // DESIGN: the option's value for on, as the unit pass reads it
}

std::string ClassOf(const UnitDef* def) {
	if (def == nullptr) return {};
	const auto it = def->customParams.find("unit_class");
	return it == def->customParams.end() ? std::string() : std::string(it->second.c_str());
}

// the target of a repair, reclaim or capture order; nullptr: none in the world
const CSolidObject* OrderTarget(const Command& c) {
	const int cmd = c.GetID();
	if (cmd != CMD_RECLAIM && cmd != CMD_REPAIR && cmd != CMD_CAPTURE) return nullptr;
	if (c.GetNumParams() != 1) return nullptr;   // an area order: no single target yet
	const int id = static_cast<int>(c.GetParam(0));
	const int maxUnits = static_cast<int>(unitHandler.MaxUnits());
	if (cmd == CMD_RECLAIM && id >= maxUnits) return featureHandler.GetFeature(id - maxUnits);
	return (id >= 0 && id < maxUnits) ? unitHandler.GetUnit(id) : nullptr;
}

// the queue Spring.GetUnitCurrentCommand reads: a factory's is the orders for its new units
const CCommandQueue* CurrentQueue(const CUnit* u) {
	if (u->commandAI == nullptr) return nullptr;
	const CFactoryCAI* factory = dynamic_cast<const CFactoryCAI*>(u->commandAI);
	return factory == nullptr ? &u->commandAI->commandQue : &factory->newUnitCommands;
}

bool BeamOn(const CUnit* u) {
	const CBuilder* builder = dynamic_cast<const CBuilder*>(u);
	if (builder != nullptr && builder->curBuild != nullptr) return true;
	const CFactory* factory = dynamic_cast<const CFactory*>(u);
	if (factory != nullptr && factory->curBuild != nullptr) return true;
	const CCommandQueue* queue = CurrentQueue(u);
	if (queue == nullptr || queue->empty()) return false;
	const CSolidObject* target = OrderTarget(queue->front());
	if (target == nullptr) return false;
	const float dx = target->pos.x - u->pos.x, dz = target->pos.z - u->pos.z;
	return std::sqrt(dx * dx + dz * dz) <= u->unitDef->buildDistance + target->radius + RANGE_SLACK;
}

} // namespace

CueSim* ActiveSim() { return active; }
void SetActiveSim(CueSim* sim) { active = sim; }

Subject Of(const CUnit* u) {
	Subject s;
	s.unit = u->id;
	s.def = u->unitDef->id;
	s.team = u->team;
	s.pos = u->pos;
	return s;
}

void CueSim::Init(const Cue::CueConfig& cfg, int maxUnits, int weaponDefs) {
	config = cfg;
	params = Cue::MakeParams(config);
	if (MovesEveryStep()) params.moveCheckSteps = 1;
	logSent = CGameSetup::GetModOptions().count("cue_log") != 0;   // DESIGN: set for a proof run only
	state.Init(maxUnits, weaponDefs, config);
	ids.reserve(maxUnits);
	moves.clear();
	moves.reserve(maxUnits);
}

void CueSim::Step(const SimContext& c) {
	check = c.check;
	Track(c);
	state.log.clear();                 // the log holds one step
	Cue::BeginStep(state, params, c.frame);
	moves.clear();
	Moves(c.frame);
	// DESIGN: not at step 0, where the start gadgets are still giving the first orders (as snd_events)
	loopsDue = c.frame > 0 && c.frame % params.buildCheckSteps == 0;
}

void CueSim::Track(const SimContext& c) {
	c.events.ForEachRaised([this](const Event& e) {
		if (e.type == EventType::UnitDestroyed) {
			Forget(e.id);
			return;
		}
		const CUnit* u = unitHandler.GetUnit(e.id);
		if (e.type != EventType::UnitCreated || u == nullptr) return;
		const UnitDef* d = u->unitDef;
		state.AddUnit(e.id, {d->speed > 0.0f && !d->IsBuildingUnit(), false, d->IsBuilderUnit()});
	});
}

// a unit that left: its loop stops in the step it died, as in the gadget's UnitDestroyed
void CueSim::Forget(int unit) {
	if (state.RemoveUnit(unit)) Loop(unit, false);
}

void CueSim::Moves(int step) {   // KT1 hot
	const auto live = state.units.AscendingIds();
	ids.assign(live.begin(), live.end());
	for (const int id : ids) {
		if (!Cue::MoveDue(params, id, step) || state.mobile[state.units.SlotOf(id)] == 0) continue;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr) continue;
		const bool moving = u->speed.w > params.movingSpeed;
		if (!Cue::MoveChanged(state, id, moving)) continue;
		moves.push_back({Of(u), moving});
	}
}

void CueSim::FlushMoves() {   // KT1 hot
	Drain();   // blasts other gadgets set off in their GameFrame take their place first, as in the gadget
	for (const Move& m : moves) {
		const CUnit* u = unitHandler.GetUnit(m.subject.unit);
		if (u == nullptr || u->isDead) continue;   // killed by an earlier GameFrame handler: the gadget raised nothing
		Trigger(m.moving ? "move_start" : "move_stop", m.subject, ClassOf(u->unitDef), {});
	}
	moves.clear();
	if (loopsDue) Loops();             // after the other gadgets' GameFrame, as the gadget read them
	loopsDue = false;
}

void CueSim::Loops() {   // KT1 hot
	const auto live = state.units.AscendingIds();
	ids.assign(live.begin(), live.end());
	for (const int id : ids) {
		if (state.builder[state.units.SlotOf(id)] == 0) continue;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->isDead) continue;   // killed by an earlier GameFrame handler: Forget stops its loop
		const bool on = BeamOn(u);
		if (Cue::LoopChanged(state, id, on)) Loop(id, on);
	}
}

void CueSim::Events(const SimContext& c) {
	check = c.check;
	Drain();
}

void CueSim::Drain() {   // KT1 hot
	if (shots < 0) return;
	SimEvents::Take(shots).ForEachRaised([this](const Event& e) {
		if (e.type == EventType::UnitDestroyed) Forget(e.id);
		else if (e.type == EventType::ProjectileCreated) Fired(e);
		else if (e.type == EventType::Explosion) Hit(e);
	});
}

void CueSim::Spend() {
	if (!check) return;
	Drain();
	// the gadget answers 1 for every cue it sent: a 0 here is a step where the engine's limit was already full
	Check::Native(NAME, "spend", 0, 0, 0, Cue::Admit(state) ? 1.0f : 0.0f);
}

void CueSim::Fired(const Event& e) {   // KT1 hot
	if (e.def < 0 || e.other < 0) return;
	const CUnit* owner = unitHandler.GetUnit(e.other);
	if (owner == nullptr) return;
	const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(e.def);
	if (wd == nullptr) return;
	Subject s = Of(owner);
	s.weapon = e.def;
	s.pos = float3(e.pos[0], e.pos[1], e.pos[2]);
	Trigger("ProjectileCreated", s, ClassOf(owner->unitDef), wd->name);
}

void CueSim::Hit(const Event& e) {   // KT1 hot
	const WeaponDef* wd = e.def < 0 ? nullptr : weaponDefHandler->GetWeaponDefByID(e.def);
	if (wd == nullptr) return;
	if (config.beam_weapon_type == wd->type.c_str() && !Cue::BeamAdmit(state, params, e.def)) return;
	const CUnit* owner = e.other < 0 ? nullptr : unitHandler.GetUnit(e.other);
	Subject s;                          // an impact is at a point: no unit, no def
	s.team = owner == nullptr ? 0 : owner->team;
	s.weapon = e.def;
	s.pos = float3(e.pos[0], e.pos[1], e.pos[2]);
	Trigger("Explosion", s, {}, wd->name);
}

// A row filtered by the viewer's relation cannot be decided in the sim; such rows raise nothing (rule doc).
void CueSim::Trigger(std::string_view on, const Subject& subject, std::string_view unitClass, std::string_view weapon) {
	for (size_t i = 0; i < config.rows.size(); ++i) {
		const Cue::CueRow& row = config.rows[i];
		if (!Cue::RowMatches(row, on, unitClass, weapon, Core::TeamRelation::Any)) continue;
		if (!Cue::RowAdmit(state, config, static_cast<int32_t>(i))) continue;
		Subject s = subject;
		s.variant = row.variant;
		Send(row.cue, s);
	}
}

bool CueSim::Send(std::string_view cue, const Subject& subject) {
	if (!Cue::Admit(state)) return false;
	if (logSent && !check)   // proof: the cues the limit let through, as snd_events logs them
		LOG("[CUE] f=%d %.*s u=%d x=%.2f z=%.2f", gs->frameNum, static_cast<int>(cue.size()), cue.data(), subject.unit,
		    subject.pos.x, subject.pos.z);
	Emit(cue, subject);
	return true;
}

void CueSim::Emit(std::string_view cue, const Subject& s) {
	const float pos[3] = {s.pos.x, s.pos.y, s.pos.z};
	Cue::Log(state, s.unit, Cue::CueId(state, cue), pos);
	if (check) {
		// keyed by unit and place: one step holds many impacts, and one unit many shots
		CheckCue(std::string(cue), s);
		return;
	}
	Cue::CueEvent e;
	e.unit = s.unit;
	e.def = s.def;
	e.team = s.team;
	e.weapon = s.weapon;
	for (int i = 0; i < 3; ++i) e.pos[i] = pos[i];   // DESIGN: x, y, z
	Cue::SetName(e.cue, cue);
	Cue::SetName(e.variant, s.variant);
	DisplayEvents::Send(e);
}

void CueSim::Loop(int unit, bool on) {
	if (check) {
		Check::Native(NAME, "loop", unit, 0, 0, on ? 1.0f : 0.0f);
		return;
	}
	Cue::CueLoopEvent e;
	e.unit = unit;
	e.on = on ? 1 : 0;
	DisplayEvents::Send(e);
}

} // namespace KT1::Cues
