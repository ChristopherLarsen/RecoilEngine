/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Commander: the special shot (unit_cmd_shot.lua, REQ CMD-005). KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Rules/Commander/CommanderRule.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Targeting/TargetingApi.h"
#include "Lua/SupComTargeting.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SupComSimSwitch.h"
#include "System/Log/ILog.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace CO = Core::Commander;

namespace {
float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
float Energy(int32_t team) { return teamHandler.IsValidTeam(team) ? teamHandler.Team(team)->res.energy : 0.0f; }
bool Refused(int32_t unit, int32_t target) { return Targeting::ManualFireRefusal(unit, target) != Core::Targeting::Refusal::None; }
bool ShieldDies(const UnitDef& d) {   // 13-097
	const auto flag = d.customParams.find("spc_oc_shield_dies");
	return flag != d.customParams.end() && (flag->second == "true" || flag->second == "1");
}
bool AtWork(const CUnit& u, const CCommandQueue& q) {   // R2: no shot while building, repairing, reclaiming or upgrading
	if (Doors::Building(u) != Doors::NO_UNIT || Doors::ParamOf(u, "cmd_upgrading", 0.0f) == 1.0f) return true;
	if (q.empty()) return false;
	const int32_t c = q.front().GetID();
	return c < 0 || c == CMD_REPAIR || c == CMD_RECLAIM || c == CMD_RESURRECT || c == CMD_CAPTURE;
}
} // namespace

const CO::Shot* Commander::ShotOfDef(int32_t def) const {
	// a Commander may have its own too: then its reload and its try on target are read from that weapon
	if (const auto w = shotDefs.find(def); w != shotDefs.end()) return &shots.at(w->second);
	return state.IsCommand(def) ? &state.values.shot : nullptr;
}

bool Commander::ShotOpen(const CUnit& u) const {
	if (state.IsCommand(u.unitDef->id)) return true;
	const CO::Shot* v = ShotOfDef(u.unitDef->id);
	return v != nullptr && std::any_of(u.weapons.begin(), u.weapons.end(), [&](const CWeapon* w) {
		return w != nullptr && w->weaponDef->id == static_cast<int>(v->weapon) && !w->kt1Off;
	});
}

bool Commander::ShotAllow(int32_t id, int32_t team) {   // R2: refused below the stored energy
	const CUnit* own = Doors::Unit(id);
	const CO::Shot* shot = own != nullptr ? ShotOfDef(own->unitDef->id) : nullptr;
	if (Energy(team) >= (shot != nullptr ? *shot : state.values.shot).minStored) return true;
	Log("[M1] special shot refused for unit %d: stored energy below the threshold", id);
	if (CUnit* u = Doors::Unit(id)) {
		Doors::Param(*u, "cmb_refused", std::string("cmd_shot"));
		Doors::Param(*u, "cmb_refused_frame", static_cast<float>(gs->GetLuaSimFrame()));
	}
	return false;
}

bool Commander::ShotShort(const CUnit& u, int32_t weapon) const {
	if (!IsShotWeapon(weapon)) return false;
	const CO::Shot* v = ShotOfDef(u.unitDef->id);
	return v != nullptr && Energy(u.team) < v->minStored;
}

void Commander::ShotCreated(int32_t projectile, int32_t owner) {
	const CUnit* u = Doors::Unit(owner);
	const CProjectile* p = projectileHandler.GetProjectileBySyncedID(projectile);
	if (u == nullptr) return;
	const auto* target = p != nullptr && p->weapon ? dynamic_cast<const CUnit*>(static_cast<const CWeaponProjectile*>(p)->GetTargetObject()) : nullptr;
	if (target != nullptr && IntelCoverageApi::BodyOf(target) != target) target = nullptr;   // IN2: a false contact stops no shell, it lands on the ground
	if (!state.Begin(projectile, u->team, target != nullptr ? target->id : CO::NONE)) return;
	shooters.Fired(projectile, owner);
	state.lastShot[owner] = gs->GetLuaSimFrame();
	Log("[M1J] {\"tag\":\"shot_launch\",\"frame\":%d,\"unit\":%d,\"ground\":%s}", gs->GetLuaSimFrame(), owner, target == nullptr ? "true" : "false");
}

void Commander::ShotGone(int32_t projectile) {
	state.Release(projectile);
	state.shells.erase(projectile);
	shooters.Drop(projectile);
}

