/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Silo (version 1; LUA-FREE S14). Missile silos: stored missiles, tactical and strategic launches, interception, defence shots.
//
// Replaces:   LuaRules/Gadgets/spc_silo.lua (REQ SPC-001 to SPC-004, SPC-011, SPC-013, CMB-010 R10, CMB-015). Its pass
//             (SiloDefs.cpp) stands in that gadget's place.
// Switch:     mod option kt1_silo (default off); needs kt1_economy, kt1_shields and kt1_defence on
// Config:     gamedata/kt1/silo.lua: the values; the per-def data from the unit defs (SiloDefs.cpp); both are saved.
// Timer:      KT1::Silo
// Lua:        Spring.KT1.Silo (SiloLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: silos build in unit id order (the Lua: hash order, which orders the economy's requests); the test lists
// icptDone, tmdShots, the counters and the spc_test trace are not kept.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Core/EconomyRules/Upgrade.h"
#include "Game/KT1/Core/Cues/AbilityCue.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Orders/OrderEvents.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Core/Silo/Hatch.h"
#include "Game/KT1/Core/Silo/Mandibles.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Defence/DefenceApi.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/Silo/SiloRule.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace SI = Core::Silo;

namespace {
constexpr const char* NAME = "Silo";
constexpr int32_t CMD_TACTICAL = 39510, CMD_STRATEGIC = 39511, CMD_BUILD = 39512;   // DESIGN: the custom orders of spc_silo.lua
constexpr float PUBLISH_S = 0.5f;        // DESIGN (spc_silo.lua H.Every(0.5))
enum Answer : int32_t { YES, NO, REFUSE_LAUNCH, REFUSE_RANGE, REFUSE_BUILD, STOPPED, SWITCHED };
bool IsLaunch(int32_t cmd) { return cmd == CMD_TACTICAL || cmd == CMD_STRATEGIC; }
CUnit* Unit(int32_t id) { return id < 0 ? nullptr : unitHandler.GetUnit(static_cast<unsigned>(id)); }

// 13-039: a model piece "missile" rises as its silo builds (model rest pose: fully up). The piece's own height is the
// memory of the last step, so the cues need no state of their own.
constexpr float MISSILE_LOOP_S = 4.0f;   // DESIGN: the length of the strike_charge_loop take
constexpr float MISSILE_DOOR_SLIDE = 3.0f;   // DESIGN: elmos each half moves out, past the T4-STRIKE-Z missile's fins
constexpr float MISSILE_DOOR_SPEED = 3.0f;   // DESIGN: elmos per second

// the hatch halves over the missile (door1, lid1) stand apart while a missile is building or stored
void SlideDoors(CUnitScript* S, bool open) {
	for (int p = 0; p < static_cast<int>(S->pieces.size()); ++p) {
		const LocalModelPiece* piece = S->pieces[p];
		if (piece == nullptr || (piece->original->name != "door1" && piece->original->name != "lid1")) continue;
		const float scale = S->GetUnit()->model->kt1Scale;   // the doors are the model's, loaded at the unit's size
		const float dest = open ? std::copysign(MISSILE_DOOR_SLIDE * scale, piece->original->offset.x) : 0.0f;
		if (piece->GetPosition().x - piece->original->offset.x != dest) S->Move(p, 0, MISSILE_DOOR_SPEED * scale, dest);   // KT1 lint: allow direct-write the rule has no check mode
	}
}

// R3 is authored open. Only its paired lids turn. The trim named door1 stays fixed.
void PoseMandibles(CUnitScript* script, float degrees, bool spawn) {
	if (script == nullptr) return;
	int front = -1, rear = -1;
	for (int p = 0; p < static_cast<int>(script->pieces.size()); ++p) {
		const LocalModelPiece* piece = script->pieces[p];
		if (piece == nullptr) continue;
		if (piece->original->name == "lid1") front = p;
		if (piece->original->name == "lid2") rear = p;
	}
	if (front < 0 || rear < 0 || !Check::MayWrite()) return;
	// DESIGN: peak speed of the quintic stroke. A missile removed early still gets a smooth return.
	constexpr float speed = 1.875f * SI::MANDIBLE_DEGREES * math::DEG_TO_RAD / SI::MANDIBLE_SECONDS;
	for (int p : {front, rear}) {
		const float goal = ClampRad((p == front ? -degrees : degrees) * math::DEG_TO_RAD);
		if (spawn) script->TurnNow(p, 0, goal);
		else if (script->pieces[p]->GetRotation().x != goal) script->Turn(p, 0, speed, goal);   // KT1 lint: allow direct-write this pass uses MayWrite above
	}
}

// Frame of each building silo's last strike_build_loop raise (the build start counts as one). Silo::Frame does not run
// every frame, so the loop fires once 120 or more frames have passed rather than on exact multiples. Cue timing is
// presentation only: not sim state, not saved; after a load the first loop simply restarts its count.
std::map<int32_t, int32_t> loopRaisedAt;

// down far enough that the tip is at the model's ground
float MissileDrop(const LocalModelPiece& missile) {
	float drop = missile.original->maxs.y;
	for (const S3DModelPiece* m = missile.original; m != nullptr; m = m->parent) drop += m->offset.y;
	return drop;
}

// DESIGN: a silo killed with its missile up leaves none standing in the wreck
void LowerMissile(int32_t id) {
	CUnit* u = Unit(id);
	if (u == nullptr || u->script == nullptr || !Check::MayWrite()) return;
	for (int p = 0; p < static_cast<int>(u->script->pieces.size()); ++p) {
		const LocalModelPiece* piece = u->script->pieces[p];
		if (piece != nullptr && piece->original->name == "missile") u->script->MoveNow(p, 1, -MissileDrop(*piece));
	}
}

void ShowMissile(int32_t id, const SI::SiloUnit& s, int32_t f, const SI::State& state, float fps) {
	CUnit* u = Unit(id);
	if (u == nullptr || u->script == nullptr) return;
	CUnitScript* S = u->script;
	if (u->unitDef->name == "t2_tml_x") {
		PoseMandibles(S, SI::MandibleDegrees(state, id, f, fps), false);
		return;
	}
	for (int p = 0; p < static_cast<int>(S->pieces.size()); ++p) {
		const LocalModelPiece* piece = S->pieces[p];
		if (piece == nullptr || piece->original->name != "missile") continue;
		const float drop = MissileDrop(*piece);
		const float was = piece->GetPosition().y - piece->original->offset.y;
		const float now = s.store >= 1 ? 0.0f : -drop * (1.0f - std::clamp(s.prog, 0.0f, 1.0f));
		SlideDoors(S, s.store >= 1 || s.prog > 0);
		if (now == was) return;
		S->MoveNow(p, 1, now);
		if (s.store >= 1) {
			Cues::Raise("strike_build_ready", id);
			loopRaisedAt.erase(id);
		} else if (s.prog > 0) {
			const auto last = loopRaisedAt.find(id);
			if (was <= -drop) {
				Cues::Raise("strike_build_start", id);
				loopRaisedAt[id] = f;
			} else if (last == loopRaisedAt.end()) {
				loopRaisedAt[id] = f;   // building with no record (e.g. after a load): count from now
			} else if (f - last->second >= Core::Rate::Steps(MISSILE_LOOP_S)) {
				Cues::Raise("strike_build_loop", id);
				last->second = f;
			}
		}
		return;
	}
}
} // namespace

