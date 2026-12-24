/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: who has priority between two units (03-023, the original's Unit::IsHigherPriorityThan). No engine
// include: tested engine-free (Test/Move). The rules fire in the original's order (audit-unit-push 2026-12-19: a
// shared formation's lead at rule 8, Moving at rule 9, then the slot order and distance, or the role, at rule 9b);
// ComparePriority says which side a rule separates (0: none, so the caller keeps its own tie test) and
// HigherPriority adds the entity id as the original's last rule.

#ifndef KT1_CORE_MOVE_PRIORITY_H
#define KT1_CORE_MOVE_PRIORITY_H

#include <cmath>
#include <cstdint>
#include <limits>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::Move {

// 03-023: the original's "both in-line dots <= 0: no decision" gate (DESIGN: replaces the exact 0)
inline constexpr float ALIGN_EPS = 0.02f;

// the original's formation priority order; a unit without a formation uses its role (front 0 < artillery 1 <
// support 2 < other 3), as the layout derives it
enum class Role : std::uint8_t { Front = 0, Artillery = 1, Support = 2, Other = 3 };

// a unit counts as moving traffic from 0.1 elmos a step of 30 a second (its flat velocity squared is given, in elmos a step). DESIGN
constexpr bool Moves(float speedSq, int stepsPerSecond) { return speedSq >= PerStep::SpeedSq(0.01f, stepsPerSecond); }
// the least way (elmos) of one step out of blocked terrain. DESIGN
constexpr float LeastEscape(int stepsPerSecond) { return PerStep::Speed(0.1f, stepsPerSecond); }

// one unit's inputs to the comparison (engine facts, filled by the move type)
struct PriorityFacts {
	std::uint32_t id = 0;
	int footprint = 0;             // cells: max(ceil(footprintX / SQUARE_SIZE), ceil(footprintZ / SQUARE_SIZE))
	bool immobile = false;         // being built or an immobile unit
	bool upgrading = false;        // the cmd_upgrading rules param is above 0
	bool naval = false;            // the Ship move class
	bool ignoreStructures = false; // the move def's supcomIgnoreStructures
	bool flyingOffLayer = false;   // can fly but is not on the air layer
	bool waitingTransport = false; // the front order is CMD_LOAD_ONTO
	std::uint32_t guards = std::numeric_limits<std::uint32_t>::max();  // unit id 0 is valid
	int formation = 0;             // the live formation group (0: none)
	std::uint32_t lead = 0;        // the group's lead unit id
	int order = 0;                 // the unit's index in the group (its slot order)
	float distance = 0.0f;         // the unit's distance metric to the lead (nearer is smaller)
	Role role = Role::Other;
	bool moving = false;           // Active and Moves()
	float x = 0.0f, z = 0.0f;      // position
	float dirX = 0.0f, dirZ = 0.0f; // flat forward
};

// the less aligned unit is the one behind or being approached: the forward dot the normalised flat direction to
// the other; 0 when either vector is empty
inline float Alignment(const PriorityFacts& self, const PriorityFacts& other)
{
	const float dx = other.x - self.x;
	const float dz = other.z - self.z;
	const float dl = std::sqrt(dx * dx + dz * dz);
	if (!(dl > 0.0f))
		return 0.0f;

	const float fl = std::sqrt(self.dirX * self.dirX + self.dirZ * self.dirZ);
	if (!(fl > 0.0f))
		return 0.0f;

	return (self.dirX * dx + self.dirZ * dz) / (fl * dl);
}

// +1: a outranks b; -1: b outranks a; 0: no rule separates them (or both directions would claim)
inline int ComparePriority(const PriorityFacts& a, const PriorityFacts& b)
{
	if (a.id == b.id)
		return 0;

	// 2: being built or upgrading outranks; both at once: no decision
	const bool aStuck = a.immobile || a.upgrading;
	const bool bStuck = b.immobile || b.upgrading;
	if (aStuck != bStuck)
		return aStuck ? +1 : -1;

	// 3-5: naval, ignore-structures, flying off the air layer
	if (a.naval != b.naval)
		return a.naval ? +1 : -1;
	if (a.ignoreStructures != b.ignoreStructures)
		return a.ignoreStructures ? +1 : -1;
	if (a.flyingOffLayer != b.flyingOffLayer)
		return a.flyingOffLayer ? +1 : -1;

	// 6: the binary checks only a waiting for transport (IsHigherPriorityThan is one-way); as a comparison the
	// waiting side wins from either side, and both waiting decides nothing here
	if (a.waitingTransport != b.waitingTransport)
		return a.waitingTransport ? +1 : -1;

	// 7: a guard loses to the unit it guards
	const bool aGuardsB = (a.guards == b.id);
	const bool bGuardsA = (b.guards == a.id);
	if (aGuardsB != bGuardsA)
		return aGuardsB ? -1 : +1;

	// 8: a shared live formation's lead
	const bool shared = (a.formation != 0 && a.formation == b.formation);
	if (shared) {
		// a lead is named by either side's lead field (its own, or the other's pointing at it); both claiming leads
		// decides nothing here, so the slot order below separates them
		const bool aLeads = (a.lead == a.id) || (b.lead == a.id);
		const bool bLeads = (b.lead == b.id) || (a.lead == b.id);
		if (aLeads != bLeads)
			return aLeads ? +1 : -1;
	}

	// 9: the moving unit yields to the one that stands. PARITY (IsHigherPriorityThan): before the formation slot order
	if (a.moving != b.moving)
		return a.moving ? -1 : +1;

	// 9b: a shared formation's slot order, then the nearer lead; otherwise the role order (KT1's stand-in for the
	// original's formation priority order when the pair shares no formation)
	if (shared) {
		if (a.order != b.order)
			return (a.order < b.order) ? +1 : -1;
		if (a.distance != b.distance)
			return (a.distance < b.distance) ? +1 : -1;
	} else if (a.role != b.role) {
		return (static_cast<int>(a.role) < static_cast<int>(b.role)) ? +1 : -1;
	}

	// 10: the larger footprint
	if (a.footprint != b.footprint)
		return (a.footprint > b.footprint) ? +1 : -1;

	// 11: the less aligned unit wins; both dots at or under the gate or exactly equal: no decision
	const float aAlign = Alignment(a, b);
	const float bAlign = Alignment(b, a);
	if (!(aAlign <= ALIGN_EPS && bAlign <= ALIGN_EPS)) {
		if (aAlign < bAlign)
			return +1;
		if (bAlign < aAlign)
			return -1;
	}

	return 0;
}

// 12: the lower entity id wins (unsigned), as the original's last rule
inline bool HigherPriority(const PriorityFacts& a, const PriorityFacts& b)
{
	const int c = ComparePriority(a, b);
	return (c != 0)? (c > 0): (a.id < b.id);
}

} // namespace KT1::Core::Move

#endif
