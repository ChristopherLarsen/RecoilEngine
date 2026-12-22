/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: what a saved game keeps of the walk (LUA-FREE H06 pattern). No engine include.
//
// Saved between steps (the engine saves between frames; a walk saved inside a step is refused at load): the values as the
// Lua last handed them in, every unit's and army's record, the id lists, the set-up clocks, the factories' holds, what each
// target was paid, the capture ledger, the reclaim and wreck orders, the wreck values and multipliers, the pair holds and
// ideal clearances, the resource and hydrocarbon points, the last settle's jobs (the economy may still grant them) and
// the last step's events.
// Not saved: the def facts and command ids (rebuilt), the roll-off times and the capture grace (from the values), and what a
// step builds and clears (walk, nearby, cursor, the unit a pause is about).
// Load needs a walk made by Init with the same unit, team and def counts, and refuses another.

#ifndef KT1_CORE_BUILD_STEPS_SAVE_H
#define KT1_CORE_BUILD_STEPS_SAVE_H

#include "Game/KT1/Core/BuildSteps/Walk.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::BuildSteps {

constexpr uint32_t MIN_SAVE_VERSION = 2;   // DESIGN: before builders retained their initial wreck rates
constexpr uint32_t SAVE_VERSION = 5;   // DESIGN: bump when what BuildStepsSave or the rule's System writes changes

struct SaveAccess {
	static void Save(const Walk& walk, Registry::Writer& out);
	static bool Load(Walk& walk, Registry::Reader& in, uint32_t version = SAVE_VERSION);   // on false the walk is not to be used

	static void Save(const Latency& latency, Registry::Writer& out);
	static bool Load(Latency& latency, Registry::Reader& in, uint32_t version = SAVE_VERSION);
	static void Save(const Rolloff& rolloff, Registry::Writer& out);
	static bool Load(Rolloff& rolloff, Registry::Reader& in);
	static void Save(const Paid& paid, Registry::Writer& out);
	static bool Load(Paid& paid, Registry::Reader& in);
	static void Save(const Capture& capture, Registry::Writer& out);
	static bool Load(Capture& capture, Registry::Reader& in);
};

} // namespace KT1::Core::BuildSteps

#endif