Silo::Silo() : Rule({NAME, 1, true, "LuaRules/Gadgets/spc_silo.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Silo* Silo::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Silo*>(r) : nullptr;
}

void Silo::Start() {
	CTimeProfiler::RegisterTimer("KT1::Silo");
	const Rule* eco = Registry::Get().Find("Economy");
	if (eco == nullptr || eco->SwitchMode() != Mode::On || !ShieldsApi::Active() || !DefenceApi::Active()) {
		LOG_L(L_FATAL, "[KT1] kt1_silo needs kt1_economy, kt1_shields and kt1_defence on");
		std::abort();
	}
	BuildDefs();
	consumer = Economy::AddConsumer(NAME, this, &Silo::Granted);
}

void Silo::DefsRead() {
	anyRedirect = std::any_of(state.defs.begin(), state.defs.end(), [](const Def& d) { return d.redirectRange.has_value(); });
	anyAbm = std::any_of(state.defs.begin(), state.defs.end(), [](const Def& d) { return d.abmRange.has_value(); });
}

void Silo::Save(Core::Registry::Writer& w) const {
	SI::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Silo::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version < SI::MIN_SAVE_VERSION || version > SI::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r, version);
	a(state);
	DefsRead();
	return a.Ok();
}

void Silo::Publish(int32_t id) {
	const auto it = state.silos.find(id);
	CUnit* u = Unit(id);
	if (it == state.silos.end() || u == nullptr) return;
	u->modParams["spc_silo_store"].value.emplace<float>(it->second.store);      // KT1 lint: allow direct-write the rule has no check mode
	u->modParams["spc_silo_progress"].value.emplace<float>(it->second.prog);    // KT1 lint: allow direct-write the rule has no check mode
	u->modParams["spc_silo_queued"].value.emplace<float>(static_cast<float>(it->second.queued));   // KT1 lint: allow direct-write the rule has no check mode
	if (it->second.def < firstUpgradeDef) return;
	const Def& d = state.Of(it->second.def);   // the order panel and the aim rings know a unit def's silo only: an upgrade's is told per unit
	const float outer = std::max(d.radius, d.outer.r.value_or(0.0f));
	u->modParams["spc_silo_fitted"].value.emplace<float>(static_cast<float>(d.kind) + 1.0f);   // KT1 lint: allow direct-write the rule has no check mode
	u->modParams["spc_silo_capacity"].value.emplace<float>(d.max);                             // KT1 lint: allow direct-write the rule has no check mode
	u->modParams["spc_silo_blast"].value.emplace<float>(outer);                                // KT1 lint: allow direct-write the rule has no check mode
	u->modParams["spc_silo_blast_inner"].value.emplace<float>(d.inner.r.value_or(0.0f));       // KT1 lint: allow direct-write the rule has no check mode
}

