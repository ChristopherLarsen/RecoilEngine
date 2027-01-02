/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: AirAttack (version 1; LUA-FREE S23). Gunships circle their target (MOV-PAR M-7: a radius, direction and height re-rolled
// every 1 to 2 periods; aircraft targets too), from where the attack starts on (N47: straight at it before); winged attackers break off after a close pass (off while SupComAirCombat is on).
//
// Replaces:   LuaRules/Gadgets/mov_gunship_circle.lua (REQ CMB-019 R2), mov_air_pass.lua (REQ MOV-016 R4, R9; AirPass.cpp): its passes
//             (LuaPasses) stand in their places.
// Switch:     mod option kt1_airattack (default off)
// Config:     none: its values are DESIGN, its defs the unit defs' (AirAttackDefs.cpp), and are saved
// Timer:      KT1::AirAttack
// Lua:        Spring.KT1.AirAttack (AirAttackLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: after a kill a gunship takes its gun's own normal pick, not the closest ground unit in sight
//             (DS-000175). Its log lines are left out.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cstring>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/AMove/AMoveApi.h"
#include "Game/KT1/Rules/AirAttack/AirAttackRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Orders/AttackReach.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Lua/SupComTargeting.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/HoverAirMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SpringHash.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace AA = Core::AirAttack;

namespace {
constexpr const char* NAME = "AirAttack";
constexpr float CIRCLE_AHEAD = 3.0f * SQUARE_SIZE;   // PARITY: units.nx2 UEA0203_unit.bp:23 MinAirspeed 3, the same on every circling aircraft

template<class T> bool SetMove(CUnit& u, const char* key, T value) {   // MoveCtrl.SetGunshipMoveTypeData
	auto* m = dynamic_cast<CHoverAirMoveType*>(u.moveType);
	return m != nullptr && m->SetMemberValue(spring::LiteHash(key, std::strlen(key), 0), &value);
}

// N45: the range an attack's circle is drawn from: the weapon's that sets where the attack stops.
// PARITY:faf-re unit/CUnitMotion.cpp:3322-3328. range: the def's longest, when no weapon can take the target
float CircleRange(const CUnit& u, int32_t target, float x, float z, float range) {
	if (target < 0) {
		const CWeapon* w = u.commandAI->KT1GroundWeapon(float3(x, CGround::GetHeightReal(x, z), z));
		return w != nullptr ? w->range : range;
	}
	const CUnit* t = Doors::Unit(target);
	return t != nullptr && Orders::AttackWeaponOf(&u, t, false) != nullptr ? Orders::AttackReachOf(&u, t, false) : range;
}
} // namespace

AirAttack::AirAttack() : Rule({NAME, 1, true, "LuaRules/Gadgets/mov_gunship_circle.lua, mov_air_pass.lua", false, false, true, Core::Registry::Persist::Saved}) {}

AirAttack* AirAttack::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<AirAttack*>(r) : nullptr;
}
void AirAttack::Start() {
	CTimeProfiler::RegisterTimer("KT1::AirAttack");
	BuildDefs();
}
void AirAttack::Save(Core::Registry::Writer& w) const {
	AA::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool AirAttack::Load(Core::Registry::Reader& r, uint32_t version) {
	Core::Registry::WalkIn a(r);
	if (version == AA::SAVE_VERSION) a(state);
	else if (version == 4) state.LoadV4(a);   // no share band of a def's own
	else if (version == 3) state.LoadV3(a);   // MOV-016 v10 saves: no orbit band
	else if (version == 2) state.LoadV2(a);   // M-7 saves: no build/repair circling
	else return false;
	return a.Ok();
}
void AirAttack::Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	giving = true;
	const Orders::FerryStays ferry;
	const int picked = u.commandAI->kt1PickedTarget;   // IN2: the next pass at its own pick stays its own
	Doors::Order(u, cmd, params, options);
	u.commandAI->kt1PickedTarget = picked;   // KT1 lint: allow direct-write the users have no check mode
	giving = false;
}
bool AirAttack::Grounded(const CUnit& u) {
	if (!u.unitDef->canfly) return true;
	const auto* m = dynamic_cast<const AAirMoveType*>(u.moveType);
	return m != nullptr && m->aircraftState == AAirMoveType::AIRCRAFT_LANDED;
}

