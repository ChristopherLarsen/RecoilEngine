/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "WeaponLoader.h"
#include "WeaponMemPool.h"
#include "WeaponDef.h"
#include "BeamLaser.h"
#include "BombDropper.h"
#include "Cannon.h"
#include "DGunWeapon.h"
#include "EmgCannon.h"
#include "FlameThrower.h"
#include "LaserCannon.h"
#include "LightningCannon.h"
#include "MeleeWeapon.h"
#include "MissileLauncher.h"
#include "NoWeapon.h"
#include "PlasmaRepulser.h"
#include "Rifle.h"
#include "StarburstLauncher.h"
#include "TorpedoLauncher.h"

#include "Game/KT1/Core/UnitScript/Shots.h" // KT1 hook: simulation period rounding
#include "Game/KT1/Core/Projectiles/FiringSpread.h" // KT1 port 06-021
#include "Game/TraceRay.h" // Collision::*
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

#include "System/Misc/TracyDefs.h"
#include "System/SpringMath.h"

#include <cstdlib>

static std::vector<uint8_t> udWeaponCounts;

WeaponMemPool weaponMemPool;

static_assert((sizeof(UnitDef::weapons) / sizeof(UnitDef::weapons[0])) == MAX_WEAPONS_PER_UNIT, "");
static_assert(MAX_WEAPONS_PER_UNIT < std::numeric_limits<decltype(udWeaponCounts)::value_type>::max(), "");

void CWeaponLoader::InitStatic(const CUnitDefHandler *udh) {
	udWeaponCounts.clear();
	udWeaponCounts.resize(udh->NumUnitDefs() + 1, MAX_WEAPONS_PER_UNIT + 1);
	weaponMemPool.reserve(128);
}
void CWeaponLoader::KillStatic() {
	udWeaponCounts.clear();
	udWeaponCounts.shrink_to_fit();
	weaponMemPool.clear();
}



void CWeaponLoader::LoadWeapons(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const UnitDef* unitDef = unit->unitDef;

	assert(unitDef->id < udWeaponCounts.size());
	auto& wc = udWeaponCounts[unitDef->id];

	// initialize only once per unitdef as this function deals with units and not their defs
	if (wc > MAX_WEAPONS_PER_UNIT)
		wc = unitDef->NumWeapons();

	// unitDef->NumWeapons() is guaranteed to be <= MAX_WEAPONS_PER_UNIT
	unit->weapons.reserve(wc);

	for (size_t i = 0, cwc = 0; cwc < wc && i < MAX_WEAPONS_PER_UNIT; ++i) {
		CWeapon* weapon = LoadWeapon(unit, unitDef->GetWeapon(i).def);
		if (!weapon)
			continue;

		weapon->SetWeaponNum(unit->weapons.size());
		unit->weapons.push_back(weapon);
		++cwc;
	}
}

void CWeaponLoader::InitWeapons(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const UnitDef* unitDef = unit->unitDef;

	for (size_t n = 0; n < unit->weapons.size(); n++) {
		InitWeapon(unit, unit->weapons[n], &unitDef->GetWeapon(n));
	}
}

void CWeaponLoader::FreeWeapons(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (CWeapon*& w: unit->weapons) {
		weaponMemPool.free(w);
	}

	unit->weapons.clear();
}