bool Silo::Created(int32_t u, int32_t def) {
	state.ReuseUnit(u);
	const Def& d = state.Of(def);
	if (!d.silo) return false;
	state.silos[u] = SI::NewSilo(d, def, state.nextSerial++);
	if (const CUnit* unit = Unit(u); unit != nullptr && unit->unitDef->name == "t2_tml_x")
		PoseMandibles(unit->script, SI::MANDIBLE_DEGREES, true);
	return true;
}

void Silo::Destroyed(int32_t u) {
	if (state.silos.count(u) != 0) LowerMissile(u);
	state.silos.erase(u);
	state.queuedAt.erase(u);
	loopRaisedAt.erase(u);
	state.ShooterGone(u);
}

// CMD-008 v6: as the original's enhancement scripts do, removal (and the nuke replacing the tactical missile) drops the
// stock and the work in hand (RemoveTacticalSiloAmmo, StopSiloBuild)
void Silo::Upgraded(int32_t id) {
	CUnit* u = Unit(id);
	if (u == nullptr || state.Of(u->unitDef->id).silo) return;
	std::vector<std::pair<bool, int32_t>> byWeapon;
	for (const CWeapon* w : u->weapons) {
		const auto s = upgradeSilos.find({u->unitDef->id, w->weaponDef->id});
		byWeapon.emplace_back(!w->kt1Off, s != upgradeSilos.end() ? s->second : -1);
	}
	const int32_t want = SI::FittedSilo(byWeapon);
	const auto it = state.silos.find(id);
	const int32_t have = it != state.silos.end() ? it->second.def : -1;
	if (want == have) return;
	if (have >= 0) {
		state.silos.erase(it);
		state.queuedAt.erase(id);
		loopRaisedAt.erase(id);
		for (const char* key : {"spc_silo_store", "spc_silo_progress", "spc_silo_queued", "spc_silo_fitted", "spc_silo_capacity", "spc_silo_blast", "spc_silo_blast_inner"})
			u->modParams.erase(std::string(key));   // KT1 lint: allow direct-write the rule has no check mode
		DropButtons(*u);
	}
	if (want >= 0) {
		state.silos[id] = SI::NewSilo(state.Of(want), want, state.nextSerial++);
		Buttons(*u, state.Of(want));
		ShowSwitch(id);
		Publish(id);
	}
}

