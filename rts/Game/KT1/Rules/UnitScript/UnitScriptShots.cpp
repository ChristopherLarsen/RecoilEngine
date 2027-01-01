/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: aiming and firing (scripts/m3_unit.lua, pm/aim.lua). REQ CMB-002 v1: the turret turns towards the target at
// the weapon's yaw rate, fire is allowed within the fire tolerance, never beyond the arc.
#pragma GCC optimize("fp-contract=off")

#include "streflop_cond.h"
#include <algorithm>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Projectiles/FiringSpread.h"
#include "Game/KT1/Core/StillHide/StillHide.h"
#include "Game/KT1/Rules/Cues/CueSim.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/StillHide/StillHideApi.h"
#include "Game/KT1/Rules/TimedRules/TimedRulesApi.h"
#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptSim.h"
#include "Lua/SupComTargeting.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "System/Log/ILog.h"

using namespace KT1::UnitScripts;
namespace US = KT1::Core::UnitScript;
namespace Ara = KT1::Core::UnitAnim::AraCommander;

namespace {

constexpr float REARM_GAP_S = 1.0f;   // DESIGN: both scripts, seconds (30 frames in the Lua)
constexpr float PITCH_TOLERANCE = 0.02f;   // PLACEHOLDER: aim.lua's floor of the pitch tolerance, radians

// the charge rule (GG.Charge) and the store, for one weapon
struct World final : US::ShotWorld {
	World(const CUnit* u, int w) : unit(u), weapon(w) {}
	bool HasCharge() override { return KT1::TimedRules::ChargeActive(); }
	void Wind(float progress) override {
		KT1::TimedRules::ChargeWind(unit->id, weapon + 1, progress);   // numbered from 1, as in Lua
		if (KT1::Cues::CueSim* sim = KT1::Cues::ActiveSim()) sim->ChargeWind(unit->id, weapon + 1, progress);   // the charge's sound (23-007)
	}
	bool Ready() override { return KT1::TimedRules::ChargeReady(unit->id, weapon + 1); }
	bool Fire() override { return KT1::TimedRules::ChargeFire(unit->id, weapon + 1); }
	bool Pay(float energy) override { return teamHandler.Team(unit->team)->UseResources({0.0f, energy}); }
	float Speed() override { return unit->reloadSpeed; }
	const CUnit* unit;
	int weapon;
};

} // namespace

const CKT1UnitScript::WeaponDef* CKT1UnitScript::Weapon(int weapon) const {
	return (weapon >= 0 && weapon < static_cast<int>(definition->weapons.size())) ? &definition->weapons[weapon] : nullptr;
}

int CKT1UnitScript::AimFromWeapon(int weapon) {
	const WeaponDef* w = Weapon(weapon);
	return w != nullptr ? w->aimFrom : definition->base;
}

int CKT1UnitScript::MuzzlePiece(int weapon, int k) const {
	const WeaponDef* w = Weapon(weapon);
	return w == nullptr ? definition->base : US::EmissionPiece(w->muzzle, w->muzzles, k);
}

int CKT1UnitScript::TubePiece(int weapon, int k) const {
	const int piece = MuzzlePiece(weapon, k);
	return piece == definition->base ? -1 : piece;   // DESIGN: -1 none
}

int CKT1UnitScript::QueryWeapon(int weapon) {
	const WeaponDef* w = Weapon(weapon);
	if (w == nullptr) return definition->base;
	if (weapon == 0 && definition->vtol.Twin())
		return US::RocketVtol::Tip(w->muzzle, definition->vtol.otherMuzzle, state->shots[weapon].shots);
	if (definition->crane.Active() && US::CraneBattery::Tube(state->shots[weapon].shots) == 1)
		return definition->crane.secondMuzzle;
	return US::EmissionPiece(w->muzzle, w->muzzles, TubeSlot(weapon));   // no list: the one muzzle
}

int CKT1UnitScript::TubeSlot(int weapon) const {
	const WeaponDef& w = definition->weapons[weapon];
	const US::ShotState& s = state->shots[weapon];
	const int f = gs->GetLuaSimFrame();
	const CWeapon* gun = weapon < static_cast<int>(unit->weapons.size()) ? unit->weapons[weapon] : nullptr;
	const int perShot = gun != nullptr ? gun->projectilesPerShot : 1;
	if (w.order != US::BarrelOrder::Alternate && !w.muzzles.empty() && gun != nullptr) return US::SalvoSlot(s, f, gun->salvoSize, gun->salvoLeft, perShot);
	return US::ShotSlot(s, f, perShot);
}