// ------------------------------------------------------------------ gunships circle (CMB-019 R2)
void AirAttack::CircleCreated(int32_t id) {
	const CUnit* u = Doors::Unit(id);
	if (u != nullptr && state.circleDefs.count(u->unitDef->id) != 0) state.circles[id] = {};
}
void AirAttack::CircleDestroyed(int32_t id) {
	if (state.circles.empty()) return;
	for (auto& [g, s] : state.circles) {
		if (s.target != id || !AA::Attacking(s.mode)) continue;   // a work focus re-picks in CircleFrame
		s.nextAfter = gs->GetLuaSimFrame() + 1;   // the dead target's order leaves the queue first
		s.diedAt = gs->GetLuaSimFrame();
	}
	state.circles.erase(id);
}

// DS-000175: the target the gunship's guns chose by the normal rule; owned: the engine's target step does the choosing
static int32_t GunsPick(const CUnit& g, bool& owned) {
	std::vector<AA::GunPick> guns;
	owned = false;
	for (const CWeapon* w : g.weapons) {
		const int32_t held = SupComTargeting::GunTarget(w);
		owned |= held != -2;   // DESIGN: GunTarget's "not the step's gun"
		guns.push_back({DefParams::Is(*w->weaponDef, "auto_initiate", "1") || DefParams::Is(*w->weaponDef, "auto_initiate", "true"), held});
	}
	if (!owned && g.fireState >= FIRESTATE_FIREATWILL) {   // the engine's own choice, best first
		std::vector<std::pair<float, CUnit*>> found;
		for (size_t i = 0; i < guns.size(); ++i) {
			found.clear();
			CGameHelper::GenerateWeaponTargets(g.weapons[i], nullptr, found);
			for (const auto& [score, e] : found) {
				if (Doors::Living(e->id) == nullptr || !g.weapons[i]->TryTarget(SWeaponTarget(e))) continue;
				guns[i].target = e->id;
				break;
			}
		}
	}
	return AA::NextTarget(guns, DefParams::Is(*g.unitDef, "air_transport", "1"));
}

void AirAttack::TakeNext(CUnit& g, AA::Circle& s, int32_t f) {
	const auto d = state.circleDefs.find(g.unitDef->id);
	if (d == state.circleDefs.end() || d->second.range <= 0) return;   // MOV-016 v10: a builder with no weapon does not re-acquire
	const CCommandQueue& q = Doors::Queue(g);
	bool attack = false, internal = false, gone = false;
	int32_t next = AA::NONE;
	if (!q.empty()) {
		const Command& o = q.front();
		const AA::AttackCentre c = AA::AttackCentreOf(o.GetID() == CMD_ATTACK, o.GetNumParams());
		attack = o.GetID() == CMD_ATTACK;
		internal = o.IsInternalOrder();
		if (c == AA::AttackCentre::Unit) next = static_cast<int32_t>(o.GetParam(0));
		gone = AA::AttackGone(c, c == AA::AttackCentre::Unit && Doors::Unit(next) != nullptr);
	}
	const AA::Reacquire what = AA::ReacquireOf(q.size(), attack, internal, gone);
	if (what == AA::Reacquire::Stop) return;
	if (what == AA::Reacquire::Pick) {
		bool owned = false;
		next = GunsPick(g, owned);
		if (next == AA::NONE || Doors::Living(next) == nullptr) {
			if (owned) s.nextAfter = f + 1;   // the gun looks again on its own interval
			return;
		}
		const Orders::FerryStays ferry;   // its own pick, not the player's order: a transport that waits at its beacon keeps the route
		Doors::Order(g, CMD_ATTACK, {static_cast<float>(next)});
		g.commandAI->kt1PickedTarget = next;   // IN2; KT1 lint: allow direct-write the users have no check mode
	}
	if (d->second.reacquire == 0 || s.diedAt == AA::NONE || next < 0) return;
	s.holdTarget = next;               // MOV-016 R9: no weapon is ready before the delay is over
	s.holdUntil = s.diedAt + d->second.reacquire;
	for (CWeapon* w : g.weapons) if (w->reloadStatus < s.holdUntil) w->reloadStatus = s.holdUntil;
}