// SPC-004 R5, SPC-002: the missile is spent now, appears after the launch delay and flies
bool Silo::Launch(int32_t id, float x, float y, float z, int32_t target, Launched& out) {
	const auto it = state.silos.find(id);
	const CUnit* u = Unit(id);
	if (it == state.silos.end() || u == nullptr || !u->CanUpdateWeapons()) return false;
	SI::SiloUnit& s = it->second;
	const Def& d0 = state.Of(s.def);
	const SI::Values& E = state.values;
	const float d = SI::Dist(u->pos.x, u->pos.z, x, z) / MU;
	if (s.store < 1 || d < d0.rmin - SI::EPS || d > d0.rmax + SI::EPS) return false;
	const int32_t f = gs->GetLuaSimFrame();
	const bool strategic = d0.kind == static_cast<int32_t>(SI::Kind::Strategic);
	const float delay = d0.charge.value_or(strategic ? E.strategicDelay : E.tacticalDelay);   // SPC-015 v8 R4
	const float speed = strategic ? E.strategicSpeed : E.tacticalSpeed;
	s.store = s.store - 1;
	Publish(id);
	Cues::Raise(KT1::Core::Cues::LaunchCue(strategic), id);
	Missile m;
	m.kind = static_cast<int32_t>(strategic ? SI::Kind::Strategic : SI::Kind::Tactical);
	m.owner = id;
	m.team = u->team;
	m.ally = u->allyteam;
	m.def = s.def;
	m.cap = SI::ShooterCap(d0, m.kind, d0.prjHealth);
	m.health = d0.prjHealth;   // 07-026: the missile starts with its weapon's prj_health (0 = none)
	m.x = x; m.y = y; m.z = z;
	m.orderFrame = f;
	m.launchFrame = f + SI::Frames(delay, FPS);
	m.hitFrame = f + SI::Frames(delay + (strategic ? E.strategicLift : 0.0f) + d / speed, FPS);   // owner bug nuke speed: climb and turn, then cruise
	m.tube = SI::NextTube(s, f, FPS);
	m.waits = true;
	const float3 from = Tube(*u, d0.weaponDef, m.tube);   // as the launcher stands now; LeaveTubes has it where it then is
	m.sx = from.x; m.sy = from.y; m.sz = from.z;
	m.dist = d;
	SI::Route(m, d0, EngTrig(), FPS, MU, [] { return gsRNG.NextFloat(); });   // its own flight, where the def gives one
	m.target = target;
	const int32_t mid = state.nextMissile++;
	state.all[mid] = m;
	state.missiles.push_back(mid);
	out.ping = strategic;
	out.team = m.team;
	out.x = x; out.y = y; out.z = z;
	return true;
}

// the issuing player's mark (no UnitCommand reports an order carried out here)
static void Acknowledge(int32_t id, int32_t cmd, const Silo::Launched& out) {
	if (const CUnit* u = Unit(id); u != nullptr) DisplayEvents::Send(Core::Orders::OrderAck{id, cmd, out.x, out.y, out.z, u->team});
}

// carries a launch order out now
bool Silo::Order(int32_t id, int32_t cmd, const std::vector<float>& p, Launched& out) {
	if (p.size() > 2) {   // DESIGN: x, y, z
		if (!Launch(id, p[0], p[1], p[2], -1, out)) return false;   // DESIGN: -1 no target unit
		out.done = true;
		Acknowledge(id, cmd, out);
		return true;
	}
	const CUnit* t = p.empty() ? nullptr : Unit(static_cast<int32_t>(p[0]));
	if (t == nullptr) return true;
	if (cmd != CMD_TACTICAL) {   // a strategic missile clicked on a unit flies at the ground it stands on
		if (!Launch(id, t->pos.x, t->pos.y, t->pos.z, -1, out)) return false;   // DESIGN: -1 no target unit
		out.done = true;
		Acknowledge(id, cmd, out);
		return true;
	}
	// SPC-013 v5 R4: the offset is drawn now, the point taken as the missile leaves the launcher (PickAim)
	const float rx = gsRNG.NextFloat() * 2 - 1;   // DESIGN: -1 to 1
	const float rz = gsRNG.NextFloat() * 2 - 1;   // DESIGN: -1 to 1
	float x, y, z;
	const auto from = state.silos.find(id);
	if (from == state.silos.end()) return false;
	AimPoint(*t, state.Of(from->second.def), rx, rz, x, y, z);
	if (!Launch(id, x, y, z, t->id, out)) return false;
	state.all[state.missiles.back()].aim = SI::Aim{t->id, rx, rz};
	out.done = true;
	Acknowledge(id, cmd, out);
	return true;
}