bool CKT1UnitScript::HasBlockShot(int weapon) const { return definition->kind == Base::Combat; }

// R3, R4: the turret stops at the edge of its arc; a bearing beyond it by more than the tolerance is out of reach
// A turret on another turret measures its bearing and its arc from that one, as the original's aim manipulator does from its
// bone's parent; `yaw` is the piece's own angle
bool CKT1UnitScript::Reach(const WeaponDef& w, float heading, float pitch, float& yaw, float& pit) {
	if (w.carrier >= 0) heading = US::CarriedYaw(heading, TurnedAngle(w.carrier, 1));
	const float reachYaw = std::min(w.yawRange + w.yaw2Range, float(math::PI));   // port 06-113: both joints together
	yaw = US::ArcYaw(heading, w.yawCentre, reachYaw);   // port 06-001: the arc sits on its centre, not always the bow
	pit = std::max(w.pitchCentre - w.pitchRange, std::min(w.pitchCentre + w.pitchRange, pitch));   // CMB-026 R1, R4
	if (w.elevation) pit = std::max(w.elevMin, std::min(w.elevMax, pitch));
	return US::WithinTolerance(math::fabs(US::WrapAngle(heading - yaw)), w.tolerance)
		&& US::PitchOnTarget(math::fabs(pitch - pit), std::max(w.tolerance, PITCH_TOLERANCE), w.yawOnly);
}

// port 06-113: the upper joint takes the bearing as far as its arc allows, the gun's yaw the rest
void CKT1UnitScript::TurnYaw(const WeaponDef& w, float yaw) {
	if (w.yaw2 >= 0) {
		const float upper = US::UpperYaw(yaw, w.yawCentre, w.yaw2Range);   // port 06-001: the centre is the upper joint's
		TurnInArc(w.yaw2, w.yaw2Rate, upper, w.yawCentre, w.yaw2Range);
		yaw = US::WrapAngle(yaw - upper);
	}
	if (w.yaw < 0) return;
	const float stands = w.aft ? float(math::PI) : 0.0f;
	const float heading = US::WrapAngle(yaw - stands);
	const float centre = w.yaw2 >= 0 ? 0.0f : US::WrapAngle(w.yawCentre - stands);   // on an upper joint it turns about that one's front
	TurnInArc(w.yaw, w.yawRate, heading, centre, w.yawRange);
	if (definition->pairedYaw >= 0) TurnInArc(definition->pairedYaw, w.yawRate, heading, centre, w.yawRange);
}

void CKT1UnitScript::AimWeapon(int weapon, float heading, float pitch) {
	const WeaponDef* w = Weapon(weapon);
	if (w == nullptr) { unit->weapons[weapon]->AimScriptFinished(true); return; }
	ProbeAim(weapon, pitch);
	State& s = *state;
	const int f = gs->GetLuaSimFrame();
	if (SpecialShot(*w) && !Ara::AimShot(s.special, ReadShot(weapon), definition->shotMinEnergy, f, KT1::Core::Rate::Steps(REARM_GAP_S))) {   // REQ CMD-005 v4 R4
		unit->weapons[weapon]->AimScriptFinished(false);
		return;
	}
	if (TorsoAtWork() && w->yaw == definition->weapons[0].yaw) {   // the torso is the work's; the gun on it is off meanwhile (13-096)
		unit->weapons[weapon]->AimScriptFinished(false);
		return;
	}
	heading = Wrap(heading);
	float yaw = 0, pit = 0;
	const bool reach = Reach(*w, heading, pitch, yaw, pit);
	if (w->yawOnly) pitch = pit;   // from here on the pitch its arc allows
	// Test the target against the existing arc first. Only the launcher and its
	// alignment check use the lofted pitch, including subsequent AimPoll calls.
	if (definition->crane.Active()) pitch = pit = US::CraneBattery::LaunchPitch(pit);
	const auto drop = [&] { std::erase_if(s.aims, [&](const AimWait& a) { return definition->weapons[a.weapon].mount == w->mount; }); };
	if (definition->animated) {
		Wake();
		s.unit.W[weapon].aimFrame = f;
		drop();   // Signal comes before the reach test, and the pieces turn as far as the arc allows
		TurnYaw(*w, yaw);
		if (w->pitch >= 0) {
			const float up = w->aft ? 1.0f : -1.0f;   // a barrel that points to the stern rises the other way round its axle
			Turn(w->pitch, 0, w->pitchRate, up * (pit - w->rest));
			if (w->barrelb >= 0) Turn(w->barrelb, 0, w->pitchRate, up * pit);
		}
		if (!reach) {
			unit->weapons[weapon]->AimScriptFinished(false);
			if (w->carrier < 0) return;   // a carried gun waits: its carrier may still turn the arc onto the target
		}
	} else {
		if (definition->commandUnit && weapon < static_cast<int>(s.unit.W.size())) s.unit.W[weapon].aimFrame = f;   // torso-rest: RestCommandTorso reads it
		if (!reach) { unit->weapons[weapon]->AimScriptFinished(false); return; }
		drop();
		TurnYaw(*w, yaw);
		if (w->pitch >= 0) Turn(w->pitch, 0, w->pitchRate, -pit);
	}
	const int wait = AimPoll(*w, s.shots[weapon], heading, pitch);
	if (wait == 0) unit->weapons[weapon]->AimScriptFinished(true);
	else s.aims.push_back({weapon, f + wait, heading, pitch});
}

