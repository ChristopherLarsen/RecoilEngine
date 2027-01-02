/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the pure parts of the Lifecycle system. Engine-free.

#ifndef KT1_CORE_LIFECYCLE_H
#define KT1_CORE_LIFECYCLE_H

#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::Lifecycle {

// 02-007: keep the implicit south default distinct from an explicit
// south order. The footprint still uses south for the implicit case.
constexpr int DEFAULT_SPAWN_FACING = -4;
template<class Params, class Random>
inline int SpawnHeading(int facing, int heading, bool built, bool factory, const Params& params, Random random) {
	if (facing != DEFAULT_SPAWN_FACING || built || factory) return heading;
	const auto it = params.find("kt1_spawn_rot_random");
	if (it == params.end() || it->second != "1") return heading;
	return static_cast<int>(random(65536)) - 32768;   // signed 16-bit engine heading
}

// 02-091, 13-104. A completed unit can still be waiting for rollout. Only an
// unfinished job dies. CreditCargo must see the link, death callbacks must not.
template<class Unit, class Credit>
inline Unit* DetachFailedJob(Unit*& current, Credit credit) {
	Unit* job = current;
	const bool failed = job && !job->isDead && job->beingBuilt;
	if (failed) credit();
	current = nullptr;
	return failed ? job : nullptr;
}

// DS-000180: the engine's "reclaimed" (no wreck, no death sequence) also covers real deaths: spent health, a
// self-destruct before completion, and a weapon that leaves no wreck. `cause` is the engine's weaponDefID (above 0 a
// weapon); the two causes are its own (negative) codes.
inline bool RemovedNotKilled(bool reclaimed, int cause, int spentHealth, int selfDestruct) {
	return reclaimed && cause <= 0 && cause != spentHealth && cause != selfDestruct;
}

// Reclaimed to the end, captured, cancelled or taken away by a rule: it goes with no death effects. PARITY: lua/sim/Unit.lua
// OnReclaimed, OnDecayed and OnCaptured only Destroy the unit. `removed`: RemovedNotKilled. The job of a killed factory is killed with
// it (FactoryUnit.lua KillUnitBeingBuilt), so it keeps them.
inline bool GoesQuietly(bool removed, int cause, int factoryKilled) { return removed && cause != factoryKilled; }

// Whether the death counts as a loss, and as a kill for an enemy. PARITY:MR3 faf-re unit/core/Unit.cpp Unit::Kill is the only place that
// adds to either; what is only destroyed (reclaimed, decayed, captured, cancelled, or the old unit of an upgrade: StructureUnit.lua
// OnStopBuild) adds to neither. `carrierKilled`: it is the cargo of a carrier that is being killed.
inline bool CountsAsLost(bool quiet, bool carrierKilled) { return !quiet || carrierKilled; }

// Whether a unit that stuns as it dies does so: not when it is reclaimed, cancelled or recalled. PARITY: URL0303_Script.lua:26-51 has it in
// OnKilled, which those do not call; XRL0302_script.lua:155-156: a bomb killed in the making stuns nobody either
inline bool DeathStuns(bool lost, bool beingBuilt, bool bomb) { return lost && !(beingBuilt && bomb); }

// a unit code is of a family when it is the family or continues it with '-' (T1-PD-X is of T1-PD)
inline bool OfFamily(const std::string& code, const std::vector<std::string>& families) {
	for (const std::string& f : families) {
		if (code.compare(0, f.size(), f) == 0 && (code.size() == f.size() || code[f.size()] == '-')) return true;
	}
	return false;
}

// 02-069. Past sight alone cannot reveal a mobile unit's current position.
// Uninterrupted tracking preserves identification until contact is lost.
enum class Knowledge { Hidden, Contact, Identified };
inline Knowledge KnownToOwner(bool visible, bool contact, bool previouslySeen, bool continuous) {
	if (visible) return Knowledge::Identified;
	if (!contact) return Knowledge::Hidden;
	return previouslySeen && continuous ? Knowledge::Identified : Knowledge::Contact;
}