int32_t Silo::Allow(int32_t id, int32_t /*def*/, int32_t cmd, const std::vector<float>& p, bool shift, Launched& out) {
	const auto it = state.silos.find(id);
	const bool silo = it != state.silos.end();
	if (IsLaunch(cmd)) {
		const CUnit* u = Unit(id);
		if (!silo || p.empty() || u == nullptr) return REFUSE_LAUNCH;
		const Def& d = state.Of(it->second.def);
		if (SI::ManualKind(d) != (cmd == CMD_TACTICAL ? SI::Kind::Tactical : SI::Kind::Strategic)) return REFUSE_LAUNCH;
		if (u->beingBuilt || u->isDead) return REFUSE_LAUNCH;
		if (!u->CanUpdateWeapons()) return YES;   // a temporary disable keeps the order queued
		// SPC-004 v4 R6 (queued behind a move: measured on a mobile launcher) and UI-153 v10 R2 (a queued launch has its waypoint): a
		// launch queued behind other orders stands in the queue on every launcher and is carried out in Fallback when it reaches the front
		if (shift && !u->commandAI->commandQue.empty()) return YES;
		// 11-100: in the band with a round, carried out at once; a launcher that must move or wait for its round keeps the order (Fallback)
		bool inBand = true;
		const SI::FireAt step = Plan(id, p, inBand);
		if (SI::HoldsLaunch(step, u->fireState == FIRESTATE_HOLDFIRE)) return YES;   // 06-032: held, Fallback fires it once hold is lifted
		switch (step) {
			case SI::FireAt::Fire: return Order(id, cmd, p, out) ? NO : REFUSE_RANGE;
			case SI::FireAt::Fail: return inBand ? REFUSE_LAUNCH : REFUSE_RANGE;
			default: return YES;
		}
	}
	if (cmd == CMD_STOP && state.Stop(id, SiloApi::KeepsWork::Now())) return STOPPED;   // 17-215: keep stored and partial work, discard queue timing
	if (cmd != CMD_BUILD) return YES;
	if (!silo) return REFUSE_BUILD;
	SI::BuildOrder(it->second, state.Of(it->second.def).max, p);
	return SWITCHED;
}

void Silo::Fallback(int32_t id, int32_t cmd, const std::vector<float>& p, int32_t tag, bool& remove, int32_t& refuse, Launched& out) {
	remove = true;
	refuse = 0;
	const auto it = state.silos.find(id);
	if (it == state.silos.end()) return;
	// Inserted orders can reach the front without passing Allow individually.
	if (p.empty() || SI::ManualKind(state.Of(it->second.def)) != (cmd == CMD_TACTICAL ? SI::Kind::Tactical : SI::Kind::Strategic)) {
		state.queuedAt.erase(id);
		refuse = REFUSE_LAUNCH;
		return;
	}
	const int32_t f = gs->GetLuaSimFrame();
	auto q = state.queuedAt.find(id);
	if (q == state.queuedAt.end() || q->second.tag != tag) q = state.queuedAt.insert_or_assign(id, SI::Queued{tag, f}).first;
	if (f - q->second.frame < SI::Frames(state.values.queuedDelay, FPS)) { remove = false; return; }
	// 11-100 (PARITY:faf-re CUnitFireAtTask): close on the target or back off to the band, have a round built and wait, then fire
	CUnit* u = Unit(id);
	bool inBand = true;
	const SI::FireAt a = Plan(id, p, inBand);
	if (u != nullptr && a != SI::FireAt::Fail && (!u->CanUpdateWeapons() || SI::HoldsLaunch(a, u->fireState == FIRESTATE_HOLDFIRE))) {
		remove = false;
		return;
	}
	if (a == SI::FireAt::Fire || a == SI::FireAt::Fail) {
		state.queuedAt.erase(q);
		if (u != nullptr && u->moveType != nullptr && state.Of(it->second.def).mobile && Check::MayWrite())
			u->moveType->StopMoving(false, true, true);   // KT1 lint: allow direct-write a pass has no SimContext; MayWrite is asked above
		if (a == SI::FireAt::Fail) refuse = inBand ? REFUSE_LAUNCH : REFUSE_RANGE;
		else if (!Order(id, cmd, p, out)) refuse = REFUSE_RANGE;
		return;
	}
	remove = false;
	if (a == SI::FireAt::Wait) { it->second.automatic = true; return; }   // the silo takes a round in hand (SiloAddBuild)
	const Def& d = state.Of(it->second.def);
	float tx = 0, tz = 0;
	if (u == nullptr || u->moveType == nullptr || !Target(p, tx, tz) || !Check::MayWrite()) return;
	if (u->moveType->progressState == AMoveType::Active) return;          // PARITY: a new goal only when the last move has ended
	float gx = tx, gz = tz;
	float radius = (d.rmin + d.rmax) * 0.5f * MU;                          // DESIGN: closing ends in the middle of the band
	if (a == SI::FireAt::BackOff) { SI::BackOffPoint(u->pos.x, u->pos.z, tx, tz, d.rmin * MU, gx, gz); radius = d.rmin * 0.05f * MU; }   // DESIGN: arrive close to the back-off point
	if (radius < 0) radius = 0;
	u->moveType->StartMoving(float3(gx, u->pos.y, gz), radius, u->moveType->GetMaxSpeed());   // KT1 lint: allow direct-write a pass has no SimContext; MayWrite is asked above
}

