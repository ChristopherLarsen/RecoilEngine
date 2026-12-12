/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: a satellite tied to its orbital base (inventory leaf 12-065, port-missing-12). The base holds at most one
// satellite. A satellite the base finishes is taken in and launched toward the base's rally point; while one exists
// or is launching, a second build is refused (the finished extra is removed). When the satellite dies the base is told to
// queue a replacement by itself. When the base dies the satellite dies with it. When the base is captured the satellite
// changes hands with it. Behaviour read from the original's orbital-base script (units:XEB2402) and its changelog entry,
// restated. No engine include: the host performs the returned actions.

#ifndef KT1_CORE_SATLINK_SATLINK_H
#define KT1_CORE_SATLINK_SATLINK_H

#include <cstdint>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::SatLink {

constexpr int32_t NO_SAT = -1;   // DESIGN: no satellite

enum class Act : uint8_t {
	None,
	QueueSatellite,   // order the base to build one satellite
	Launch,           // send the satellite to the rally point
	KillSatellite,    // the base died: kill the satellite
	TransferSatellite,// the base changed owner: give the satellite to the same owner
	RemoveExtra       // a built satellite the base cannot hold: remove it
};

struct Result { Act act = Act::None; int32_t unit = NO_SAT; };

class SatLink {
public:
	// the base finished building (or arrived complete): ask for its satellite unless it has one
	Result BaseReady();
	// the base finished a satellite
	Result SatelliteBuilt(int32_t unit);
	// the launch ends (the host calls it when the base has let go of the satellite)
	void Launched() { launching = false; }
	// the satellite is gone
	Result SatelliteDied(int32_t unit);
	Result BaseDied();
	Result BaseCaptured();
	// the host's build gate: a new satellite build may start only when the base holds none and none is queued
	bool MayStartBuild() const { return sat == NO_SAT && !launching && !queued; }
	bool Ready() const { return ready; }
	int32_t Satellite() const { return sat; }
	bool Launching() const { return launching; }

	void Save(Registry::Writer& w) const { w.I32(sat); w.Bool(launching); w.Bool(queued); w.Bool(ready); }
	bool Load(Registry::Reader& r) { sat = r.I32(); launching = r.Bool(); queued = r.Bool(); ready = r.Bool(); return r.Ok(); }

private:
	int32_t sat = NO_SAT;
	bool launching = false, queued = false, ready = false;
};

} // namespace KT1::Core::SatLink

#endif
