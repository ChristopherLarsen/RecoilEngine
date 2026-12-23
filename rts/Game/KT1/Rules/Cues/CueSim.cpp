/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: CueSim.h. Movement is looked at every step with the unit pass's move step, else one share of the units a
// step; build loops once per check period; shots and impacts come from the engine's call-ins.
// The build-beam rule is gamedata/fx_build_logic.lua BeamOn.

#include "Sim/Units/SupComUnitState.h"
#include "CueSim.h"
#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Sounds/Classify.h"   // KT1 lint: allow sim-draw-include weapon variant, the draw side's twin (Host/SoundReads.cpp Weapon)
#include "Map/Ground.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>

#include "Game/GameHelper.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Audio/Cues/CueAudio.h"   // KT1 lint: allow sim-draw-include cue delivery
#include "Game/KT1/Core/Cues/CueEvents.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Core/Cues/CueSave.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Lua/LuaHandle.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"

namespace KT1::Cues {
namespace {

namespace Cue = Core::Cues;

constexpr float RANGE_SLACK = 24.0f;   // DESIGN: elmos beyond build distance plus target radius still at work (fx_build_logic.lua)

int CheckKeyOf(float v) { return static_cast<int>(std::floor(v * CHECK_GRID)); }

CueSim* active = nullptr;

// DESIGN: after LuaRules, so a cue a gadget raises inside the same call-in, and an explosion nested in it, come first
constexpr int CLIENT_ORDER = LUA_HANDLE_ORDER_RULES + 5;

class CueClient final : public CEventClient {
public:
	explicit CueClient(CueSim& s) : CEventClient("[KT1Cues]", CLIENT_ORDER, true), sim(s) {}
	bool WantsEvent(const std::string& name) override {
		return name == "ProjectileCreated" || name == "Explosion" || name == "UnitCreated" || name == "UnitDestroyed";
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void ProjectileCreated(const CProjectile* p) override {
		if (!p->weapon) return;
		const WeaponDef* wd = static_cast<const CWeaponProjectile*>(p)->GetWeaponDef();
		if (wd == nullptr) return;
		sim.Shot(wd->id, static_cast<int>(p->GetOwnerID()), p->pos);
		const auto it = wd->customParams.find("snd_water_cross");
		if (it != wd->customParams.end() && (it->second == "1" || it->second == "true")) sim.Track(p->id, wd->id);
	}
	bool Explosion(int weaponDefID, const WeaponDef*, const CExplosionParams& params) override {
		sim.Impact(weaponDefID, params.owner, params.pos, params.hitObject.HasStored<CUnit>());
		return false;   // never claims the explosion's effects
	}
	// the gadget never heard of a fake unit
	void UnitCreated(const CUnit* u, const CUnit* builder) override {
		if (Fakes::Is(u)) return;
		sim.Created(u);
		if (builder != nullptr) sim.Builds(builder, u->id);
	}
	void UnitDestroyed(const CUnit* u, const CUnit*, int) override { sim.Forget(u->id); }

private:
	CueSim& sim;
};

// Not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit.
CueClient* client = nullptr;

// one answer per value the manager reads (snd_events answers the same names): x under the cue's own name
void CheckCue(const std::string& cue, const Subject& s) {
	const auto answer = [&s](const std::string& what, float value) {
		Check::Native(NAME, what.c_str(), Core::Cues::LogUnit(s.unit), CheckKeyOf(s.pos.x), CheckKeyOf(s.pos.z), value);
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

// a weapon def opt-in (customParams snd_fire_underwater, snd_barrel)
bool CustomOn(const WeaponDef* wd, const char* key) {
	if (wd == nullptr) return false;
	const auto it = wd->customParams.find(key);
	return it != wd->customParams.end() && (it->second == "1" || it->second == "true");
}

std::string CustomText(const WeaponDef* wd, const char* key) {
	if (wd == nullptr) return {};
	const auto it = wd->customParams.find(key);
	return it == wd->customParams.end() ? std::string() : std::string(it->second.c_str());
}

float CustomNumber(const WeaponDef* wd, const char* key) {
	if (wd == nullptr) return 0.0f;
	const auto it = wd->customParams.find(key);
	return it == wd->customParams.end() ? 0.0f : std::strtof(it->second.c_str(), nullptr);
}

// the unit is in the water layer (CSupComGroundMoveType::GetLayerName, as the dive and surface cues read it)
bool UnderWater(const CUnit* u) {
	const auto* gm = u == nullptr ? nullptr : dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
	const char* layer = gm == nullptr ? nullptr : gm->GetLayerName();
	return layer != nullptr && std::string_view(layer) == "water";
}

// the weapon is tracking a target (KT1Drop's WeaponTarget): a live unit, a ground point or an intercept
bool Tracking(const CWeapon* w) {
	const SWeaponTarget& t = w->GetCurrentTarget();
	if (t.type == Target_Unit) return t.unit != nullptr && !t.unit->isDead;
	return t.type == Target_Pos || t.type == Target_Intercept;
}

// the weapon def whose barrel sounds: the tracking one that opts in, else the first that does; -1: none
int BarrelWeapon(const CUnit* u) {
	int weapon = -1;
	for (const CWeapon* w : u->weapons) {
		if (w == nullptr || w->weaponDef == nullptr || !CustomOn(w->weaponDef, "snd_barrel")) continue;
		if (Tracking(w)) return w->weaponDef->id;
		if (weapon < 0) weapon = w->weaponDef->id;
	}
	return weapon;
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

// the work lane a builder is on (port 23-001): build or repair is the build lane, reclaim and capture their own;
// a target out of reach is no work, as the build loop always asked
uint8_t BeamOnWork(const CUnit* u);

// DS-000017: a paused unit (front CMD_WAIT on its own queue, also a factory's) is off the build lane
uint8_t BeamOn(const CUnit* u) {
	const bool paused = u->commandAI != nullptr && !u->commandAI->commandQue.empty() && u->commandAI->commandQue.front().GetID() == CMD_WAIT;
	return Cue::PausedWork(BeamOnWork(u), paused);
}

// DS-000106: the front capture order's target died before this builder started on it: no capture lane
bool CaptureOver(const CUnit* u, const CSolidObject* target) {
	const CBuilder* builder = dynamic_cast<const CBuilder*>(u);
	const CUnit* t = static_cast<const CUnit*>(target);   // a capture's target is a unit
	return Cue::CaptureEnds(t->isDead, builder != nullptr && builder->curCapture == t);
}

uint8_t BeamOnWork(const CUnit* u) {
	const CBuilder* builder = dynamic_cast<const CBuilder*>(u);
	if (builder != nullptr && builder->curBuild != nullptr) return Cue::LANE_BUILD;
	const CFactory* factory = dynamic_cast<const CFactory*>(u);
	if (factory != nullptr && factory->curBuild != nullptr) return Cue::LANE_BUILD;
	const CCommandQueue* queue = CurrentQueue(u);
	if (queue == nullptr || queue->empty()) return 0;
	const CSolidObject* target = OrderTarget(queue->front());
	if (target == nullptr) return 0;
	const float dx = target->pos.x - u->pos.x, dz = target->pos.z - u->pos.z;
	if (std::sqrt(dx * dx + dz * dz) > u->unitDef->buildDistance + target->radius + RANGE_SLACK) return 0;
	const int cmd = queue->front().GetID();
	if (cmd == CMD_RECLAIM) return Cue::LANE_RECLAIM;
	if (cmd == CMD_CAPTURE) return CaptureOver(u, target) ? uint8_t(0) : Cue::LANE_CAPTURE;
	return Cue::LANE_BUILD;   // a repair, like a construction
}

// port 23-001: a builder on a capture order reports the target's progress for the start and stall sounds; its kind
uint8_t Capturing(const CUnit* u) {
	const CCommandQueue* queue = CurrentQueue(u);
	if (queue == nullptr || queue->empty() || queue->front().GetID() != CMD_CAPTURE) return 0;
	const CSolidObject* target = OrderTarget(queue->front());
	if (target == nullptr || CaptureOver(u, target)) return 0;
	CaptureProgress(target->id, u->id, static_cast<const CUnit*>(target)->captureProgress);
	return Cue::LANE_CAPTURE;
}

// a unit def opt-in or number (customParams snd_open, snd_stride)
std::string DefText(const UnitDef* d, const char* key) {
	if (d == nullptr) return {};
	const auto it = d->customParams.find(key);
	return it == d->customParams.end() ? std::string() : std::string(it->second.c_str());
}

// the original's motion event of an aircraft state; crashing keeps what it was
Cue::AirMotion MotionOf(AAirMoveType::AircraftState s, Cue::AirMotion was) {
	switch (s) {
		case AAirMoveType::AIRCRAFT_LANDED: return Cue::AirMotion::Bottom;
		case AAirMoveType::AIRCRAFT_TAKEOFF: return Cue::AirMotion::Up;
		case AAirMoveType::AIRCRAFT_LANDING: return Cue::AirMotion::Down;
		case AAirMoveType::AIRCRAFT_CRASHING: return was;
		default: return Cue::AirMotion::Top;   // flying, hovering
	}
}

// a def's sound opt-ins, one bit each (customParams, written by tools/audio/gen_sound_triggers.py)
constexpr uint8_t SOUND_READ = 1, SOUND_OPENS = 2, SOUND_SILENT_BUILD = 4, SOUND_TO_WATER = 8, SOUND_TO_LAND = 16, SOUND_DECK = 32,
	SOUND_ACTIVATE = 64;   // DESIGN: SOUND_READ: looked up

bool OpenText(const std::string& open) { return open == "1" || open == "true" || open == "open"; }

// a weapon of this def unpacks with a sound of its own
bool Unpacks(const UnitDef* d) {
	for (unsigned int i = 0; i < d->NumWeapons(); ++i)
		if (CustomOn(d->GetWeapon(i).def, "snd_unpack")) return true;
	return false;
}

// the unit its build lane works on; -1: none
int WorkTarget(const CUnit* u) {
	const CUnit* site = nullptr;
	if (const auto* builder = dynamic_cast<const CBuilder*>(u)) site = builder->curBuild;
	else if (const auto* factory = dynamic_cast<const CFactory*>(u)) site = factory->curBuild;
	if (site != nullptr) return site->id;
	const CCommandQueue* queue = CurrentQueue(u);
	const CSolidObject* target = queue == nullptr || queue->empty() ? nullptr : OrderTarget(queue->front());
	return target == nullptr ? -1 : target->id;
}

constexpr float WATER_SPLASH = 8.0f;   // DESIGN: an impact this close above the sea sounds as a splash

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
	check = Check::InCheck(NAME);   // call-ins can come before the first step
	movesFromPass = MovesEveryStep();
	if (movesFromPass) params.moveCheckSteps = 1;
	logSent = CGameSetup::GetModOptions().count("cue_log") != 0;   // DESIGN: set for a proof run only
	unitLimit = maxUnits;
	weaponDefCount = weaponDefs;
	state.Init(maxUnits, weaponDefs, config);
	refilledByGadget = false;
	buildTarget.assign(maxUnits, UNSEEN);
	shore.assign(maxUnits, 0);
	ids.reserve(maxUnits);
	moves.clear();
	moves.reserve(maxUnits);
	splashes.clear();
}

void CueSim::Save(Core::Registry::Writer& out) const {
	Cue::SimSave s;
	s.movesDue = movesDue;
	s.loopsDue = loopsDue;
	s.refilledByGadget = refilledByGadget;
	for (const Move& m : moves) {   // a subject of Of(u): its variant is empty
		Cue::MoveSave v;
		v.unit = m.subject.unit;
		v.def = m.subject.def;
		v.team = m.subject.team;
		v.weapon = m.subject.weapon;
		v.pos[0] = m.subject.pos.x;
		v.pos[1] = m.subject.pos.y;
		v.pos[2] = m.subject.pos.z;   // DESIGN: x, y, z
		v.moving = m.moving;
		s.moves.push_back(v);
	}
	Cue::SaveAll(state, s, out);
}

bool CueSim::Load(Core::Registry::Reader& in) {
	state.Init(unitLimit, weaponDefCount, config);   // nothing from before the load stays (units heard since Start included)
	moves.clear();
	ids.clear();
	splashes.clear();
	std::fill(buildTarget.begin(), buildTarget.end(), UNSEEN);
	std::fill(shore.begin(), shore.end(), uint8_t(0));
	Cue::SimSave s;
	if (!Cue::LoadAll(state, s, in, {unitLimit, params.cuesPerStep})) {
		state.Init(unitLimit, weaponDefCount, config);
		movesDue = loopsDue = refilledByGadget = false;
		return false;
	}
	movesDue = s.movesDue;
	loopsDue = s.loopsDue;
	refilledByGadget = s.refilledByGadget;
	for (const Cue::MoveSave& v : s.moves) {
		Move m;
		m.subject.unit = v.unit;
		m.subject.def = v.def;
		m.subject.team = v.team;
		m.subject.weapon = v.weapon;
		m.subject.pos = float3(v.pos[0], v.pos[1], v.pos[2]);   // DESIGN: x, y, z
		m.moving = v.moving;
		moves.push_back(m);
	}
	return true;
}

void CueSim::Step(const SimContext& c) {
	check = c.check;
	state.log.clear();                 // the log holds one step
	state.step = c.frame;
	moves.clear();
	movesDue = true;
	loopsDue = c.frame % params.buildCheckSteps == 0;
}

void CueSim::Refill() {
	refilledByGadget = true;
	Cue::Refill(state, params);
}

void CueSim::EndStep() {
	if (!refilledByGadget) Cue::Refill(state, params);
}

// a unit as the gadget's UnitCreated sorted it, from the call-in, so one made mid-step counts from then on
void CueSim::Created(const CUnit* u) {
	const UnitDef* d = u->unitDef;
	if (u->id < static_cast<int>(buildTarget.size())) {
		buildTarget[u->id] = IDLE;
		shore[u->id] = 0;
	}
	// a weapon can unpack with a sound on a unit that has no opening sound of its own
	const bool opens = OpenText(DefText(d, "snd_open")) || Unpacks(d);
	state.AddUnit(u->id, {d->speed > 0.0f && !d->IsBuildingUnit(), false, d->builder && d->buildSpeed > 0.0f,
	                    DefBool(d, "cues", "entity_loop", true),   // DESIGN (port 23-001): the def's entity-loop flag
	                    d->canfly, opens, std::strtof(DefText(d, "snd_stride").c_str(), nullptr)});
}

uint8_t CueSim::SoundsOf(const CUnit* u) {
	const UnitDef* d = u->unitDef;
	if (d->id >= static_cast<int>(defSounds.size())) defSounds.resize(d->id + 1, 0);
	uint8_t& bits = defSounds[d->id];
	if (bits != 0) return bits;
	bits = SOUND_READ;
	const std::string crossing = DefText(d, "snd_shore");
	if (OpenText(DefText(d, "snd_open"))) bits |= SOUND_OPENS;
	if (DefText(d, "snd_construct") == "0") bits |= SOUND_SILENT_BUILD;
	if (!crossing.empty()) bits |= SOUND_TO_WATER;
	if (crossing == "both") bits |= SOUND_TO_LAND;
	if (DefText(d, "snd_deck") == "1") bits |= SOUND_DECK;
	if (DefText(d, "snd_activate") == "1") bits |= SOUND_ACTIVATE;
	return bits;
}

// PARITY: lua/sim/Unit.lua:2897-2898 (OnStartBuild): the builder's own Construct, at every start of a build, assist or repair
void CueSim::Builds(const CUnit* builder, int target) {
	if (builder->id < static_cast<int>(buildTarget.size())) buildTarget[builder->id] = target;
	if (check || builder->isDead || (SoundsOf(builder) & SOUND_SILENT_BUILD) != 0) return;
	Send("build_start", Of(builder));
}

// a unit that left: its loop stops in the step it died, as in the gadget's UnitDestroyed
void CueSim::Forget(int unit) {
	// DESIGN (review 23-001): a captured unit is destroyed before CaptureDone runs and its slot (with its captor)
	// is gone by then, so the captor's capture lane ends here, while the slot is still readable — before the
	// capture_complete cue, not a Loops() pass after it
	const auto slot = state.units.SlotOf(unit);
	if (slot != Core::DenseIndex::NONE && state.captor[slot] >= 0 && state.captor[slot] != unit) {
		int32_t on = -1;   // DS-000015: the captor's current capture target
		if (const CUnit* c = unitHandler.GetUnit(state.captor[slot])) {
			const CCommandQueue* queue = CurrentQueue(c);
			if (queue != nullptr && !queue->empty() && queue->front().GetID() == CMD_CAPTURE)
				if (const CSolidObject* t = OrderTarget(queue->front())) on = t->id;
		}
		const int32_t captor = Core::Cues::CaptureLeaver(state, unit, on);
		if (captor >= 0) Lane(captor, Cue::LANE_CAPTURE, false);
	}
	const bool barrel = slot != Core::DenseIndex::NONE && state.barrelOn[slot] != 0;
	// the original's water impact: an aircraft crashing into the sea (the sound manager plays every other death moment, DS-000270)
	if (!check && slot != Core::DenseIndex::NONE) {
		if (const CUnit* u = unitHandler.GetUnit(unit)) {
			Cue::DeathFacts f;
			f.air = u->unitDef->canfly;
			f.overWater = CGround::GetHeightReal(u->pos.x, u->pos.z) < 0.0f;
			f.captured = state.captor[slot] >= 0;
			const std::string_view cue = Cue::DeathWaterCue(f);
			if (!cue.empty()) Send(cue, Of(u));
		}
	}
	if (state.RemoveUnit(unit)) Loop(unit, false);
	if (barrel) {   // its tracking sound stops with it, outside the limit as a loop stop does
		Subject s;
		s.unit = unit;
		if (const CUnit* u = unitHandler.GetUnit(unit)) {
			s.def = u->unitDef->id;
			s.team = u->team;
			s.pos = u->pos;
			int weapon = -1;   // the tracking weapon if it tracks, else its first snd_barrel weapon: the stop's variant
			for (const CWeapon* w : u->weapons) {
				if (w == nullptr || w->weaponDef == nullptr || !CustomOn(w->weaponDef, "snd_barrel")) continue;
				if (Tracking(w)) { weapon = w->weaponDef->id; break; }
				if (weapon < 0) weapon = w->weaponDef->id;
			}
			if (weapon >= 0) s.weapon = weapon;
		}
		Emit("barrel_stop", s);
	}
}

void CueSim::Moves(int step, const std::vector<int>* order) {   // KT1 hot
	if (order != nullptr) {
		ids.assign(order->begin(), order->end());
	} else {
		const auto live = state.units.AscendingIds();
		ids.assign(live.begin(), live.end());
	}
	for (const int id : ids) {
		const auto slot = state.units.SlotOf(id);
		// a list the gadget gives is its own share of the units: only a walk by id is cut to this step's share here
		if (slot == Core::DenseIndex::NONE || (order == nullptr && !Cue::MoveDue(params, id, step)) || state.mobile[slot] == 0) continue;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr) continue;
		// 02-038: the dive and surface cue; the first sight of a unit stays silent (LayerStep gives None)
		if (const auto* gm = dynamic_cast<const CSupComGroundMoveType*>(u->moveType)) {
			const char* layer = gm->GetLayerName();
			const bool submerged = layer != nullptr && std::string_view(layer) == "sub";
			const Cue::LayerCue lc = Cue::LayerStep(state, id, submerged);
			if (lc != Cue::LayerCue::None && !u->isDead)
				Trigger(lc == Cue::LayerCue::Dive ? "dive" : "surface", Of(u), ClassOf(u->unitDef), {});
			// PARITY: units/UAS0401/UAS0401_script.lua:94, 102: its deck opens at the surface and shuts for a dive
			if (lc != Cue::LayerCue::None && !check && !u->isDead && (SoundsOf(u) & SOUND_DECK) != 0)
				Send(lc == Cue::LayerCue::Dive ? "unit_close" : "unit_open", Of(u));
			// PARITY: lua/sim/Unit.lua:3433-3438: crossing the shore, on units with the key
			if (!check && layer != nullptr && !u->isDead && (SoundsOf(u) & (SOUND_TO_WATER | SOUND_TO_LAND)) != 0) {
				const uint8_t now = std::string_view(layer) == "land" ? 1 : 2;   // DESIGN: shore's values
				const uint8_t was = std::exchange(shore[id], now);
				if (was != 0 && was != now && (SoundsOf(u) & (now == 1 ? SOUND_TO_LAND : SOUND_TO_WATER)) != 0)
					Send(now == 1 ? "shore_land" : "shore_water", Of(u));
			}
		}
		// footfalls of a walker whose def gives a stride, from the distance walked since its last look
		if (!check && state.stride[slot] > 0.0f && !u->isDead) {
			const float walked = u->speed.w * static_cast<float>(order != nullptr || movesFromPass ? 1 : params.moveCheckSteps);
			const Cue::FootCue fc = Cue::FootStep(state, id, walked);
			if (fc != Cue::FootCue::None) {
				Subject s = Of(u);
				s.variant = fc == Cue::FootCue::Left ? "left" : "right";
				Send("footfall", s);
			}
		}
		// with the unit pass's move step, what it decided after the last move types (the events the gadget read); else the speed now
		const bool moving = movesFromPass ? u->supcomState->supcomPassMoving : u->speed.w > params.movingSpeed;
		if (!Cue::MoveChanged(state, id, moving)) continue;
		moves.push_back({Of(u), moving});
	}
}

void CueSim::FlushMoves(const std::vector<int>* order) {   // KT1 hot
	if (movesDue) Moves(state.step, order);   // read here, where the gadget read speed and place
	movesDue = false;
	for (const Move& m : moves) {
		const CUnit* u = unitHandler.GetUnit(m.subject.unit);
		if (u == nullptr || u->isDead) continue;   // killed by an earlier GameFrame handler: the gadget raised nothing
		// one cue: the sound manager plays the layer's own sound instead of the plain one where the unit has it (DS-000269)
		Trigger(m.moving ? "move_start" : "move_stop", m.subject, ClassOf(u->unitDef), {});
	}
	moves.clear();
	Barrels();
	if (!check) {
		Airs();
		Splashes();
	}
	if (loopsDue) Loops();             // after the other gadgets' GameFrame, as the gadget read them
	loopsDue = false;
}

void CueSim::Loops() {   // KT1 hot
	const auto live = state.units.AscendingIds();
	ids.assign(live.begin(), live.end());
	for (const int id : ids) {
		const auto slot = state.units.SlotOf(id);
		if (slot == Core::DenseIndex::NONE) continue;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->isDead) continue;   // killed by an earlier GameFrame handler: Forget stops its loop
		const uint8_t before = Cue::TopLane(state.lane[slot]);
		// port 23-001: every live unit has its active lane (finished, and the def gives it one) under its work lane
		const bool hasLoop = state.active[slot] != 0;
		ApplyLane(u, Cue::LANE_ACTIVE, Cue::ActiveLoopOn(hasLoop, u->buildProgress >= 1.0f, hasLoop && Toggles::PausedLook(id)));
		const uint8_t work = state.builder[slot] != 0 ? BeamOn(u) : 0;
		if (work == Cue::LANE_CAPTURE) Capturing(u);
		ApplyLane(u, Cue::LANE_RECLAIM, work == Cue::LANE_RECLAIM);
		ApplyLane(u, Cue::LANE_CAPTURE, work == Cue::LANE_CAPTURE);
		ApplyLane(u, Cue::LANE_BUILD, work == Cue::LANE_BUILD);
		if (state.builder[slot] != 0) {   // an assist or a repair begins; a new unit's own start came with UnitCreated
			const int target = work == Cue::LANE_BUILD ? WorkTarget(u) : IDLE;
			if (const int was = std::exchange(buildTarget[id], target); was != target && was != UNSEEN && target != IDLE) Builds(u, target);
		}
		const uint8_t now = Cue::TopLane(state.lane[slot]);
		if (now != before) LoopKind(id, now, now != 0);
	}
	// DESIGN (port 23-001): a beam whose last admitted impact is older than the stop delay loses its loop here
	for (int32_t wd = 0; wd < static_cast<int32_t>(state.beamOn.size()); ++wd) {
		if (state.beamOn[wd] == 0) continue;
		if (Cue::BeamLaneStep(state, params, wd) != Cue::BeamCue::Stop) continue;
		const int beamUnit = wd < static_cast<int32_t>(state.beamUnit.size()) ? state.beamUnit[wd] : -1;
		state.beamUnit[wd] = -1;
		if (beamUnit < 0) continue;
		if (const CUnit* u = unitHandler.GetUnit(beamUnit)) {
			ApplyLane(u, Cue::LANE_BEAM, false);
			Subject s = Of(u);
			s.weapon = wd;
			Send("beam_stop", s);
		}
		LoopKind(beamUnit, static_cast<uint8_t>(Cue::Lane::Beam), false);
	}
}

// the barrel tracking sounds: a weapon that opts in (snd_barrel) sounds while it tracks a target
void CueSim::Barrels() {   // KT1 hot
	const auto live = state.units.AscendingIds();
	ids.assign(live.begin(), live.end());
	for (const int id : ids) {
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->isDead) continue;
		const auto slot = state.units.SlotOf(id);
		if (!check && slot != Core::DenseIndex::NONE && state.opens[slot] != 0) {
			// the original's unpack: the unit opens when a weapon takes a target, each weapon that opts in unpacks
			// a unit without an opening sound of its own follows only the weapons that unpack with one
			const uint8_t sounds = SoundsOf(u);
			const bool unitOpens = (sounds & SOUND_OPENS) != 0;
			bool any = false;
			for (const CWeapon* w : u->weapons)
				any = any || (w != nullptr && Tracking(w) && (unitOpens || CustomOn(w->weaponDef, "snd_unpack")));
			const Cue::OpenCue oc = Cue::OpenStep(state, id, any);
			if (oc != Cue::OpenCue::None) {
				// PARITY: a unit whose original has no Close sound shuts silently (snd_open "open")
				// PARITY: DefaultProjectileWeapon.lua:548-563: Activate, the unit's Open, then each weapon's Unpack
				if (oc == Cue::OpenCue::Open && (sounds & SOUND_ACTIVATE) != 0) Send("unit_activate", Of(u));
				if (unitOpens && oc == Cue::OpenCue::Open) Send("unit_open", Of(u));
				else if (unitOpens && DefText(u->unitDef, "snd_open") != "open") Send("unit_close", Of(u));
				for (const CWeapon* w : u->weapons) {
					if (oc != Cue::OpenCue::Open || w == nullptr || w->weaponDef == nullptr || !Tracking(w)) continue;
					if (!CustomOn(w->weaponDef, "snd_unpack")) continue;
					Subject s = Of(u);
					s.weapon = w->weaponDef->id;
					Send("weapon_unpack", s);
				}
			}
		}
		int weapon = -1;
		bool tracking = false;
		for (const CWeapon* w : u->weapons) {
			if (w == nullptr || w->weaponDef == nullptr || !CustomOn(w->weaponDef, "snd_barrel")) continue;
			if (Tracking(w)) {
				tracking = true;
				weapon = w->weaponDef->id;
			} else if (weapon < 0) weapon = w->weaponDef->id;
		}
		if (weapon < 0) continue;   // no weapon of this unit opts in
		const Cue::BarrelCue cue = Cue::BarrelStep(state, id, tracking);
		if (cue == Cue::BarrelCue::None) continue;
		Subject s = Of(u);
		s.weapon = weapon;
		// both outside the limit: the state has already flipped, so a cut stop would leave the loop running in the manager, as Loop does
		Emit(cue == Cue::BarrelCue::Start ? "barrel_start" : "barrel_stop", s);
	}
}

void CueSim::Airs() {   // KT1 hot
	const auto live = state.units.AscendingIds();
	ids.assign(live.begin(), live.end());
	for (const int id : ids) {
		const auto slot = state.units.SlotOf(id);
		if (slot == Core::DenseIndex::NONE || state.air[slot] == 0) continue;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->isDead) continue;
		const auto* am = dynamic_cast<const AAirMoveType*>(u->moveType);
		if (am == nullptr) continue;
		const int8_t seen = state.airMotion[slot];
		const auto was = seen < 0 ? Cue::AirMotion::Top : static_cast<Cue::AirMotion>(seen);
		const Cue::AirCue ac = Cue::AirStep(state, id, MotionOf(am->aircraftState, was));
		if (ac == Cue::AirCue::None) continue;
		Send(ac == Cue::AirCue::TakeOff ? "air_takeoff" : ac == Cue::AirCue::Landing ? "air_landing" : "air_landed", Of(u));
	}
}

void CueSim::Track(int projectile, int weaponDef) {
	if (check || projectile < 0) return;
	splashes.push_back({projectile, weaponDef, -1});
}

void CueSim::Splashes() {   // KT1 hot
	size_t keep = 0;
	for (Splash& sp : splashes) {
		const CProjectile* p = projectileHandler.GetProjectileBySyncedID(sp.projectile);
		if (p == nullptr) continue;   // gone: forgotten
		const bool under = p->pos.y < 0.0f && CGround::GetHeightReal(p->pos.x, p->pos.z) < 0.0f;
		const Cue::WaterCross wc = Cue::WaterStep(sp.under, under);
		if (wc != Cue::WaterCross::None) {
			Subject s;
			s.unit = static_cast<int>(p->GetOwnerID());
			if (const CUnit* owner = s.unit >= 0 ? unitHandler.GetUnit(s.unit) : nullptr) s.team = owner->team;
			s.weapon = sp.weapon;
			s.pos = p->pos;
			Send(wc == Cue::WaterCross::Enter ? "projectile_water_enter" : "projectile_water_exit", s);
		}
		splashes[keep++] = sp;
	}
	splashes.resize(keep);
}

void CueSim::Spend() {
	if (!check) return;
	// the gadget answers 1 for every cue it sent: a 0 here is a step where the engine's limit was already full
	Check::Native(NAME, "spend", 0, 0, 0, Cue::Admit(state) ? 1.0f : 0.0f);
}

void CueSim::Shot(int weaponDef, int ownerId, const float3& pos) {   // KT1 hot
	if (weaponDef < 0 || ownerId < 0) return;
	const CUnit* owner = unitHandler.GetUnit(ownerId);
	if (owner == nullptr) return;
	const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(weaponDef);
	if (wd == nullptr) return;
	Subject s = Of(owner);
	s.weapon = weaponDef;
	s.pos = pos;
	// a shot fired underwater by a weapon that opts in sounds its water fire (the draw side's twin reads the same facts).
	// DS-000105: the shooter's layer decides, as in the original; the ground's height put every ship and aircraft over
	// water on the torpedo's sound
	if (Cue::FiresUnderwater(UnderWater(owner), CustomOn(wd, "snd_fire_underwater"))) {
		const Audio::Rules::WeaponFacts facts{wd->type, CustomText(wd, "fx_class"), CustomText(wd, "fx_variant"), wd->damages.Get(0)};
		fireVariant = Cue::WaterVariant(Audio::Rules::WeaponVariant(&facts), true, true);
		s.variant = fireVariant;
	}
	Trigger("ProjectileCreated", s, ClassOf(owner->unitDef), wd->name);
}

void CueSim::ChargeWind(int unitId, int weapon, float progress) {
	const CUnit* u = (unitId >= 0 && unitId < static_cast<int>(unitHandler.MaxUnits())) ? unitHandler.GetUnit(unitId) : nullptr;
	if (u == nullptr || weapon < 1 || weapon > static_cast<int>(u->weapons.size())) return;
	const CWeapon* w = u->weapons[weapon - 1];
	if (w == nullptr || w->weaponDef == nullptr) return;
	const WeaponDef* wd = w->weaponDef;
	// the charge the shot rules read (UnitScriptDef): charge_time is the rack charge, muzzle_charge_delay the muzzle's
	// muzzleCharge: the original's MuzzleChargeStart weapons also sound their own muzzle charge (weapon_charge_muzzle)
	const bool muzzle = CustomOn(wd, "muzzleCharge");
	if (!muzzle && CustomNumber(wd, "charge_time") + CustomNumber(wd, "muzzle_charge_delay") <= 0.0f) return;
	if (Cue::ChargeStep(state, unitId, progress) != Cue::ChargeCue::Start) return;
	Subject s = Of(u);
	s.weapon = wd->id;
	Send("weapon_charge", s);
	if (muzzle) Send("weapon_charge_muzzle", s);
}

void CueSim::Impact(int weaponDef, const CUnit* owner, const float3& pos, bool hitUnit) {   // KT1 hot
	const WeaponDef* wd = weaponDef < 0 ? nullptr : weaponDefHandler->GetWeaponDefByID(weaponDef);
	if (wd == nullptr) return;
	const bool beam = config.beam_weapon_type == wd->type.c_str();
	if (beam && !Cue::BeamAdmit(state, params, weaponDef)) return;
	if (beam && owner != nullptr) {
		const Cue::BeamCue bc = Cue::BeamLaneStep(state, params, weaponDef);
		if (bc == Cue::BeamCue::Start) {
			// port 23-001: the beam's loop starts on its first admitted impact (its stop is Loops')
			state.beamUnit[weaponDef] = owner->id;
			ApplyLane(owner, Cue::LANE_BEAM, true);
			LoopKind(owner->id, static_cast<uint8_t>(Cue::Lane::Beam), true);
			Subject bs = Of(owner);
			bs.weapon = weaponDef;
			Send("beam_start", bs);
		} else if (bc == Cue::BeamCue::None && state.beamOn[weaponDef] != 0 && state.beamUnit[weaponDef] >= 0 &&
		           state.beamUnit[weaponDef] != owner->id) {
			// DESIGN (review 23-001): the beam state is per weapon def, so when another unit's admitted hit is the
			// one keeping that def firing, its loop hands over to that unit (the old owner's stops)
			const int prev = state.beamUnit[weaponDef];
			state.beamUnit[weaponDef] = owner->id;
			if (const CUnit* before = unitHandler.GetUnit(prev)) {
				ApplyLane(before, Cue::LANE_BEAM, false);
				Subject ps = Of(before);
				ps.weapon = weaponDef;
				Send("beam_stop", ps);
			}
			LoopKind(prev, static_cast<uint8_t>(Cue::Lane::Beam), false);
			ApplyLane(owner, Cue::LANE_BEAM, true);
			LoopKind(owner->id, static_cast<uint8_t>(Cue::Lane::Beam), true);
			Subject bs = Of(owner);
			bs.weapon = weaponDef;
			Send("beam_start", bs);
		}
	}
	Subject s;                          // an impact is at a point: no unit, no def
	s.team = owner == nullptr ? -1 : owner->team;
	s.weapon = weaponDef;
	s.pos = pos;
	Trigger("Explosion", s, {}, wd->name);
	// port 23-002: what was struck adds its own layer over the weapon's impact
	if (check) return;
	if (pos.y <= WATER_SPLASH && CGround::GetHeightReal(pos.x, pos.z) < 0.0f) Send("impact_water", s);
	else if (hitUnit) Send("impact_unit", s);
}

void CueSim::Listen() {
	if (client != nullptr) return;
	client = new CueClient(*this);
	eventHandler.AddClient(client);
}

void CueSim::Unlisten() {
	delete client;   // ~CEventClient removes it from the event handler
	client = nullptr;
}

void CueSim::ResumeLoops(CueAudio::Manager& manager) {
	if (check) return;   // check mode: nothing is delivered
	for (Cue::LoopOn loop : Cue::LoopsOn(state)) {
		const CUnit* u = unitHandler.GetUnit(loop.unit);
		if (u == nullptr || u->isDead) continue;
		if (loop.kind == Cue::LoopOn::Kind::Move) {
			// only a unit whose start raised the cue has the loop
			const std::string unitClass = ClassOf(u->unitDef);
			const bool sounds = std::any_of(config.rows.begin(), config.rows.end(), [&unitClass](const Cue::CueRow& row) {
				return row.cue == "move_start" && Cue::RowFits(row, "move_start", unitClass, {});
			});
			if (!sounds) continue;
		}
		if (loop.kind == Cue::LoopOn::Kind::Barrel) loop.weapon = std::max(0, BarrelWeapon(u));
		manager.Resume(loop);
	}
}

// Every row that fits raises for every viewer, as the gadget raised every cue: who hears it is the manager's choice
void CueSim::Trigger(std::string_view on, const Subject& subject, std::string_view unitClass, std::string_view weapon) {
	for (size_t i = 0; i < config.rows.size(); ++i) {
		const Cue::CueRow& row = config.rows[i];
		if (!Cue::RowFits(row, on, unitClass, weapon)) continue;
		if (!Cue::Admitted(state, config, static_cast<int32_t>(i), on)) continue;
		Subject s = subject;
		if (!row.variant.empty()) s.variant = row.variant;   // a caller's own variant (a water fire) stands where the row gives none
		Deliver(row.cue, s);
	}
}

bool CueSim::Send(std::string_view cue, const Subject& subject) {
	if (!Cue::Admit(state)) return false;
	Deliver(cue, subject);
	return true;
}

void CueSim::Deliver(std::string_view cue, const Subject& subject) {
	if (logSent && !check)   // proof: the cues the limit let through, as snd_events logs them
		LOG("[CUE] f=%d %.*s u=%d x=%.2f z=%.2f", gs->frameNum, static_cast<int>(cue.size()), cue.data(), subject.unit,
		    subject.pos.x, subject.pos.z);
	Emit(cue, subject);
}

void CueSim::Emit(std::string_view cue, const Subject& s) {
	const float pos[3] = {s.pos.x, s.pos.y, s.pos.z};
	Cue::Log(state, Cue::LogUnit(s.unit), Cue::CueId(state, cue), pos);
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
	CueAudio::Deliver(e);   // at once, as the gadget's SendToUnsynced did
}

void CueSim::Loop(int unit, bool on) { LoopKind(unit, on ? static_cast<uint8_t>(Cue::Lane::Build) : 0, on); }

void CueSim::LoopKind(int unit, uint8_t kind, bool on) {
	if (check) {
		// the build lane keeps the gadget's 1/0 answer; another lane reports its kind, an off 0
		const float value = !on ? 0.0f : kind == static_cast<uint8_t>(Cue::Lane::Build) ? 1.0f : static_cast<float>(kind);
		Check::Native(NAME, "loop", unit, 0, 0, value);
		return;
	}
	Cue::CueLoopEvent e;
	e.unit = unit;
	e.on = on ? 1 : 0;
	e.kind = on ? kind : static_cast<uint8_t>(Cue::Lane::None);
	if (!on && kind == static_cast<uint8_t>(Cue::Lane::Beam)) e.kind = kind;   // a beam stop is its own lane's off
	CueAudio::Deliver(e);
}

bool CueSim::ApplyLane(const CUnit* unit, uint8_t laneBit, bool on) {
	if (unit == nullptr || !Cue::LaneStep(state, unit->id, laneBit, on)) return false;
	// DESIGN (port 23-001): the gain and loss one-shots of the work lanes, at the bit's own change
	const std::string_view cue = Cue::LaneChangeCue(laneBit, on);
	// build_stop is the original's construct stop, new beside the gadget: not in its check answers
	if (!cue.empty() && !(check && laneBit == Cue::LANE_BUILD)) Send(cue, Of(unit));
	return true;
}

void CueSim::Lane(int unit, uint8_t laneBit, bool on) {
	const auto slot = state.units.SlotOf(unit);
	if (slot == Core::DenseIndex::NONE) return;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return;
	const uint8_t before = Cue::TopLane(state.lane[slot]);
	if (!ApplyLane(u, laneBit, on)) return;
	const uint8_t now = Cue::TopLane(state.lane[slot]);
	if (now != before) LoopKind(unit, now, now != 0);
}

} // namespace KT1::Cues