// the ground point a launch order aims at (a unit: where it stands); false: the target is gone
bool Silo::Target(const std::vector<float>& p, float& x, float& z) const {
	if (p.size() > 2) { x = p[0]; z = p[2]; return true; }   // DESIGN: x, y, z
	const CUnit* t = p.empty() ? nullptr : Unit(static_cast<int32_t>(p[0]));
	if (t == nullptr || t->isDead) return false;
	x = t->pos.x; z = t->pos.z;
	return true;
}

// 11-100: the launch order's next step; inBand false: the target lies outside the band
SI::FireAt Silo::Plan(int32_t id, const std::vector<float>& p, bool& inBand) const {
	inBand = true;
	const auto it = state.silos.find(id);
	const CUnit* u = Unit(id);
	float tx = 0, tz = 0;
	if (it == state.silos.end() || u == nullptr || u->isDead || u->beingBuilt || !Target(p, tx, tz)) return SI::FireAt::Fail;
	const Def& d = state.Of(it->second.def);
	const float dist = SI::Dist(u->pos.x, u->pos.z, tx, tz) / MU;
	inBand = dist >= d.rmin - SI::EPS && dist <= d.rmax + SI::EPS;
	const bool mobile = d.mobile && u->moveType != nullptr;
	return SI::FireAtStep(dist, d.rmin, d.rmax, mobile, it->second.store >= 1, d.max >= 1);
}

// ORD-008 R2: a wait in front pauses any builder
bool Silo::Paused(const CUnit& u) const {
	const auto* fac = dynamic_cast<const CFactoryCAI*>(u.commandAI);
	const auto Waits = [](const CCommandQueue& q) { return !q.empty() && q.front().GetID() == CMD_WAIT; };
	if (fac != nullptr) return Waits(fac->commandQue) || Waits(fac->newUnitCommands);
	return Waits(u.commandAI->commandQue);
}

void Silo::Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
	Silo& r = *static_cast<Silo*>(self);
	const auto it = r.state.asks.find(static_cast<int32_t>(tag));
	if (it == r.state.asks.end()) return;
	const SI::Ask ask = it->second;
	r.state.asks.erase(it);
	const auto s = r.state.silos.find(ask.unit);
	if (s == r.state.silos.end() || s->second.serial != ask.serial || !SI::Building(s->second)) return;   // #25: a stop since the request
	if (!(ask.frames > 0)) return;
	s->second.prog += share / ask.frames;
	if (SI::FinishWork(s->second, SI::Limit(s->second, r.state.Of(s->second.def).max))) r.Publish(ask.unit);
}