void Commander::Impact(int32_t projectile, const float (&p)[3], int32_t attacker, int32_t weapon) {
	// 13-041: claim settlement before any resource writes or nested callbacks.
	const int32_t split = state.Claim(projectile);
	if (split == 0) return;
	if (!shooters.Counts(projectile, gs->GetLuaSimFrame())) {   // CO19: its shooter is gone: no damage, and the store keeps its energy
		state.Uncount(state.shells.at(projectile).team);
		Log("[M1J] {\"tag\":\"shot_no_shooter\",\"frame\":%d,\"projectile\":%d}", gs->GetLuaSimFrame(), projectile);
		return;
	}
	const auto deputy = shots.find(weapon);
	const CO::Shot& v = deputy != shots.end() ? deputy->second : state.values.shot;
	CO::Shell s = state.shells.at(projectile);
	const int32_t team = s.team;
	if (s.target != CO::NONE && Doors::Living(s.target) == nullptr) s.ground = true;   // case I: it lands on the ground
	const bool ground = s.ground, shields = ShieldsApi::Active();
	const float energy = Energy(team);
	float wanted = v.dmgMin;
	if (!ground) {
		std::vector<CO::Wanted> list;
		for (const int32_t id : Doors::InSphere(p[0], p[1], p[2], v.detect)) {
			const CUnit* u = Doors::Unit(id);
			const CO::Def* d = state.DefOf(u->unitDef->id);
			if (d == nullptr || teamHandler.AlliedTeams(u->team, team) || !d->mobile || d->command) continue;
			const float at[3] = {u->pos.x, u->pos.y, u->pos.z};
			list.push_back({u->health, shields ? ShieldsApi::PersonalHealth(id) : 0.0f, shields && ShieldsApi::Sheltered(id, at)});
		}
		float best = 0;
		bool any = CO::LargestWanted(list, best);
		// PARITY (OverchargeProjectile UnitsDetection): an enemy land experimental within 13.2 of the shell counts when its
		// health is above the largest so far and it is closer than its smaller side plus the blast radius; the target
		// itself counts when it is an experimental
		const CUnit* aimU = s.target != CO::NONE ? Doors::Unit(s.target) : nullptr;
		for (const int32_t id : Doors::InSphere(p[0], p[1], p[2], v.detect * CO::EXPERIMENTAL_REACH)) {
			const CUnit* u = Doors::Unit(id);
			const CO::Def* d = u != nullptr ? state.DefOf(u->unitDef->id) : nullptr;
			if (d == nullptr || !d->experimental || teamHandler.AlliedTeams(u->team, team)) continue;
			// PARITY: a raised experimental bubble (the heavy UEF one) counts at its max health when that is the larger
			const float bubbleMax = shields ? ShieldsApi::BubbleMax(id) : 0.0f;
			if (CO::ShieldCounts(bubbleMax, best)) { best = bubbleMax; any = true; continue; }
			const float gap = math::sqrt(Sq(u->pos.x - p[0]) + Sq(u->pos.y - p[1]) + Sq(u->pos.z - p[2]));
			if (CO::ExperimentalCounts(u->health, best, any, gap, d->size, v.radius)) best = u->health;
		}
		if (aimU != nullptr && !teamHandler.AlliedTeams(aimU->team, team)) {
			const CO::Def* ad = state.DefOf(aimU->unitDef->id);
			if (ad != nullptr && ad->experimental && (!any || aimU->health > best)) best = aimU->health;
		}
		if (any || best > 0) wanted = best;
	}
	// 13-092 (CMD-005 parity, original overcharge): a shot at a unit under its own raised bubble is sized to break that
	// bubble (a structure's: the minimum); 13-097: a unit flagged spc_oc_shield_dies dies, no wreck, when the shot empties it
	CUnit* aimed = (!ground && shields && s.target != CO::NONE) ? Doors::Unit(s.target) : nullptr;
	bool dies = false;
	if (aimed != nullptr && !teamHandler.AlliedTeams(aimed->team, team)) {
		const float bubble = ShieldsApi::BubbleMax(aimed->id);
		if (bubble > 0) {
			const CO::Def* d = state.DefOf(aimed->unitDef->id);
			wanted = CO::BubbleWanted(v, bubble, d != nullptr && d->structure, wanted);
			dies = d != nullptr && d->mobile && ShieldDies(*aimed->unitDef);
		}
	}
	const CO::Hit hit = CO::HitOf(v, energy, static_cast<float>(split), wanted, ground);
	const auto fired = shooters.shots.find(projectile);
	const int32_t payer = fired != shooters.shots.end() ? fired->second.unit : attacker;
	const int32_t gone = fired != shooters.shots.end() ? fired->second.gone : CO::NONE;
	const int32_t f = gs->GetLuaSimFrame();
	// 13-092: the blast meets the bubbles first; what each unit takes is what its shelter lets through
	const int32_t ally = teamHandler.IsValidTeam(team) ? teamHandler.AllyTeam(team) : Doors::NO_UNIT;
	float burst[3] = {p[0], p[1], p[2]};
	ShieldsApi::BurstAt(projectile, burst);
	const int32_t blast = shields ? ShieldsApi::Blast(burst, v.radius, hit.damage, ally, attacker, "overcharge", v.vsStructure, v.vsCommand) : 0;
	// R7: every enemy the blast sphere reaches, its radius counted; no friendly damage
	for (const int32_t id : Doors::InSphere(p[0], p[1], p[2], v.radius + v.slack)) {
		CUnit* u = Doors::Unit(id);
		if (u == nullptr) continue;
		const float reach = math::sqrt(Sq(u->midPos.x - p[0]) + Sq(u->midPos.y - p[1]) + Sq(u->midPos.z - p[2])) - u->radius;
		if (reach > v.radius || teamHandler.AlliedTeams(u->team, team)) continue;
		const CO::Def* d = state.DefOf(u->unitDef->id);
		float amount = hit.damage;     // R8: fixed amounts
		if (d != nullptr && d->structure) amount = v.vsStructure;
		else if (d != nullptr && d->command) amount = v.vsCommand;
		if (shields) amount = ShieldsApi::Shelter(blast, id, amount);
		const Core::Damage::AreaHit area(id);
		Doors::Damage(*u, amount, Doors::Unit(attacker), static_cast<int32_t>(v.weapon));
		Log("[M1J] {\"tag\":\"shot_hit\",\"frame\":%d,\"victim\":%d,\"amount\":%.3f}", f, id, amount);
	}
	// Damage callbacks can remove a unit or change its ownership.
	const auto active = state.shells.find(projectile);
	const int32_t dying = dies && active != state.shells.end() && active->second.target == s.target ? s.target : CO::NONE;
	// PARITY:EC4a: the energy is an economy event, and the shield's kill comes when it is paid
	const CO::Drain owed{payer, team, hit.cost, 0, 0, dying, static_cast<int32_t>(v.weapon), gone};
	if (owed.cost > 0 && Economy::Active() && teamHandler.IsValidTeam(team)) {
		drains.Add(owed);
	} else {
		if (teamHandler.IsValidTeam(team)) {
			CTeam* t = teamHandler.Team(team);
			t->res.energy = std::max(0.0f, t->res.energy - hit.cost);
		}
		Paid(owed);
	}
	notes.push_back({"impact", {static_cast<float>(f), energy, static_cast<float>(split), hit.wanted, hit.damage, hit.cost, ground ? 1.0f : 0.0f}, ""});
	Log("[M1J] {\"tag\":\"shot_impact\",\"frame\":%d,\"E\":%.3f,\"split\":%d,\"wanted\":%.3f,\"damage\":%.3f,\"cost\":%.3f,\"ground\":%s}",
		f, energy, split, hit.wanted, hit.damage, hit.cost, ground ? "true" : "false");
}

