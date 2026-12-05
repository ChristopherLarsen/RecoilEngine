/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: AirAttack (version 1; LUA-FREE S23). Gunships circle a ground target; winged attackers break off after a close pass.
//
// Replaces:   LuaRules/Gadgets/mov_gunship_circle.lua (REQ CMB-019 R2), mov_air_pass.lua (REQ MOV-016 R4, R9; AirPass.cpp): its passes
//             (LuaPasses) stand in their places.
// Switch:     mod option kt1_airattack (default off)
// Config:     none: its values are DESIGN, its defs the unit defs' (AirAttackDefs.cpp), and are saved
// Timer:      KT1::AirAttack
// Lua:        Spring.KT1.AirAttack (AirAttackLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended. Its log lines are left out.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include "System/Log/ILog.h"
#include <algorithm>
#include <cstring>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/AirAttack/AirAttackRule.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/HoverAirMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/Weapon.h"
#include "System/SpringHash.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace AA = Core::AirAttack;

namespace {
constexpr const char* NAME = "AirAttack";

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
template<class T> bool SetMove(CUnit& u, const char* key, T value) {   // MoveCtrl.SetGunshipMoveTypeData
	auto* m = dynamic_cast<CHoverAirMoveType*>(u.moveType);
	return m != nullptr && m->SetMemberValue(spring::LiteHash(key, std::strlen(key), 0), &value);
}
} // namespace

AirAttack::AirAttack() : Rule({NAME, 1, true, "LuaRules/Gadgets/mov_gunship_circle.lua, mov_air_pass.lua", false, false, true, Core::Registry::Persist::Saved}) {}

AirAttack* AirAttack::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<AirAttack*>(r) : nullptr;
}
void AirAttack::Start() {
	LOG("[AATRACE] Start");   // TRACE (drop)
	CTimeProfiler::RegisterTimer("KT1::AirAttack");
	BuildDefs();
}
void AirAttack::Save(Core::Registry::Writer& w) const {
	AA::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool AirAttack::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != AA::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}
void AirAttack::Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	giving = true;
	Doors::Order(u, cmd, params, options);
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
		if (s.target != id) continue;
		s.nextAfter = gs->GetLuaSimFrame() + 1;   // the dead target's order leaves the queue first
		s.diedAt = gs->GetLuaSimFrame();
	}
	state.circles.erase(id);
}

void AirAttack::TakeNext(CUnit& g, AA::Circle& s) {
	const CCommandQueue& q = Doors::Queue(g);
	if (!q.empty()) {                  // the player's own orders go first
		const Command& o = q.front();
		const bool gone = o.GetNumParams() == 0 || Doors::Unit(static_cast<int32_t>(o.GetParam(0))) == nullptr;
		if (q.size() != 1 || o.GetID() != CMD_ATTACK || !gone) return;
	}
	CUnit* e = CGameHelper::GetClosestEnemyUnit(&g, g.pos, static_cast<float>(g.losRadius), g.allyteam);
	if (e == nullptr || !Grounded(*e)) return;
	Doors::Order(g, CMD_ATTACK, {static_cast<float>(e->id)});
	const auto d = state.circleDefs.find(g.unitDef->id);
	if (d == state.circleDefs.end() || d->second.reacquire == 0 || s.diedAt == AA::NONE) return;
	s.holdTarget = e->id;              // MOV-016 R9: no weapon is ready before the delay is over
	s.holdUntil = s.diedAt + d->second.reacquire;
	for (CWeapon* w : g.weapons) if (w->reloadStatus < s.holdUntil) w->reloadStatus = s.holdUntil;
}