namespace {
float BuildRate(const CUnit& u) {
	const auto it = u.unitDef->customParams.find("eco_build_rate");
	return it != u.unitDef->customParams.end() ? std::strtof(it->second.c_str(), nullptr) : 0.0f;
}
// PARITY: builders guarding a silo add their build rate to its missile, each paying its part from its own army at its own
// neighbours' factors. Silo id -> the guards in build range that do not wait
using Helpers = std::vector<Core::EconomyRules::Upgrade::TeamRate>;
std::map<int32_t, Helpers> Assisting(const SI::State& state) {
	std::map<int32_t, Helpers> out;
	const auto Join = [&out](int32_t silo, const CUnit& b) {
		Core::EconomyRules::Upgrade::TeamRate h{b.team, AbilitiesApi::BuildRate(b.id, BuildRate(b))};
		Economy::DiscountBuild(b.id, h.mass, h.energy);
		out[silo].push_back(h);
	};
	for (const CUnit* b : unitHandler.GetActiveUnits()) {
		if (!b->unitDef->IsBuilderUnit() || b->beingBuilt || b->GetTransporter() != nullptr) continue;
		if (const int32_t to = AbilitiesApi::HelpsTo(b->id); to >= 0 && state.silos.count(to) != 0) {   // a station, or its pod
			if (Unit(to) != nullptr) Join(to, *b);
			continue;
		}
		if (b->commandAI->commandQue.empty()) continue;
		const Command& c = b->commandAI->commandQue.front();
		if (c.GetID() != CMD_GUARD || c.GetNumParams() < 1) continue;
		const int32_t id = static_cast<int32_t>(c.GetParam(0));
		const CUnit* u = state.silos.count(id) != 0 ? Unit(id) : nullptr;
		if (u == nullptr || !teamHandler.Ally(b->allyteam, u->allyteam)) continue;
		// PARITY:faf-re CUnitGuardTask.cpp:1370-1382: only units that repair help, and none while the launcher drives
		if (!Orders::GuardHelps(Doors::Now(), b->id) || !Core::Orders::StandsStill(u->speed.x, u->speed.z)) continue;
		if (!Core::Reach::Helps(b->pos.x - u->pos.x, b->pos.z - u->pos.z, b->unitDef->kt1ReachSide, u->unitDef->kt1ReachSide,
				b->unitDef->buildDistance, u->immobile ? u->buildeeRadius : u->buildeeRadius * 0.8f)) continue;   // as ExecuteGuard
		Join(id, *b);
	}
	return out;
}
} // namespace

void Silo::Build(int32_t f) {   // SPC-001
	if (state.silos.empty()) return;
	const std::map<int32_t, Helpers> help = Assisting(state);
	const auto pending = state.PendingWork();
	const bool publish = f % Core::Rate::Every(PUBLISH_S) == 0;
	for (auto& [id, s] : state.silos) {
		const Def& d = state.Of(s.def);
		const CUnit* u = Unit(id);
		// A restored save can have a settled grant awaiting conversion to stock.
		if (SI::FinishWork(s, d.max)) Publish(id);
		if (u == nullptr || !(s.store < SI::Limit(s, d.max)) || !(d.rate > 0) || u->beingBuilt || u->GetTransporter() != nullptr || Paused(*u)) continue;
		const bool upgrade = s.def >= firstUpgradeDef;
		const float rate = upgrade ? AbilitiesApi::BuildRate(id, d.rate) : d.rate;   // an engineering upgrade speeds it
		const float T = SI::BuildSeconds(d, rate, upgrade, state.values.timeFactor);   // R3; R3a measured
		const auto h = help.find(id);
		float helped = 0;
		if (h != help.end())
			for (const auto& a : h->second) helped += a.rate;
		const float nominal = T * FPS / (1.0f + helped / rate);   // the cost is spread over fewer frames
		const auto due = pending.find(s.serial);
		const float limit = SI::Limit(s, d.max);
		const float frames = SI::WorkFrames(s, limit, nominal, due != pending.end() ? due->second : 0.0f);
		if (!(frames > 0)) continue;
		if (d.mass > 0 || d.energy > 0) {
			static const Core::SimHost::EventBatch& NONE = *new Core::SimHost::EventBatch();   // never destroyed (mimalloc at exit)
			const SimContext c{f, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), NONE, false};
			float mass = 1, energy = 1;
			Economy::DiscountBuild(id, mass, energy);
			static const Helpers ALONE;
			for (const auto& p : Core::EconomyRules::Upgrade::PartsByTeam(u->team, rate, h != help.end() ? h->second : ALONE, 1,
					mass, energy)) {
				const int32_t tag = state.nextAsk++;
				state.asks[tag] = {id, s.serial, frames / p.part};   // its grant moves the missile by its part
				const Core::Economy::Amounts drain{d.mass / frames * p.part * p.mass, d.energy / frames * p.part * p.energy};
				Economy::Request(c, p.team, drain, consumer, Core::Economy::NO_UNIT, static_cast<uint32_t>(tag));
			}
		} else {
			s.prog = s.prog + 1 / frames;
		}
		if (SI::FinishWork(s, limit) || publish) Publish(id);
	}
}