// PARITY: lua.nx2 lua/sim/units/StructureUnit.lua 112-137 (playtest bug 34): a structure turns to the slope of its site when it
// flattens its skirt to the slope (not to one level, HorizontalSkirt) or is one of the families that always align
// (AlwaysAlignToTerrain: walls, point defence, extractors). Left upright, a levelled factory kept the smoothed normal of the
// ground before levelling, so an edge of its base sank into the plane the skirt was levelled to.
inline bool TiltsToSlope(bool levelsSkirt, bool horizontalSkirt, bool alignFamily) {
	return alignFamily || (levelsSkirt && !horizontalSkirt);
}

// 02-069. A new gun faces the enemy that threatens land and sea most; of equals the last one looked at. A unit that is only
// a contact counts as one, and so does a known one whose definition gives no number. A known unit without a gun counts as
// nothing, so any contact goes before it, yet it still goes before the map's centre.
// PARITY: lua/sim/units/StructureUnit.lua:177-216.
constexpr float CONTACT_THREAT = 1.0f;
inline float ThreatOf(Knowledge knowledge, std::optional<float> stated) {
	return knowledge == Knowledge::Identified ? stated.value_or(CONTACT_THREAT) : CONTACT_THREAT;
}
struct FacePick {
	float best = -1.0f;   // under every threat there is
	bool Take(float threat) {
		if (threat < best) return false;
		best = threat;
		return true;
	}
};

// 02-120: one-cell sites sample east and north. Wider sites average
// edge angles on each axis, so a symmetric hollow has zero tilt.
struct SlopeAngles { float roll, pitch; };

template<typename Height, typename Atan2>
SlopeAngles SiteSlope(int cellsX, int cellsZ, float square, Height height, Atan2 angle) {
	const float hx = square * cellsX * 0.5f, hz = square * cellsZ * 0.5f;
	const float centre = height(0.0f, 0.0f);
	float roll = angle(height(hx, 0.0f) - centre, hx);
	float pitch = angle(height(0.0f, -hz) - centre, hz);
	if (cellsX >= 2) roll = (roll - angle(height(-hx, 0.0f) - centre, hx)) * 0.5f;
	if (cellsZ >= 2) pitch = (pitch - angle(height(0.0f, hz) - centre, hz)) * 0.5f;
	return {roll, pitch};
}

// PARITY:02-116 the two played walkers with a post-build activation at normal animation speed.
inline std::vector<std::string> ActivationTimes() {
	return {"T4-LAND-MEGA-B-X:4.3333335", "T4-LAND-MEGA-C-X:5"};
}

// the value of "name:number" for `name`, or of a family of it; 0: not listed
inline float ValueOf(const std::string& name, const std::vector<std::string>& entries) {
	for (const std::string& e : entries) {
		const size_t colon = e.rfind(':');
		if (colon == std::string::npos) continue;
		if (OfFamily(name, {e.substr(0, colon)})) return static_cast<float>(std::atof(e.c_str() + colon + 1));
	}
	return 0.0f;
}

// DS-000156: the engine does not save a unit's unselectable flag, so a load sets it again on every unit still activating
// (`locked`: unit -> release step; the release clears it as usual). `unitOf(id)`: the unit, or null.
template<class Locked, class UnitOf>
inline void Relock(const Locked& locked, UnitOf unitOf) {
	for (const auto& [id, until] : locked) {
		auto* u = unitOf(id);
		if (u != nullptr && !u->isDead) u->noSelect = true;
	}
}

// 16-bit headings (65536 a turn): `want` rounded to the nearest whole `step` away from `from`; step 0: `want`
inline short SnapHeading(short from, short want, int step) {
	if (step <= 0) return want;
	const int delta = static_cast<short>(want - from);
	const int sum = delta + step / 2;
	const int turns = (sum >= 0 ? sum : sum - (step - 1)) / step;   // floors, as the original does
	return static_cast<short>(from + turns * step);
}

// A falling aircraft can outlive its attacker. Its slot may have been reassigned before impact.
inline bool SameCrashAttacker(int team, int created, int creditedTeam, int hitFrame) {
	return team == creditedTeam && created <= hitFrame;
}

// port 02-070 #3: a dead structure leaves a wreck (and is rebuilt) only when it has a wreck def and the
// overkill (damage past zero health, as a share of max health) is at most `limit`
inline bool LeavesWreck(bool hasWreck, float health, float maxHealth, float limit) {
	if (!hasWreck || maxHealth <= 0.0f) return false;
	return (health < 0.0f ? -health : 0.0f) / maxHealth <= limit;
}

} // namespace KT1::Core::Lifecycle

#endif