// R2: ready as soon as the pieces are within the tolerance. Otherwise the frames to the next look: a piece turns at most its
// rate, so all but the last of the frames it needs are skipped.
// The pieces are read as they stand after this frame's turn: a target that crosses is asked for again every frame or two, and
// a turret that keeps up with it would else always be found one step behind and never be ready
int CKT1UnitScript::AimPoll(const WeaponDef& w, const US::ShotState& s, float heading, float pitch) {
	const float ptol = std::max(w.tolerance, PITCH_TOLERANCE);
	const bool packed = definition->animated && w.shot.unpack && s.deploy < 1;   // R7: never ready below 1
	float ey = 0, ep = 0;
	bool ok = !packed;
	if (w.yaw >= 0) {
		const float upper = w.yaw2 >= 0 ? TurnedAngle(w.yaw2, 1) : 0.0f;   // port 06-113: the two joints add
		const float under = w.carrier >= 0 ? TurnedAngle(w.carrier, 1) : 0.0f;
		const float stands = w.aft ? float(math::PI) : 0.0f;
		ey = US::BearingError(math::fabs(Wrap(TurnedAngle(w.yaw, 1) + stands + upper + under - heading)), pitch, math::cos(pitch));
		ok = ok && US::WithinTolerance(ey, US::SteepAim(pitch) ? ptol : w.tolerance);
	}
	if (w.pitch >= 0) { ep = math::fabs(Wrap((w.aft ? 1.0f : -1.0f) * TurnedAngle(w.pitch, 0) + w.rest - pitch)); ok = ok && US::PitchOnTarget(ep, ptol, w.yawOnly); }
	if (ok) {   // it fires from where it was found on its target
		if (w.carrier >= 0) TakeTurn(w.carrier, 1);
		if (w.yaw >= 0) TakeTurn(w.yaw, 1);
		if (w.yaw2 >= 0) TakeTurn(w.yaw2, 1);
		if (w.pitch >= 0) TakeTurn(w.pitch, 0);
		if (w.barrelb >= 0) TakeTurn(w.barrelb, 0);
		return 0;
	}
	if (packed || !definition->animated || w.carrier >= 0) return 1;   // a carrier turns at its own rate: look every frame
	float bound = 0;
	if (w.yaw >= 0) bound = std::max(bound, (ey - w.tolerance) / ((w.yawRate + (w.yaw2 >= 0 ? w.yaw2Rate : 0.0f)) / float(GAME_SPEED)));
	if (w.pitch >= 0 && !w.yawOnly) bound = std::max(bound, (ep - ptol) / (w.pitchRate / float(GAME_SPEED)));
	const float skip = math::floor(bound) - 1;
	constexpr float MOST = 1e6f;   // DESIGN: aim.lua's bound of a usable count
	return (skip >= 2 && skip < MOST) ? static_cast<int>(skip) : 1;   // DESIGN: two frames or more
}

void CKT1UnitScript::PollAims(int f) {
	State& s = *state;
	for (size_t i = 0; i < s.aims.size(); ) {
		const AimWait a = s.aims[i];
		if (const WeaponDef& w = definition->weapons[a.weapon]; w.carrier >= 0) {   // the carrier has turned since: correct for it
			if (!unit->weapons[a.weapon]->HaveTarget()) { s.aims.erase(s.aims.begin() + i); continue; }
			float yaw = 0, pit = 0;
			Reach(w, a.heading, a.pitch, yaw, pit);
			TurnYaw(w, yaw);
		}
		const int wait = f < a.frame ? -1 : AimPoll(definition->weapons[a.weapon], s.shots[a.weapon], a.heading, a.pitch);
		if (wait == 0) {
			s.aims.erase(s.aims.begin() + i);
			unit->weapons[a.weapon]->AimScriptFinished(true);
			continue;
		}
		if (wait > 0) s.aims[i].frame = f + wait;
		++i;
	}
}