void AirAttack::Turn(CUnit& u, AA::Circle& s, const AA::CircleDef& d, CUnit& centre, AA::CircleMode mode, int32_t f) {
	TurnAt(u, s, d, centre.id, centre.pos.x, centre.pos.z, !Grounded(centre), mode, f);
}
void AirAttack::TurnAt(CUnit& u, AA::Circle& s, const AA::CircleDef& d, int32_t id, float tx, float tz, bool air, AA::CircleMode mode, int32_t f) {
	AA::Values v = AA::BandOf(d, state.values);
	// CirclingRadiusVsAirMult of its own (faf-re RUnitBlueprint.cpp:324: 1 where the blueprint has none; CUnitMotion.cpp:3330-3332)
	v.airShare = DefParams::Num(*u.unitDef, "air_attack_circle_air_share").value_or(v.airShare);
	const bool attack = mode == AA::CircleMode::Attack;
	if (attack && !Approach(u, s, d, id, tx, tz, f)) return;
	const float ux = u.pos.x, uz = u.pos.z;
	const bool fresh = s.target != id || s.mode != static_cast<int32_t>(mode);
	if (fresh) {
		s.target = id;
		s.mode = static_cast<int32_t>(mode);
		s.dir = AA::Side(tx, tz, ux, uz, u.speed.x, u.speed.z);   // the first circle goes the way it already moves
		s.since = f;
	}
	if (fresh || s.rollAt == AA::NONE || f >= s.rollAt) {   // MOV-PAR M-7: radius, direction and height re-rolled every 1 to 2 periods
		const float rd = gsRNG.NextFloat();
		s.radius = d.orbitHi > 0 ? AA::BandRadius(d.orbitLo, d.orbitHi, rd)   // RECHECK 03-005: a fixed band first
			: AA::CircleRadius(attack ? CircleRange(u, id, tx, tz, d.range) : d.startTurn, rd, attack && air, v);
		if (!fresh) s.dir = AA::NextDir(s.dir, gsRNG.NextFloat(), d.dirChange);   // MOV-016 v10: the def may keep its direction
		const float hd = gsRNG.NextFloat();
		s.height = d.orbitHi > 0 && d.height >= 0 ? d.height : AA::CircleHeight(d.height >= 0 ? d.height : u.unitDef->wantedHeight, hd, v);   // a fixed band keeps its height
		s.rollAt = f + d.every + static_cast<int32_t>(gsRNG.NextInt(static_cast<uint32_t>(std::max<int32_t>(1, d.every))));
	}
	if (!s.ownGoal) s.ownGoal = SetMove(u, "supcomLuaAttackGoal", true);
	// The goal runs ahead of the unit by MinAirspeed, and a hovering aircraft flies as fast as its goal is far: it drifts round
	// slowly, nose on the target (PARITY: faf-re CUnitMotion.cpp:3339-3385)
	const AA::Offset o = AA::RingPoint(ux - tx, uz - tz, s.radius, s.dir, DefParams::Num(*u.unitDef, "air_attack_circle_drift").value_or(CIRCLE_AHEAD));
	s.gx = tx + o.x;
	s.gz = tz + o.z;
	SetMove(u, "supcomAttackFaceX", tx);
	SetMove(u, "supcomAttackFaceZ", tz);
	Doors::Goal(u, s.gx, CGround::GetHeightReal(s.gx, s.gz), s.gz, 1);
	SetMove(u, "wantedHeight", s.height);   // every update: the attack mode may put its own height back
}

bool AirAttack::Approach(CUnit& u, AA::Circle& s, const AA::CircleDef& d, int32_t id, float tx, float tz, int32_t f) {
	const float engage = std::max(0.0f, DefParams::Num(*u.unitDef, "supcom_air_engage_distance").value_or(AA::ENGAGE_DISTANCE)) * SQUARE_SIZE;
	const float dx = u.pos.x - tx, dz = u.pos.z - tz;
	const bool circling = s.target == id && s.mode == static_cast<int32_t>(AA::CircleMode::Attack);
	if (AA::HandedOver(math::sqrt(dx * dx + dz * dz), AA::RunStart(engage, CircleRange(u, id, tx, tz, d.range)), circling, id < 0)) return true;
	if (s.target != id || s.mode != static_cast<int32_t>(AA::CircleMode::Approach)) {
		s.target = id;
		s.mode = static_cast<int32_t>(AA::CircleMode::Approach);
		s.since = f;
		s.rollAt = AA::NONE;
	}
	if (!s.ownGoal) s.ownGoal = SetMove(u, "supcomLuaAttackGoal", true);
	s.gx = tx;
	s.gz = tz;
	SetMove(u, "supcomAttackFaceX", -1.0f);   // the nose the way it flies
	SetMove(u, "supcomAttackFaceZ", -1.0f);
	Doors::Goal(u, tx, CGround::GetHeightReal(tx, tz), tz, 1);   // puts the cruise height back too
	return false;
}

