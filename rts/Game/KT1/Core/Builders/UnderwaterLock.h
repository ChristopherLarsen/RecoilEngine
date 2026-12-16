/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the underwater build lock (10-095). No engine include: tested engine-free (Test/Builders).
// A flagged mobile factory (the Tempest/Fatboy analogs) may not build while submerged: on Seabed or Sub its
// build list is blocked and its queue is cleared; on Land or Water building is restored. Any other or unknown
// layer leaves the previous state unchanged, as the original's shared layer-change component no-ops. Opt-in
// per def (customParam kt1_builders_underwater_build_lock), default off: an unflagged builder is never locked.

#ifndef KT1_CORE_BUILDERS_UNDERWATERLOCK_H
#define KT1_CORE_BUILDERS_UNDERWATERLOCK_H

#include <cstdint>
#include <vector>

namespace KT1::Core::Builders {

enum class Layer : uint8_t { Land, Water, Seabed, Sub, Unknown };

// Keep movement and other non-production orders, including a return to land.
template<class Queue>
std::vector<float> ProductionTags(const Queue& queue) {
	std::vector<float> tags;
	for (const auto& c : queue)
		if (c.GetID() < 0) tags.push_back(static_cast<float>(c.GetTag()));
	return tags;
}

inline bool ProductionOrder(int cmd, bool insert, float inserted) {
	return cmd < 0 || (insert && inserted < 0);
}

// what a layer change does to building: Block clears the queue (the caller stops the unit; the engine
// destroys the unit being built), Restore makes the build list available again, None changes nothing
enum class Transition : uint8_t { None, Block, Restore };

// locked on the named layer alone: a flagged unit on Seabed/Sub only. Unknown is no lock by itself;
// NextLocked keeps the prior state for it
inline bool Locked(bool flagged, Layer layer) {
	return flagged && (layer == Layer::Seabed || layer == Layer::Sub);
}

// the lock on layer, from the one before it: Unknown keeps priorLocked, an unflagged def is never locked
inline bool NextLocked(bool flagged, Layer layer, bool priorLocked) {
	if (!flagged) return false;
	return (layer == Layer::Unknown) ? priorLocked : Locked(flagged, layer);
}

// entering a locked layer from unlocked blocks, entering Land/Water from locked restores, and staying
// locked, staying unlocked or going Unknown (prior state kept) is None. priorLocked=false is also the
// spawn/finish case: no layer read yet, so Unknown->Seabed blocks and Unknown->Water is None
inline Transition LockTransition(bool flagged, bool priorLocked, Layer now) {
	if (!flagged || now == Layer::Unknown) return Transition::None;
	const bool locked = Locked(flagged, now);
	if (locked && !priorLocked) return Transition::Block;
	if (!locked && priorLocked) return Transition::Restore;
	return Transition::None;
}

// the same from the previous layer read as its lock (Unknown reads as not locked: the spawn/finish case)
inline Transition LockTransition(bool flagged, Layer was, Layer now) {
	return LockTransition(flagged, Locked(flagged, was), now);
}

} // namespace KT1::Core::Builders

#endif