void AirAttack::Turn(CUnit& u, AA::Circle& s, const AA::CircleDef& d, CUnit& t, int32_t f) {
	const AA::Values& v = state.values;
	const float tx = t.pos.x, tz = t.pos.z, ux = u.pos.x, uz = u.pos.z;
	if (s.target != t.id) {
		s.target = t.id;
		s.dir = AA::Side(tx, tz, ux, uz, u.speed.x, u.speed.z);
		s.since = f;
	}
	if (!s.ownGoal) s.ownGoal = SetMove(u, "supcomLuaAttackGoal", true);
	if (f % 30 == 0) LOG("[AATRACE] Turn f=%d unit=%d ownGoal=%d moveTypeIsHover=%d", f, u.id, int(s.ownGoal), int(dynamic_cast<CHoverAirMoveType*>(u.moveType) != nullptr));   // TRACE (drop)
	float r = d.radius;
	if (d.drift >= 0) r = r + d.drift * (0.5f - 0.5f * math::cos(2.0f * math::PI * static_cast<float>(f - s.since) / v.driftSteps));   // DESIGN: it drifts out and back
	const float a = math::atan2(ux - tx, uz - tz);
	const float b = a + s.dir * v.lead;
	const float rho = math::sqrt(Sq(ux - tx) + Sq(uz - tz));
	const float out = AA::GoalRadius(r, rho, v.near) / math::cos(v.lead);
	s.gx = tx + out * math::sin(b);
	s.gz = tz + out * math::cos(b);
	Doors::Goal(u, s.gx, CGround::GetHeightReal(s.gx, s.gz), s.gz, 1);
	if (d.height >= 0) SetMove(u, "wantedHeight", d.height);   // every update: the attack mode may put its own height back
}

void AirAttack::StopTurn(CUnit& u, AA::Circle& s, const AA::CircleDef& d, int32_t f) {
	if (s.ownGoal) SetMove(u, "supcomLuaAttackGoal", false);
	if (s.target != AA::NONE) {
		if (Doors::Living(s.target) == nullptr) s.nextAfter = f;   // the order went with the dying target
		if (d.height >= 0) SetMove(u, "wantedHeight", u.unitDef->wantedHeight);
	}
	s.target = AA::NONE;
	s.ownGoal = false;
}

void AirAttack::CircleFrame(int32_t f) {
	std::vector<int32_t> keys;
	for (const auto& [id, s] : state.circles) keys.push_back(id);
	for (const int32_t id : keys) {
		const auto it = state.circles.find(id);
		if (it == state.circles.end() || it->second.nextAfter == AA::NONE || f < it->second.nextAfter) continue;
		it->second.nextAfter = AA::NONE;
		if (CUnit* u = Doors::Unit(id)) TakeNext(*u, it->second);
	}
	if (f % state.values.period != 0) return;
	if (f % 30 == 0) LOG("[AATRACE] f=%d circles=%d circleDefs=%d period=%d", f, int(state.circles.size()), int(state.circleDefs.size()), int(state.values.period));   // TRACE (drop)
	for (const int32_t id : keys) {
		const auto it = state.circles.find(id);
		CUnit* u = Doors::Unit(id);
		if (it == state.circles.end() || u == nullptr) continue;
		const auto d = state.circleDefs.find(u->unitDef->id);
		if (d == state.circleDefs.end()) continue;
		const CCommandQueue& q = Doors::Queue(*u);
		const bool attack = !q.empty() && q.front().GetID() == CMD_ATTACK && q.front().GetNumParams() == 1;
		CUnit* t = attack ? Doors::Unit(static_cast<int32_t>(q.front().GetParam(0))) : nullptr;
		if (f % 30 == 0) LOG("[AATRACE] f=%d unit=%d queue=%d front=%d params=%d attack=%d target=%d grounded=%d ownGoal=%d radius=%.1f height=%.1f drift=%.1f pos=(%.0f,%.0f,%.0f)", f, id, int(q.size()), q.empty() ? -1 : int(q.front().GetID()), q.empty() ? -1 : int(q.front().GetNumParams()), int(attack), t != nullptr ? t->id : -1, t != nullptr ? int(Grounded(*t)) : -1, int(it->second.ownGoal), d->second.radius, d->second.height, d->second.drift, u->pos.x, u->pos.y, u->pos.z);   // TRACE (drop)
		if (t != nullptr && Grounded(*t)) Turn(*u, it->second, d->second, *t, f);
		else StopTurn(*u, it->second, d->second, f);
	}
}

// ORDER: 4810, no phase: the gadgets call it
KT1_REGISTER_SYSTEM(AirAttack, 4810, AirAttack)

} // namespace KT1