// the army's count lets the shell go, and a shielded unit whose bubble it broke dies
void Commander::Paid(const CO::Drain& d) {
	state.Uncount(d.team);
	CUnit* aimed = d.target != CO::NONE ? Doors::Living(d.target) : nullptr;
	if (aimed == nullptr || teamHandler.AlliedTeams(aimed->team, d.team) || !ShieldsApi::BubbleDown(d.target)) return;
	Log("[M1J] {\"tag\":\"shot_shield_kill\",\"frame\":%d,\"unit\":%d}", gs->GetLuaSimFrame(), aimed->id);
	aimed->ForcedKillUnit(Doors::Unit(d.unit), false, true, d.weapon);   // no wreck
}

// PARITY:EC4a: what a landed shell owes is asked of the economy until it is paid; with its shooter gone (as CO19 counts it) it ends
// unpaid. The original's count of shells then never comes down, which ours does not copy.
void Commander::PayDrains() {
	for (auto it = drains.open.begin(); it != drains.open.end();) {
		CO::Drain& d = it->second;
		if (CO::Drains::Ended(d, gs->GetLuaSimFrame()) || !Economy::Active()) {
			state.Uncount(d.team);
			it = drains.open.erase(it);
			continue;
		}
		const float want = CO::Drains::Ask(d, static_cast<float>(Core::Rate::StepsPerSecond()));
		if (want > 0) Economy::Request(Doors::Now(), d.team, {0, want}, consumer, -1, static_cast<uint32_t>(it->first));
		++it;
	}
}

