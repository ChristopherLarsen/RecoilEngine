/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: a weapon's target blacklist (port 06-066). No engine include.
//
// A weapon that keeps missing a still ground target counts its misses; past the limit the target goes on the weapon's
// blacklist and the weapon drops it. The weapon's target choice passes over a blacklisted target. Each time the weapon
// takes a new target the list ages: every entry loses one, and an entry goes when it reaches zero, its target is gone, or
// its target has moved (PARITY:faf-re CAcquireTargetTask::HandleRetargetProbeOnListenerTick, AddWeaponBlacklistEntry;
// UnitWeapon::AgeBlacklist, SetTarget; CAiAttackerImpl target pick).

#ifndef KT1_CORE_TARGET_BLACKLIST_H
#define KT1_CORE_TARGET_BLACKLIST_H

#include <cstdint>
#include <utility>
#include <vector>

namespace KT1::Core::Targeting {

// PARITY:faf-re CAcquireTargetTask kAcquireTargetRetargetReprobeThresholdSecondary: blacklisted when the count passes 10
constexpr int32_t BLACKLIST_MISS_LIMIT = 10;
// PARITY:faf-re CAcquireTargetTask kAcquireTargetBlacklistTicks: an entry lasts 10 agings (new targets taken)
constexpr int32_t BLACKLIST_AGES = 10;

using BlackEntry = std::pair<int32_t, int32_t>;   // (target unit id, agings left); a pair so the save writes it flat
using Blacklist = std::vector<BlackEntry>;

// one more miss; true when the target is to be blacklisted now (the count starts again)
inline bool CountMiss(int32_t& misses) {
	if (++misses <= BLACKLIST_MISS_LIMIT)
		return false;
	misses = 0;
	return true;
}

// what a shot of the weapon ended on, as the count takes it. SHOT_STOPPED: on a shield or another projectile, which is neither a hit
// nor a miss and clears the count. Anything else but the target is a miss: the ground, water, a prop, another unit.
// PARITY:faf-re projectile/Projectile.cpp:1131-1147, ai/CAiTarget.cpp:500-514, unit/tasks/CAcquireTargetTask.cpp:712-715
constexpr int32_t SHOT_ON_NOTHING = -1;   // the ground, water or a feature
constexpr int32_t SHOT_STOPPED = -2;
inline bool ClearsMisses(int32_t hit, int32_t target) { return hit == SHOT_STOPPED || (hit >= 0 && hit == target); }

// the target's entry is set to `ages`, or added
inline void BlacklistAdd(Blacklist& list, int32_t target, int32_t ages = BLACKLIST_AGES) {
	for (BlackEntry& e: list)
		if (e.first == target) { e.second = ages; return; }
	list.emplace_back(target, ages);
}

inline bool Blacklisted(const Blacklist& list, int32_t target) {
	for (const BlackEntry& e: list)
		if (e.first == target) return true;
	return false;
}

// the weapon took a new target. stays(target): the target still exists and has not moved
template<typename Stays> void BlacklistAge(Blacklist& list, Stays stays) {
	size_t k = 0;
	for (size_t i = 0; i < list.size(); ++i) {
		BlackEntry e = list[i];
		--e.second;
		if (e.second <= 0 || !stays(e.first))
			continue;
		list[k++] = e;
	}
	list.resize(k);
}

// The list is about a standing shooter and a standing target: all of it lifts when the shooter moves, an entry when its target does.
// PARITY:faf-re unit/core/UnitWeapon.cpp:3494-3512, 3708-3715, unit/tasks/CAcquireTargetTask.cpp:392-393. still(target): there and at rest
template<typename Still> void BlacklistLift(Blacklist& list, bool shooterStill, Still still) {
	if (!shooterStill) { list.clear(); return; }
	std::erase_if(list, [&still](const BlackEntry& e) { return !still(e.first); });
}

// The misses on an ordered target. The first gun of a mobile unit never gets to eleven there (CAcquireTargetTask.cpp:767-777). Any other
// gun drops the target at the eleventh and has it back at its next look, for the blacklist holds only its own picks (199-211, 463-464)
inline bool DropsOrdered(int32_t gun, bool mobile) { return gun != 0 || !mobile; }

// the first look after frame f of a gun that looks every `every` frames; phase: DESIGN, the unit's id, so guns do not look all at once
inline int32_t NextLook(int32_t f, int32_t phase, int32_t every) { return every > 1 ? f + every - (f + phase) % every : f + 1; }

} // namespace KT1::Core::Targeting

#endif