void Silo::Frame(int32_t f) {
	redirected.clear();
	ended.clear();
	state.Purge(f);
	Build(f);
	for (const auto& [id, s] : state.silos) ShowMissile(id, s, f, state, FPS);
	Waves(f);
	state.LaunchersLost(f, [](int32_t id) { const CUnit* u = Unit(id); return u != nullptr && !u->isDead; });
	if (!state.missiles.empty()) { LeaveTubes(f); PickAim(f); Engage(f); }
	if (!state.interceptors.empty()) Fly(f);
	if (!state.missiles.empty()) Flares(f);
	Missiles(f);
	if (anyAbm && !state.missiles.empty()) Defences(f);
	Fx::ReportSilo(*this, f);
}

bool Silo::Launching(int32_t unit, float holdS, int32_t born) const { return SI::HatchOpen(state, unit, gs->GetLuaSimFrame(), holdS, FPS, born); }
bool Silo::TubeOpen(int32_t unit, int32_t weaponDef, int32_t tube, int32_t tubes, float holdS, int32_t born) const {
	return SI::TubeOpen(state, unit, weaponDef, tube, tubes, gs->GetLuaSimFrame(), holdS, FPS, born);
}

namespace SiloApi {
namespace { int keepers = 0; }   // not saved: raised only inside one call that gives a Stop
KeepsWork::KeepsWork() { ++keepers; }
KeepsWork::~KeepsWork() { --keepers; }
bool KeepsWork::Now() { return keepers > 0; }
bool Active() { return Silo::Find() != nullptr; }
float Store(int unit) {
	const Silo* r = Silo::Find();
	if (r == nullptr) return -1.0f;   // DESIGN: -1 no silo
	const auto it = r->state.silos.find(unit);
	return it != r->state.silos.end() ? it->second.store : -1.0f;   // DESIGN: -1 no silo
}
int Weapon(int unit) {
	const Silo* r = Silo::Find();
	if (r == nullptr) return -1;   // DESIGN: -1 none
	const auto it = r->state.silos.find(unit);
	return it != r->state.silos.end() ? r->state.Of(it->second.def).weaponDef : -1;   // DESIGN: -1 none
}
bool Loading(int unit) {
	const Silo* r = Silo::Find();
	if (r == nullptr) return false;
	const auto it = r->state.silos.find(unit);
	const CUnit* u = Unit(unit);
	if (it == r->state.silos.end() || u == nullptr) return false;
	const auto& d = r->state.Of(it->second.def);
	return it->second.store < Core::Silo::Limit(it->second, d.max) && d.rate > 0 && !u->beingBuilt && u->GetTransporter() == nullptr && !r->Paused(*u);
}
float Progress(int unit) {
	const Silo* r = Silo::Find();
	if (r == nullptr) return 0.0f;
	const auto it = r->state.silos.find(unit);
	return it != r->state.silos.end() ? it->second.prog : 0.0f;
}
bool Launching(int unit, float holdS, int born) {
	const Silo* r = Silo::Find();
	return r != nullptr && r->Launching(unit, holdS, born);
}
bool TubeOpen(int unit, int weaponDef, int tube, int tubes, float holdS, int born) {
	const Silo* r = Silo::Find();
	return r != nullptr && r->TubeOpen(unit, weaponDef, tube, tubes, holdS, born);
}
bool Aims(int unit) {
	const Silo* r = Silo::Find();
	return r != nullptr && std::any_of(r->state.missiles.begin(), r->state.missiles.end(), [r, unit](int32_t id) {
		const auto it = r->state.all.find(id);
		return it != r->state.all.end() && it->second.kind == static_cast<int32_t>(SI::Kind::Tactical) && it->second.ShotAtBy(unit);
	});
}
void Upgraded(int unit) {
	if (Silo* r = Silo::Find()) r->Upgraded(unit);
}
void Carry(int unit, float store, float progress) {
	Silo* r = Silo::Find();
	if (r == nullptr) return;
	const auto it = r->state.silos.find(unit);
	if (it == r->state.silos.end()) return;
	it->second.store = store;
	it->second.prog = progress;
	r->Publish(unit);
}
} // namespace SiloApi

// ORDER: 4765, after Economy (4620), Shields (4710) and Defence (4730), which it calls
KT1_REGISTER_SYSTEM(Silo, 4765, Silo)

} // namespace KT1