void Commander::Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
	Commander& r = *static_cast<Commander*>(self);
	const auto it = r.drains.open.find(static_cast<int32_t>(tag));
	if (it == r.drains.open.end()) {
		Economy::Running()->Done(false);
		return;
	}
	if (!CO::Drains::Grant(it->second, share, static_cast<float>(Core::Rate::StepsPerSecond()))) return;
	const CO::Drain d = it->second;
	r.drains.open.erase(it);
	r.Paid(d);
}

// the nearest enemy in sight within the shot's range that a manual-fire order may take (ties: the lower id)
int32_t Commander::NearestInReach(const CUnit& u, int32_t team, float range) const {
	const auto noRush = MatchStartApi::NoRushOf(u.team);   // DS-000268
	int32_t best = Doors::NO_UNIT;
	float bestD = 0;
	for (const int32_t id : Doors::InCylinder(u.pos.x, u.pos.z, range)) {
		const CUnit* t = Doors::Unit(id);
		if (teamHandler.AlliedTeams(t->team, team) || (t->losStatus[u.allyteam] & LOS_INLOS) == 0 || Refused(u.id, id) || SupComTargeting::IsWall(t) || !noRush.Contains(t->pos.x, t->pos.z)) continue;
		const float d = u.midPos.distance(t->midPos);
		if (best != Doors::NO_UNIT && (d > bestD || (d == bestD && id > best))) continue;
		best = id;
		bestD = d;
	}
	return best;
}

// test only (mod option kt1_portleavestest): a shot at a mobile unit under its bubble is sized to the bubble, a
// structure's to the minimum, no bubble leaves the wanted damage; with ample energy the hit is that size within the bounds;
// the defs flagged spc_oc_shield_dies are mobile (13-092)
void Commander::GameFrame(int frame) {
	if (portLeavesDone || frame <= 0 || gs->frameNum <= 0) return;
	portLeavesDone = true;
	if (!PortLeaves::Wanted("13-092")) return;
	const CO::Shot& v = state.values.shot;
	const float bubble = std::max(v.dmgMin, 1.0f) * 1.5f, wanted = v.dmgMin + 1.0f;
	bool ok = v.dmgMax >= v.dmgMin && v.dmgMax > 0;
	ok = ok && CO::BubbleWanted(v, bubble, false, wanted) == bubble;
	ok = ok && CO::BubbleWanted(v, bubble, true, wanted) == v.dmgMin;
	ok = ok && CO::BubbleWanted(v, 0.0f, false, wanted) == wanted;
	const float ample = (v.minStored + 1.0f) * 1.0e6f;
	const CO::Hit hit = CO::HitOf(v, ample, 1.0f, CO::BubbleWanted(v, bubble, false, wanted));
	ok = ok && hit.damage == std::max(v.dmgMin, std::min(v.dmgMax, bubble));
	int flagged = 0, mobile = 0;
	for (const UnitDef& d : unitDefHandler->GetUnitDefsVec()) {
		if (d.id <= 0 || !ShieldDies(d)) continue;
		flagged += 1;
		const CO::Def* cd = state.DefOf(d.id);
		mobile += (cd != nullptr && cd->mobile) ? 1 : 0;
	}
	ok = ok && flagged > 0 && mobile == flagged;
	LOG("[PL13] 13-092 overcharge vs shields %s (damage %.0f vs bubble %.0f, %d of %d flagged mobile)", ok ? "ok" : "FAIL", hit.damage, bubble, mobile, flagged);
}