CWeapon* CWeaponLoader::LoadWeapon(CUnit* owner, const WeaponDef* weaponDef)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (weaponDef->isNulled)
		return (weaponMemPool.alloc<CNoWeapon>(owner, weaponDef));

	switch (weaponDef->type[0]) {
		case 'C': { return (weaponMemPool.alloc<CCannon>(owner, weaponDef)); } break; // "Cannon"
		case 'R': { return (weaponMemPool.alloc<CRifle >(owner, weaponDef)); } break; // "Rifle"

		case 'M': {
			// "Melee" or "MissileLauncher"
			switch (weaponDef->type[1]) {
				case 'e': { return (weaponMemPool.alloc<CMeleeWeapon    >(owner, weaponDef)); } break;
				case 'i': { return (weaponMemPool.alloc<CMissileLauncher>(owner, weaponDef)); } break;
			}
		} break;
		case 'S': {
			// "Shield" or "StarburstLauncher"
			switch (weaponDef->type[1]) {
				case 'h': { return (weaponMemPool.alloc<CPlasmaRepulser   >(owner, weaponDef)); } break;
				case 't': { return (weaponMemPool.alloc<CStarburstLauncher>(owner, weaponDef)); } break;
			}
		} break;

		case 'F': { return (weaponMemPool.alloc<CFlameThrower>(owner, weaponDef       )); } break; // "Flame"
		case 'A': { return (weaponMemPool.alloc<CBombDropper >(owner, weaponDef, false)); } break; // "AircraftBomb"

		case 'T': {
			// "TorpedoLauncher"
			if (owner->unitDef->canfly && !weaponDef->submissile)
				return (weaponMemPool.alloc<CBombDropper>(owner, weaponDef, true));

			return (weaponMemPool.alloc<CTorpedoLauncher>(owner, weaponDef));
		} break;
		case 'L': {
			// "LaserCannon" or "LightningCannon"
			switch (weaponDef->type[1]) {
				case 'a': { return (weaponMemPool.alloc<CLaserCannon    >(owner, weaponDef)); } break;
				case 'i': { return (weaponMemPool.alloc<CLightningCannon>(owner, weaponDef)); } break;
			}
		} break;

		case 'B': { return (weaponMemPool.alloc<CBeamLaser>(owner, weaponDef)); } break; // "BeamLaser"
		case 'E': { return (weaponMemPool.alloc<CEmgCannon>(owner, weaponDef)); } break; // "EmgCannon"
		case 'D': {
			// "DGun"
			// NOTE: no special connection to UnitDef::canManualFire
			// (any type of weapon may be slaved to the button which
			// controls manual firing) or the CMD_MANUALFIRE command
			return (weaponMemPool.alloc<CDGunWeapon>(owner, weaponDef));
		} break;
		default: {} break;
	}

	LOG_L(L_ERROR, "[%s] unit \"%s\" has unknown weapon-type \"%s\", using NoWeapon", __func__, owner->unitDef->name.c_str(), weaponDef->type.c_str());
	return (weaponMemPool.alloc<CNoWeapon>(owner, weaponDef));
}