void AirAttack::StopTurn(CUnit& u, AA::Circle& s, const AA::CircleDef& d, int32_t f) {
	if (s.ownGoal) SetMove(u, "supcomLuaAttackGoal", false);
	if (s.target != AA::NONE) {
		// MOV-016 v10: only a dead attack target re-acquires; a dead build or repair focus just ends the circle
		if (AA::DiedInCircle(s.target, AA::Attacking(s.mode), s.target >= 0 && Doors::Living(s.target) != nullptr)) s.nextAfter = f;
		SetMove(u, "wantedHeight", u.unitDef->wantedHeight);
	}
	s.target = AA::NONE;
	s.mode = static_cast<int32_t>(AA::CircleMode::None);
	s.ownGoal = false;
	s.rollAt = AA::NONE;
}

void AirAttack::CircleFrame(int32_t f) {
	std::vector<int32_t> keys;
	for (const auto& [id, s] : state.circles) keys.push_back(id);
	for (const int32_t id : keys) {
		const auto it = state.circles.find(id);
		if (it == state.circles.end() || it->second.nextAfter == AA::NONE || f < it->second.nextAfter) continue;
		it->second.nextAfter = AA::NONE;
		if (CUnit* u = Doors::Unit(id)) TakeNext(*u, it->second, f);
	}
	if (f % state.values.period != 0) return;
	for (const int32_t id : keys) {
		const auto it = state.circles.find(id);
		CUnit* u = Doors::Unit(id);
		if (it == state.circles.end() || u == nullptr) continue;
		const auto d = state.circleDefs.find(u->unitDef->id);
		if (d == state.circleDefs.end()) continue;
		const CCommandQueue& q = Doors::Queue(*u);
		const AA::AttackCentre centre = q.empty() ? AA::AttackCentre::None : AA::AttackCentreOf(q.front().GetID() == CMD_ATTACK, q.front().GetNumParams());
		CUnit* t = centre == AA::AttackCentre::Unit ? Doors::Unit(static_cast<int32_t>(q.front().GetParam(0))) : nullptr;
		// PARITY:faf-re CUnitPatrolTask (ORD-003 v3 R12): an attack-move fights with the same attack task, so it circles too
		if (const auto* moves = AMove::State(); t == nullptr && centre == AA::AttackCentre::None && moves != nullptr)
			if (const int32_t enemy = moves->FightTarget(id); enemy != Core::Orders::NO_UNIT) t = Doors::Living(enemy);
		const int32_t b = Doors::Building(*u);
		// PARITY:faf-re CUnitRepairTask.cpp:436-471, 549-563: a repair has its focus only once the unit is in place and starts; until then it
		// flies to the spot the order chose (CBuilderCAI::KT1StandWalk), and a circle would take that goal from it
		CUnit* focus = b != Doors::NO_UNIT ? Doors::Unit(b) : nullptr;
		// MOV-016 v10: a build or repair focus circles too, and wins the centre; the defs have no winged or hover-over-attack unit
		const AA::CircleMode mode = AA::CircleModeOf(false, t != nullptr, focus != nullptr);
		if (mode != AA::CircleMode::None) { Turn(*u, it->second, d->second, mode == AA::CircleMode::Work ? *focus : *t, mode, f); continue; }   // MOV-PAR M-7: aircraft targets too
		// RECHECK 03-005 (PARITY: CUnitMotion builders circle the focus of reclaiming, capturing and resurrecting too)
		const CBuilder* cb = dynamic_cast<const CBuilder*>(u);
		const CWorldObject* w = nullptr;
		if (cb != nullptr) w = cb->curCapture != nullptr ? static_cast<const CWorldObject*>(cb->curCapture)
			: cb->curReclaim != nullptr ? static_cast<const CWorldObject*>(cb->curReclaim) : static_cast<const CWorldObject*>(cb->curResurrect);
		if (w != nullptr) TurnAt(*u, it->second, d->second, AA::FOCUS, w->pos.x, w->pos.z, false, AA::CircleMode::Work, f);
		// DS-000125: an attack on the ground is flown like one on a unit there, moving while it fires
		else if (centre == AA::AttackCentre::Ground && d->second.range > 0)
			TurnAt(*u, it->second, d->second, AA::GROUND, q.front().GetParam(0), q.front().GetParam(2), false, AA::CircleMode::Attack, f);
		else StopTurn(*u, it->second, d->second, f);
	}
}

// ORDER: 4810, no phase: the gadgets call it
KT1_REGISTER_SYSTEM(AirAttack, 4810, AirAttack)

} // namespace KT1
