/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: why a unit's sensors are off, one bit per reason (12-055). Engine-free.
// A switched sensor (radar, sonar, omni) is off while any reason holds; vision and water vision are not switched and
// ignore every reason here (DESIGN: stun, a toggle and an upgrade swap never blind a unit's eyes).
// The reasons are kept apart so the UI can say which one it is (the lowest bit that holds is the one named).

#ifndef KT1_CORE_INTEL_REASONS_H
#define KT1_CORE_INTEL_REASONS_H

#include <cstdint>

namespace KT1::Core::IntelReasons {

enum Why : uint8_t { WHY_NONE = 0, WHY_TOGGLE = 1, WHY_UPGRADE = 2, WHY_STUN = 4, WHY_HOLD = 8, WHY_CARGO = 16 };   // DESIGN

// PARITY (intel-stun-check, 2026-12-19): the original never ties stun to intel. faf-re reads Unit mStunTicks only in
// weapons, aim, steering, motion, the attacker and the icon/blip sync (Unit.cpp SetStunned 0x006C6860 only stores the
// ticks); CIntel, CAiReconDBImpl and the jammer code never read it, and FAF Lua has no stun disable reason. So a stunned
// unit keeps its radar, sonar, omni, jamming fields and false blips. Every intel site asks StunOff, never IsStunned.
constexpr bool kStunGatesIntel = false;
constexpr bool StunOff(bool stunned) { return kStunGatesIntel && stunned; }

// PARITY:fa-lua Unit.lua:4915 OnAttachedToTransport switches off weapons and a bubble shield, never intel; faf-re
// Entity::AdvanceCoords moves every intel circle along with an attached unit. So a radar, stealth field, jammer or plain
// sight riding on a transport or a pad keeps working. Only an aircraft carrier's storage stops intel (WHY_CARGO).
constexpr bool kCarriedGatesIntel = false;
constexpr bool CarriedOff(bool carried) { return kCarriedGatesIntel && carried; }

constexpr uint8_t Collect(bool toggledOff, bool upgradeOff, bool stunned, bool held) {
	return uint8_t((toggledOff ? WHY_TOGGLE : 0) | (upgradeOff ? WHY_UPGRADE : 0) | (stunned ? WHY_STUN : 0) | (held ? WHY_HOLD : 0));
}

// DS-000013: an aircraft in carrier storage (FAF AircraftCarrier DisableIntelOfCargo: DisableUnitIntel('Cargo'))
constexpr uint8_t Stored(bool stored) { return stored ? WHY_CARGO : WHY_NONE; }

// PARITY:fa-lua defaultcomponents.lua DisableUnitIntel: an empty store ('Energy') leaves a maintenance-free kind on, every other
// reason still switches it off. The reasons that hold for an omni that needs no upkeep (the commanders and deputies).
constexpr uint8_t FreeOmni(bool toggledOff, bool stunned, bool stored) {
	return uint8_t(Collect(toggledOff, false, stunned, false) | Stored(stored));
}

// does the sensor of this kind work for these reasons; switched: the kind is one the reasons can switch off
constexpr bool Works(bool switched, uint8_t why) { return !switched || why == WHY_NONE; }

// 12-063: only ordinary and water vision can operate during construction.
constexpr bool Available(bool switched, uint8_t why, bool built, bool carried, bool unfinishedVision) {
	return !CarriedOff(carried) && (built || (!switched && unfinishedVision)) && Works(switched, why);
}

// the reason to show: the lowest bit that holds, WHY_NONE when none
constexpr uint8_t Shown(uint8_t why) { return uint8_t(why & -why); }

} // namespace KT1::Core::IntelReasons

#endif