void Commander::ShotFrame(int32_t f) {
	if (MatchFreezeApi::Frozen()) return;
	PayDrains();
	if (f % static_cast<int32_t>(state.values.arrival.tick) != 0) return;
	std::vector<int32_t> keys;
	for (const auto& [id, c] : state.units) keys.push_back(id);
	const size_t commanders = keys.size();
	for (const auto& [def, weapon] : shotDefs)
		for (int t = 0; t < teamHandler.ActiveTeams(); ++t)
			for (const CUnit* u : unitHandler.GetUnitsByTeamAndDef(t, def))
				if (state.units.count(u->id) == 0) keys.push_back(u->id);
	std::sort(keys.begin() + commanders, keys.end());   // a fixed order: synced
	for (const int32_t id : keys) {
		const auto c = state.units.find(id);
		CUnit* u = Doors::Unit(id);
		if (u == nullptr || u->isDead || (c != state.units.end() && (c->second.dead || c->second.arriving))) continue;
		const CO::Shot* shot = ShotOfDef(u->unitDef->id);
		if (shot == nullptr) continue;
		const CO::Shot& v = *shot;
		const bool open = ShotOpen(*u);
		// Current owner pays for new actions. Existing events retain their original owner.
		const int32_t team = u->team;
		const float energy = Energy(team);
		const CCommandQueue& q = Doors::Queue(*u);
		const bool armed = !q.empty() && q.front().GetID() == CMD_MANUALFIRE;
		const bool inactive = !open || u->beingBuilt || u->IsStunned() || u->GetTransporter() != nullptr;
		const bool reloading = std::any_of(u->weapons.begin(), u->weapons.end(), [&](const CWeapon* w) {
			return w != nullptr && w->weaponDef->id == static_cast<int>(v.weapon) && w->reloadStatus > gs->frameNum;
		});
		const auto last = state.lastShot.find(id);
		const auto status = CO::ReadShotStatus(v, f, last != state.lastShot.end() ? last->second : CO::NONE, energy, inactive, reloading);
		Doors::EditDescDisabled(*u, CMD_MANUALFIRE, status.manualPaused);
		const bool commander = state.IsCommand(u->unitDef->id);
		if (!commander) {
			Doors::EditDescDisabled(*u, SHOT_AUTO, !open);   // PARITY: both orders come and go with the upgrade
			if (!open && state.automatic.count(id) != 0) SetAuto(id, false);
		}
		static const SupComSimSwitch::Switch upgradedReach{"SupComAutoShotRange", true};   // 0: a Commander's automatic shot stays at 22
		float own = 0;
		for (const CWeapon* w : u->weapons)
			if (w != nullptr && w->weaponDef->id == static_cast<int>(v.weapon)) own = w->range;
		const float range = CO::AutoReach(v, own, commander, upgradedReach);
		// R2: became impossible. PARITY (OverchargeWeapon.lua:171-206, faf-re CUnitAttackTargetTask.cpp TASKSTATE_Complete): an
		// order short of energy stays while the unit closes in and aims, and fires if the energy is back by then. The one try on
		// target uses the order up: without the energy there is no shot. CommanderApi::ShotShort holds the weapon meanwhile.
		const bool wasted = armed && open && energy < v.minStored && std::any_of(u->weapons.begin(), u->weapons.end(), [&](const CWeapon* w) {
			return w != nullptr && w->weaponDef->id == static_cast<int>(v.weapon) && w->CanFire(false, false, false) && w->TryTarget(w->GetCurrentTarget());
		});
		if (wasted) {
			Doors::Order(*u, CMD_REMOVE, {static_cast<float>(q.front().GetTag())}, 0);   // this order alone
			continue;
		}
		if (armed && !open) {
			Doors::Order(*u, CMD_REMOVE, {static_cast<float>(CMD_MANUALFIRE)}, ALT_KEY);
			continue;
		}
		if (armed || status.autoPaused || state.automatic.count(id) == 0 || AtWork(*u, q)) continue;
		const CUnit* near = CGameHelper::GetClosestEnemyUnit(u, u->pos, range, u->allyteam);
		int32_t target = near != nullptr ? near->id : Doors::NO_UNIT;
		if (near != nullptr && (Refused(id, target) || SupComTargeting::IsWall(near) || !MatchStartApi::NoRushOf(team).Contains(near->pos.x, near->pos.z))) target = NearestInReach(*u, team, range);
		if (target != Doors::NO_UNIT) Doors::Order(*u, CMD_INSERT, {0.0f, static_cast<float>(CMD_MANUALFIRE), 0.0f, static_cast<float>(target)}, ALT_KEY);
	}
}

void Commander::ShooterGone(int32_t id) {
	shooters.Lost(id, gs->GetLuaSimFrame());
	drains.Lost(id, gs->GetLuaSimFrame());
}

void Commander::ShotForget(int32_t id) {
	state.ForgetTarget(id);
	drains.ForgetTarget(id);
	if (shooters.Waits(id) || drains.Waits(id)) {   // a draw only when it matters
		if (EcoFrameApi::HasNoBlast(id)) ShooterGone(id);
		else {
			const int32_t step = gs->GetLuaSimFrame() + CO::ShooterStays(gsRNG.NextFloat(), Core::Rate::StepsPerSecond());
			shooters.Lost(id, step);
			drains.Lost(id, step);
		}
	}
	state.automatic.erase(id);
	state.lastShot.erase(id);
}

} // namespace KT1