// a weapon without a target is not asked to shoot, so the end of its charge is looked for here
void CKT1UnitScript::PollCharges(int f) {
	namespace Move = KT1::Core::Move;
	if (!charges.open && Move::Light(Move::LIGHT_CHARGES)) {
		if (Move::Light(Move::LIGHT_CHECK) && US::ChargeWatch::Charged(state->shots))
			LOG_L(L_ERROR, "[KT1Light] MISMATCH charges f=%d unit=%d: a gun stands charged unasked", f, unit->id);
		else return;
	}
	State& s = *state;
	for (size_t i = 0; i < s.shots.size() && i < unit->weapons.size(); ++i) {
		US::ShotState& shot = s.shots[i];
		CWeapon* gun = unit->weapons[i];
		if (shot.readyAt == US::UNSET || gun->HaveTarget()) continue;
		const int reload = US::LiveReload(gun->reloadTime, unit->reloadSpeed, GAME_SPEED);   // as CWeapon::UpdateFire
		const US::ShotDef& d = definition->weapons[i].shot;
		const int next = US::LoseTarget(d, shot, f, reload, GAME_SPEED, !SupComTargeting::LossUnseen(gun, d.muzzle > 0));
		if (next != US::UNSET) gun->reloadStatus = std::max(gun->reloadStatus, next);
		if (next != US::UNSET && gun->kt1SharedClock) KT1::Core::Projectiles::ShareClock(unit->weapons, next);   // V19
		if (shot.readyAt == US::UNSET && i < s.unit.W.size()) s.unit.W[i].charging = false;
	}
	charges.Looked(s.shots);
}

// ORD-002 R4: hold fire, also against an explicit attack order (the combat fixtures' turrets excepted)
bool CKT1UnitScript::HoldsFire(const WeaponDef& w) const {
	return US::FireHeld(unit->fireState == FIRESTATE_HOLDFIRE, definition->holdExempt, w.manual);
}

// DS-000074: what the special shot's gate reads, as CommanderScript's ReadShot
Ara::ShotInput CKT1UnitScript::ReadShot(int weapon) const {
	return {teamHandler.Team(unit->team)->res.energy, state->building, ParamIs1(unit, "cmd_upgrading"),
		unit->weapons[weapon]->Kt1GunUnderWater(), ParamIs1(unit, "cmd_arriving")};
}

// 13-096, REQ CMD-006 v4 R8: a command unit on the plain script holds its gun while it builds, or stands on a work order
bool CKT1UnitScript::CommandWorking() const {
	const Command* c = KT1::UnitScripts::FirstCommand(unit);
	const int id = c != nullptr ? c->GetID() : CMD_STOP;
	const bool work = id < 0 || id == CMD_REPAIR || id == CMD_RECLAIM || id == CMD_CAPTURE || id == CMD_RESURRECT;
	return KT1::Core::UnitAnim::AraCommander::Working(state->building, KT1::Core::StillHide::Moves(unit->speed.SqLength(), GAME_SPEED), work);
}