void CWeaponLoader::InitWeapon(CUnit* owner, CWeapon* weapon, const UnitDefWeapon* defWeapon)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const WeaponDef* weaponDef = defWeapon->def;

	weapon->reloadTime = KT1::Core::UnitScript::PeriodFrames(weaponDef->reload * GAME_SPEED,
		weaponDef->customParams.contains("fire_period"), GAME_SPEED);
	weapon->projectileSpeed = weaponDef->projectilespeed;

	weapon->accuracyError = weaponDef->accuracy;
	weapon->sprayAngle = weaponDef->sprayAngle;
	// KT1 hook: port 06-021 firing randomness: customParams.spread (degrees) becomes the spray
	{
		const auto& cp = weaponDef->customParams;
		const auto num = [&cp](const char* k) { const auto it = cp.find(k); return (it == cp.end()) ? 0.0f : (float)std::atof(it->second.c_str()); };
		const auto arc = cp.find("arc");
		const float deg = KT1::Core::Projectiles::SpreadDegrees(num("spread"), num("firing_randomness"));   // BAL-FR-DIRECT
		if (KT1::Core::Projectiles::SpreadIsAngular(deg, arc != cp.end() && arc->second == "high", num("fixed_spread_radius"), weapon->sprayAngle))
			weapon->sprayAngle = KT1::Core::Projectiles::SprayFromSpread(math::sin(deg * math::DEG_TO_RAD));
		// KT1 hook: port 06-108 customParams.spread_moving (degrees) is the spread while the unit moves
		weapon->kt1SprayStill = weapon->sprayAngle;
		if (const float mdeg = KT1::Core::Projectiles::SpreadDegrees(num("spread_moving"), num("firing_randomness_moving")); cp.find("spread_moving") != cp.end() || mdeg > 0.0f)   // BAL-FR-MOVING
			weapon->kt1SprayMoving = KT1::Core::Projectiles::SprayFromSpread(math::sin(mdeg * math::DEG_TO_RAD));
		// KT1 hook: port 06-111 salvo stops when the target is lost
		weapon->kt1SalvoStopsOnLoss = (num("salvo_stops_on_target_loss") != 0.0f);
		weapon->kt1BeamEndsOnLoss = weaponDef->type == "BeamLaser" && num("beam_ends_on_target_loss") != 0.0f;   // KT1 hook: WVFX-BEAM-001 v8 R5
		// KT1 hook: DS-000108 customParams.fire_tolerance (degrees) sets how far the bearing may move between two aims
		weapon->kt1ReaimStepSq = KT1::Core::Projectiles::ReaimStepSq(num("fire_tolerance"), cp.find("fire_tolerance") != cp.end());
		// KT1 hook: customParams.rack_timeout (seconds) keeps a cut-short rack's shots; PARITY: blueprints state 10 s
		weapon->kt1RackTimeout = int((cp.find("rack_timeout") != cp.end() ? num("rack_timeout") : 10.0f) * GAME_SPEED);
		weapon->kt1RackReload = int(num("rack_reload") * GAME_SPEED + 0.5f);   // KT1 hook: CO1 the unit is busy while the rack reloads
		// KT1 hook: port 06-075 customParams.enhancement names the upgrade that fits this weapon: off until installed
		weapon->kt1Kamikaze = (num("kamikaze") != 0.0f);   // KT1 port 06-044
		weapon->kt1TargetBeam = (num("target_beam") != 0.0f);   // KT1 port 06-046
		weapon->kt1PrefersPrimary = (num("prefers_primary") != 0.0f);   // KT1: PrefersPrimaryWeaponTarget
	weapon->kt1SlavedToBody = (num("slaved_to_body") != 0.0f);   // KT1: SlavedToBody target pick (SlavedAcquire)
		if (const auto mode = cp.find("sniper_mode"); mode != cp.end()) {
			weapon->kt1Mode = (mode->second == "1") ? 1 : 0;
			weapon->kt1SharedClock = true;
		}
		if (const auto m = cp.find("toggle_mode"); m != cp.end()) weapon->kt1Mode = (m->second == "on") ? 1 : (m->second == "off" ? 0 : -1);   // KT1 port 06-047
		weapon->kt1Off = (cp.find("enhancement") != cp.end() && !cp.find("enhancement")->second.empty());
		weapon->kt1OffWhileSlot = int(num("off_while_target"));   // KT1 hook: V19 (Core/Projectiles/FiringSpread.h)
		// KT1 hook: V19 PARITY:lua ACUUnit.lua: only a commander's fitted weapons go off while it works, a deputy's do not
		const auto armour = owner->unitDef->customParams.find("armour_class");
		weapon->kt1WorkGated = weapon->kt1Off && armour != owner->unitDef->customParams.end() && armour->second == "command"
			&& dynamic_cast<const CBuilder*>(owner) != nullptr;
	}

	weapon->salvoSize = weaponDef->salvosize;
	weapon->salvoDelay = int(weaponDef->salvodelay * GAME_SPEED);
	weapon->salvoWindup = weaponDef->salvoWindup;
	weapon->projectilesPerShot = weaponDef->projectilespershot;

	weapon->onlyForward = weaponDef->onlyForward;
	weapon->maxForwardAngleDif = math::cos(weaponDef->maxAngle);
	weapon->maxMainDirAngleDif = defWeapon->maxMainDirAngleDif;
	weapon->mainDir = defWeapon->mainDir;

	weapon->badTargetCategory = defWeapon->badTargetCat;
	weapon->onlyTargetCategory = defWeapon->onlyTargetCat;

	// can only slave to an already-loaded weapon
	if (defWeapon->slavedTo > 0 && defWeapon->slavedTo <= owner->weapons.size())
		weapon->slavedTo = owner->weapons[defWeapon->slavedTo - 1];

	weapon->heightBoostFactor = weaponDef->heightBoostFactor;
	weapon->collisionFlags = weaponDef->collisionFlags;

	weapon->avoidFlags |= (Collision::NONEUTRALS   * (!weaponDef->avoidNeutral));
	weapon->avoidFlags |= (Collision::NOFRIENDLIES * (!weaponDef->avoidFriendly));
	weapon->avoidFlags |= (Collision::NOFEATURES   * (!weaponDef->avoidFeature));
	weapon->avoidFlags |= (Collision::NOGROUND     * (!weaponDef->avoidGround));
	weapon->avoidFlags |= (Collision::NOCLOAKED    * (!weaponDef->avoidCloaked));

	weapon->damages = DynDamageArray::IncRef(&weaponDef->damages);

	// store availability of {Query,AimFrom}Weapon script functions, etc
	weapon->Init();
	weapon->UpdateRange(weaponDef->range);

	// KT1: a stored missile's range is not the unit's reach (the Silo rule launches it, on order only)
	if (!weaponDef->kt1StoredMissile)
		owner->maxRange = std::max(weapon->range, owner->maxRange);

	weapon->weaponAimAdjustPriority = defWeapon->weaponAimAdjustPriority;
	weapon->fastAutoRetargeting = defWeapon->fastAutoRetargeting;
	weapon->fastQueryPointUpdate = defWeapon->fastQueryPointUpdate;
	weapon->accurateLeading = defWeapon->accurateLeading;
	weapon->burstControlWhenOutOfArc = defWeapon->burstControlWhenOutOfArc;
	weapon->ttl = weaponDef->flighttime;
}

