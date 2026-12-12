/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: timed vision spots and remote viewing (inventory leaves 12-049, 12-050, 12-051, 12-060, 12-061, port-missing-12).
// A spot is a circle of vision for one team at a position, with an optional lifetime (-1 = until removed) that can be
// switched off and on and moved. Death vision: a dying unit leaves a spot for its own duration. Remote viewing: a structure
// pays energy once to point its spot at a chosen place, then holds it while its upkeep is met; a shortfall switches the
// spot off for a recharge, a dead or switched-off structure removes or hides it. Behaviour read from the original's remote
// viewing and vision-marker scripts and an optics blueprint (units:XAB3301), restated; every number comes in through
// the config structs, filled from data (PARITY:INT-VIZ-1 or PLACEHOLDER there). No engine include. The host turns a
// spot into a coverage circle; this file only decides which spots exist.

#ifndef KT1_CORE_VIZSPOTS_VIZSPOTS_H
#define KT1_CORE_VIZSPOTS_VIZSPOTS_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::VizSpots {

constexpr int32_t NO_SPOT = -1;       // DESIGN: no spot
constexpr int32_t FOREVER = -1;       // DESIGN: lifetime that never runs out

struct Spot {
	int32_t id = NO_SPOT;
	int32_t team = 0;
	float x = 0, z = 0, radius = 0;
	int32_t endStep = FOREVER;   // the step at which it is gone
	bool enabled = true;
};

class SpotBook {
public:
	int32_t Add(int32_t team, float x, float z, float radius, int32_t step, int32_t lifeSteps);
	bool Remove(int32_t id);
	bool Move(int32_t id, float x, float z);
	bool SetEnabled(int32_t id, bool on);
	const Spot* Find(int32_t id) const;
	void Expire(int32_t step);                           // drops spots whose end has come
	const std::vector<Spot>& All() const { return spots; }   // in id order
	// the spots that give sight now: enabled ones
	int32_t CountEnabled() const;

	// 12-060: a dying unit leaves a spot for durationSteps (0 or less: none)
	int32_t OnUnitDeath(int32_t team, float x, float z, float radius, int32_t step, int32_t durationSteps);

	void Save(Registry::Writer& w) const;
	bool Load(Registry::Reader& r);

private:
	std::vector<Spot> spots;
	int32_t nextId = 0;
};

struct RemoteConfig {
	float radius = 0;             // the spot's radius
	int32_t reactivateSteps = 0;  // recharge after an upkeep shortfall
};

struct RemoteInput {
	bool alive = true;
	bool switchedOn = true;         // the intel switch
	bool hasRequest = false;        // a new place chosen this step
	float reqX = 0, reqZ = 0;
	bool initialPaid = false;       // the one-time energy for the pending place was taken this step
	bool upkeepMet = true;          // upkeep fully supplied this step
};

enum class RemoteWant : uint8_t { None, PayInitial };   // what the host must supply next

class RemoteViewer {
public:
	// one step; the spot lives in the book. Returns what the host owes next.
	RemoteWant Step(SpotBook& book, const RemoteConfig& cfg, int32_t team, int32_t step, const RemoteInput& in);
	bool HasPending() const { return pending; }
	int32_t SpotId() const { return spot; }
	bool Charging() const { return rechargeLeft > 0; }
	bool WantsUpkeep() const { return spot != NO_SPOT && live; }   // upkeep energy is drawn only while the view is up

	void Save(Registry::Writer& w) const;
	bool Load(Registry::Reader& r);

private:
	void Show(SpotBook& book, const RemoteConfig& cfg, int32_t team, int32_t step);
	int32_t spot = NO_SPOT;
	bool pending = false, live = false, known = false;
	float px = 0, pz = 0, vx = 0, vz = 0;   // asked place, shown place
	int32_t rechargeLeft = 0;
};

} // namespace KT1::Core::VizSpots

#endif