bool CKT1UnitScript::BlockShot(int weapon, const CUnit* target, bool) {
	const WeaponDef* w = Weapon(weapon);
	if (w == nullptr) return false;
	charges.Asked();
	US::ShotState& s = state->shots[weapon];
	World world(unit, weapon);
	const int f = gs->GetLuaSimFrame(), id = target != nullptr ? target->id : US::NO_TARGET;
	if (HoldsFire(*w)) return true;   // before the charge: a held gun does not wind up
	if (KT1::StillHideApi::Hidden(unit->id)) return true;   // PARITY: XSL0101_script.lua: the hidden scout's gun is disabled
	if (definition->surfaceGuns) {
		const auto* boat = dynamic_cast<const CSupComGroundMoveType*>(unit->moveType);
		if (boat != nullptr && US::DiveHeld(true, unit->weapons[weapon]->weaponDef->fireSubmersed, boat->BelowSurface())) return true;
	}
	if (definition->deckGunOpenS > 0 && !unit->weapons[weapon]->weaponDef->fireSubmersed) {   // N40
		const auto* boat = dynamic_cast<const CSupComGroundMoveType*>(unit->moveType);
		if (boat != nullptr && boat->DeckGunShut(definition->deckGunOpenS * GAME_SPEED)) return true;
	}
	if (SpecialShot(*w) && Ara::BlockShot(state->special, ReadShot(weapon), definition->shotMinEnergy, f, definition->shotLaunchDelay)) return true;
	if (definition->animated) {
		if (w->shot.aimCharge > 0) state->unit.W[weapon].charging = true;   // the glow and the idle test
		if (US::BlockAim(w->shot, s, id, f)) return true;
	}
	if (weapon == 0 && definition->commandUnit && CommandWorking()) return true;   // 13-096 (REQ CMD-006 v4 R8)
	if (US::MoveBlocks(US::NeedsStill(w->shot), unit->speed.Length())) return true;   // 06-019: no fire on the move
	const SWeaponTarget& aimed = unit->weapons[weapon]->GetCurrentTarget();
	if (target != nullptr || aimed.type == Target_Pos) {   // CMB-003 R4: inside the minimum range
		const float3& at = target != nullptr ? target->pos : aimed.groundPos;
		if (US::TooClose(w->rangeMin, at.x - unit->pos.x, at.z - unit->pos.z)) return true;
	}
	const bool blocked = US::BlockSalvo(w->shot, s, id, f, GAME_SPEED, world);
	if (blocked && w->shot.charge > 0 && f < s.readyAt) unit->weapons[weapon]->Kt1HoldBusy(gs->frameNum + s.readyAt - f);   // CO1: the unit is busy while it charges
	return blocked;
}

// The rail breech and its marker live inside the armour. Cast only on fire,
// in each piece's own frame, so a turned outlet or deployed gear is included.
// Only move the flash. The simulation still owns the shot origin and timing.
float CKT1UnitScript::RailFlashOffset(int piece) const {
	const auto tip = GetPieceTransform(piece);
	const float3 end = tip * FwdVector;
	float last = 0;
	for (const auto* part : pieces) {
		const auto* mesh = part->original;
		if (mesh == nullptr || !mesh->HasGeometryData()) continue;
		const auto inverse = part->GetModelSpaceTransform().InvertAffine();
		const float3 origin = inverse * tip.t;
		const float3 dir = inverse * end - origin;
		const auto& ids = mesh->GetIndicesVec();
		const auto& vertices = mesh->GetVerticesVec();
		constexpr size_t TRI = 3;   // DESIGN: S3O indices per triangle
		for (size_t i = 0; i + TRI <= ids.size(); i += TRI) {
			const auto a = ids[i], b = ids[i+1], c = ids[i+2];
			if (a >= vertices.size() || b >= vertices.size() || c >= vertices.size()) continue;
			last = std::max(last, US::RocketVtol::Exit(origin, dir, vertices[a].pos, vertices[b].pos, vertices[c].pos));
		}
	}
	return last + US::RocketVtol::FLASH_CLEARANCE;
}

void CKT1UnitScript::MuzzleEffect(const WeaponDef& w, int piece) {
	float3 pos, dir;
	if (w.effect.empty() || !GetEmitDirPos(piece, pos, dir)) return;
	// a muzzle piece with a vertex says itself where the barrel points
	if (w.rest != 0 && pieces[piece]->original != nullptr && pieces[piece]->original->GetVerticesVec().empty())
		dir = US::AlongBarrel(dir, math::cos(w.rest), math::sin(w.rest));
	// DESIGN: independent rail on mount 2.
	if (definition->vtol.Active() && w.mount == 2) pos += dir * RailFlashOffset(piece);
	SpawnEffect(w.effect, unit->GetObjectSpacePos(pos), unit->GetObjectSpaceVec(dir));
}

float3 CKT1UnitScript::DefenceFlash(int weapon, int k, const float3* at) {
	float3 pos = unit->relMidPos, dir = FwdVector;
	GetEmitDirPos(MuzzlePiece(weapon, k), pos, dir);
	pos = unit->GetObjectSpacePos(pos);
	const WeaponDef* w = Weapon(weapon);
	if (w != nullptr && !w->effect.empty())
		SpawnEffect(w->effect, pos, at != nullptr ? (*at - pos).SafeNormalize() : unit->GetObjectSpaceVec(dir));
	return pos;
}

void CKT1UnitScript::FireWeapon(int weapon) {
	if (Weapon(weapon) == nullptr || !definition->animated) return;
	state->shots[weapon].cstart = US::UNSET;
	state->unit.W[weapon].charging = false;
}

