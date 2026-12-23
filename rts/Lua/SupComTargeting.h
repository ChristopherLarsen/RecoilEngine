/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: combat target choice (game rule CMB-004, cmb_targeting.lua) as an engine step. Every rule value and the priority ranks
// are pushed from synced Lua; this file holds the per-frame work: the due wheel, the scan, the hold checks and applying the target.
// Mode 0 off, 1 on (the engine's own auto-target search is skipped for these weapons), 2 check (shadow: computes, applies nothing).

#ifndef SUPCOM_TARGETING_H
#define SUPCOM_TARGETING_H

#include <iosfwd>

struct lua_State;
class CUnit;
class CWeapon;

namespace SupComTargeting {
	void PushSyncedCtrl(lua_State* L);
	// once per sim frame, before eventHandler.GameFrame
	void Update(int frame);
	// true when the engine step owns this weapon's automatic choice (mode 1 only)
	bool OwnsAutoTarget(const CWeapon* w);
	// true when the engine step owns this weapon (mode 1) and its gun holds no target: the game's AllowWeaponTarget
	// (cmb_targeting.lua AllowBody) then refuses every automatic target for it, so the idle command AI's own search
	// (MobileCAI::GenerateAttackCmd, AirCAI::AirAutoGenerateTarget) cannot produce an order and is skipped (SIM-RATE-001 R2:
	// a weapon looks for targets only on its own interval; SIM-CUTS-RANKED R-E, 2026-11-24)
	bool GunIdle(const CWeapon* w);
	// the target the step's gun holds for this weapon (-1 none); -2: the step does not own it
	int GunTarget(const CWeapon* w);
	// true when the step owns this weapon and its gun has not looked for a target since it lost the last one (TargetPick.h LossUnseen)
	bool LossUnseen(const CWeapon* w, bool muzzleCharge);

	// LUA-FREE S19: the step for a native caller (the KT1 Targeting rule): the same operations as Spring.SupComTgt*.
	// Weapon numbers are 0-based here, 1-based in Lua; -1 means none.
	struct WeaponRules {
		int scan = 1;                  // steps between scans (the Lua ScanFrames)
		double track = 1.0, rangeMin = 0.0;
		int notice = 0;
		bool retarget = false, direct = false, air = false, surface = false, under = false, seafloor = false;
		bool above = false, below = false, noGround = false;
		int arc = 0;                   // KT1 hook: HIT-LOF, KT1::Core::Targeting::LofArc
	};
	void Init(int mode, double insetElmos, int skipSteps, bool overkill);   // also clears every gun and weapon
	void SetRules(double insetElmos, int skipSteps, bool overkill);
	void SetWeapon(int weaponDefID, const WeaponRules& rules);
	void SetRank(int weaponDefID, int unitDefID, int rank);
	// port 06-061: the player's snipe priorities. A type's place on the snipe list (1 the first; 0 not on it); 1 is taken only
	// by a unit with a sniper gun (the original keeps COMMAND off the list for the rest)
	void SetSnipeRank(int unitDefID, int rank);
	// mode 0: the default priorities; 1: the snipe list first, then the defaults
	void SetPriorities(int unitID, int mode, int frame);
	// port 17-199: the preferred class (KT1::Targeting::PreferredClass, 0 none). A type's class bits are set at load; the class is
	// per unit, synced and saved; the guns of the unit pick targets of that class first
	void SetClassMask(int unitDefID, unsigned mask);
	unsigned ClassMaskOf(int unitDefID);
	void SetPreferred(int unitID, int cls, int frame);
	int PreferredOf(int unitID);
	int PrioritiesOf(int unitID);   // 0 or 1; -1: no guns
	void AddGun(int unitID, int weaponIndex0, int weaponDefID, int firstScanFrame);
	void WakeUnit(int unitID, int frame);
	void UnitGone(int unitID, int nextFrame);
	void FireStateChanged(int unitID, int frame);
	void SetFocus(int unitID, int targetID);
	void SetInflight(int targetID, double damage);
	// port 06-063: a shot of a weapon flagged retarget_on_miss landed; hitUnitID -1: on the ground or a feature, -2: on a shield or a projectile
	// (Blacklist.h SHOT_ON_NOTHING, SHOT_STOPPED)
	void ShotLanded(int ownerID, int weaponIndex0, int hitUnitID, int frame);
	// Same neutral, reclaim and capture exclusions for the step and KT1 queries.
	bool TargetExempt(int unitID, int targetID);
	bool IsWall(const CUnit* target);   // KT1 hook: no unit picks a wall by itself (PreferredClass.h WallOpen); an attack order takes one
	bool OpenToPick(int unitID, int targetID);   // KT1 hook: a gun of the unit may choose the target without an order
	int TargetOf(int unitID, int weaponIndex0);
	int NextScanOf(int unitID, int weaponIndex0);
	void Stats(int& scans, int& candidates, int& holds);   // since the last call

	// save games (SaveGameFullState, CregLoadSaveHandler): every value the step keeps between frames (mode, rules, weapons,
	// ranks, guns, the due wheel, shooters, focus, damage in flight, the units gone this frame). The saved Lua (cmb_targeting,
	// off) or the KT1 Targeting rule (on) set them up once and do not again after a load (LUA-FREE H06, Targeting)
	void SaveState(std::ostream& os);
	void LoadState(std::istream& is);
}

#endif