// DS-000071: every shot of a salvo has its own flash and kick (WVFX-AA-001 R6, WVFX-T1D-001 R3)
void CKT1UnitScript::Shot(int weapon) {
	const WeaponDef* w = Weapon(weapon);
	if (w == nullptr) return;
	KT1::StillHideApi::Fired(unit->id);
	if (SpecialShot(*w)) state->special.armedAt = -1;   // the next shot arms again
	US::ShotState& s = state->shots[weapon];
	const bool first = US::CountShot(s, gs->GetLuaSimFrame());
	if (first && definition->hasLayers) ReloadFired(weapon);
	if (definition->hatches.Active()) HatchFired(weapon);
	// UpdateSalvo queries the piece again after this call; both see this shot's muzzle
	if (US::Flashes(w->muzzles.size(), s)) MuzzleEffect(*w, QueryWeapon(weapon));
	if (!first || !definition->animated) return;   // one kick a shot
	if (weapon == 0 && definition->crane.Active()) {
		ProbeKicks(weapon, {US::CraneBattery::Tube(s.shots)});
		return;
	}
	const CWeapon* gun = unit->weapons[weapon];
	std::vector<int> list;
	US::Kicked(w->order, w->barrelCount, s.shots, list, w->muzzles.empty() ? 1 : gun->projectilesPerShot);   // one muzzle: one kick
	ProbeKicks(weapon, list);
	if (w->hideFired)
		for (const int k : list) if (k < static_cast<int>(w->barrels.size())) SetVisibility(w->barrels[k], false);
	if (!w->kicks) return;
	// The deadline has already been set, including speed modifiers. A buff
	// triggered by this event may have changed the next cycle's base time.
	// Within a salvo the barrel is home again for the next shot.
	const int remaining = gun->salvoLeft > 0 ? 0 : gun->reloadStatus - gs->frameNum;
	const float reload = static_cast<float>(std::max(0, remaining)) / GAME_SPEED;
	for (const int k : list) {
		const int barrel = k < static_cast<int>(w->barrels.size()) ? w->barrels[k] : -1;
		const int tube = w->kickers.empty() ? w->gunKick : w->kickers[(s.shots - 1) % w->kickers.size()];
		Kick(*w, (tube >= 0 && !w->rack) ? tube : barrel, reload);
	}
}

// PARITY:lua DefaultProjectileWeapon: RackBones HideMuzzle, RackSalvoFireReadyState shows every muzzle again
void CKT1UnitScript::ShowReloaded() {
	for (size_t i = 0; i < definition->weapons.size() && i < unit->weapons.size(); ++i) {
		const WeaponDef& w = definition->weapons[i];
		if (!w.hideFired || unit->weapons[i]->salvoLeft > 0 || unit->weapons[i]->reloadStatus > gs->frameNum) continue;
		for (const int piece : w.barrels) if (!pieces[piece]->GetScriptVisible()) SetVisibility(piece, true);
	}
}

// R5, R6: back along the barrel, hold, home
void CKT1UnitScript::Kick(const WeaponDef& w, int piece, float reload) {
	if (piece < 0) return;
	const KickDef& k = w.kick;
	// These barrels slide in the yaw parent's frame. Follow the current elevation.
	const bool elevated = definition->pairedYaw >= 0 || (definition->vtol.Active() && w.mount == 2);
	const float angle = elevated ? -SafeGetPiece(piece)->GetRotation().x : k.angle;
	const float c = math::cos(angle), sn = math::sin(angle);
	Move(piece, 2, k.out * c, -k.back * c);   // DESIGN: the z axis
	if (angle != 0) Move(piece, 1, k.out * sn, -k.back * sn);
	// a slow gun is seen reloading: the barrel runs out again over most of the reload instead of snapping home
	constexpr float SLOW_RELOAD = 2.0f;   // DESIGN: seconds from which a reload is long enough to show
	constexpr float RUN_OUT = 0.7f;       // DESIGN: share of the reload the run-out takes
	float home = k.home;
	if (reload >= SLOW_RELOAD && k.back != 0) home = std::min(home, math::fabs(k.back) / (reload * RUN_OUT));
	// A new animation on this piece supersedes its previous return timer.
	std::erase_if(state->homes, [piece](const Home& h) { return h.piece == piece; });
	state->homes.push_back({piece, gs->GetLuaSimFrame() + US::SleepFrames(k.holdMs, GAME_SPEED), home * c, angle != 0 ? home * sn : 0.0f});
}
