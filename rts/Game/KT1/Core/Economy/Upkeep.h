/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: an upkeep unit's switch and restart (ECO-002 R5, ECO-003 R5), the army's power fraction and the field
// ranges that follow it (ECO-003 v6 R5 a, CMB-009 R2), and a producer's booked output (ECO-014 R3). As game_eco.lua, in
// its float order. Config gives seconds; the caller converts them to steps (Core/Common/Rate.h). No engine include.

#pragma once

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyTypes.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"

namespace KT1::Core::Registry { class Writer; class Reader; }   // Core/Registry/SaveChunks.h (LUA-FREE H06)

namespace KT1::Core::Economy {

using Step = int32_t;
constexpr Step NO_STEP = -1;

// REQ SPC-005 R1, ECO-002 R5: one upkeep request per unit. Shared upkeep continues
// while any of the unit's upkeep abilities is on. Untagged units use engine activation.
template<class Has, class Working>
bool UpkeepActive(UnitId unit, bool activated, Has has, Working working)
{
	using Toggles::Cap;
	constexpr Cap caps[] = {Cap::Production, Cap::Shield, Cap::Intel, Cap::Stealth, Cap::Jamming, Cap::Cloak};
	bool controlled = false;
	for (const Cap cap : caps) {
		if (!has(unit, cap)) continue;
		if (working(unit, cap)) return true;
		controlled = true;
	}
	return !controlled && activated;
}

// DS-000008 (FAF EnergyDepleted -> DisableUnitIntel('Energy')): energy-run intel (self stealth, cloak, omni) is off while its
// upkeep gets nothing, and also while its army's store is depleted (latched at 0 until the return level), whatever the income
inline bool EnergyIntelOff(bool upkeepBlocks, bool energyUpkeep, bool depleted) { return upkeepBlocks || (energyUpkeep && depleted); }

// DS-000251 (FAF DisableUnitIntel skips AllIntelMaintenanceFree lanes): a unit whose radar and sonar are maintenance-free keeps
// them at full range while its paid fields (cloak, stealth, jam) go off
inline float FreeSensorScale(bool freeSensors, float scale) { return freeSensors ? 1.0f : scale; }

// PARITY (URL0001_unit.bp:593, URL0301_unit.bp:505, UEL0301_unit.bp:543 ActiveIntel; the other command units FreeIntel): the
// omni of a command unit or deputy is maintenance-free: paid abilities off or unpaid, or an empty store, leave it on
inline bool OmniUpkeepOff(bool freeOmni, bool energyIntelOff) { return energyIntelOff && !freeOmni; }

// PARITY (Unit.lua:4915 OnAttachedToTransport, DisableShield ends maintenance): a transport drops a bubble shield and its upkeep;
// a shield that stays on when carried keeps paying. defEnergyUpkeep: the def's own, which on a shield unit is the shield's
inline bool CarriedShieldUpkeepStops(bool carried, bool shieldOffWhenCarried, float defEnergyUpkeep)
{ return carried && shieldOffWhenCarried && defEnergyUpkeep > 0; }

// PARITY (MassCollectionUnit.lua:67-112 times faf-re Unit.cpp:12751-12795, CEconomy.cpp:372-460): what an upgrading extractor
// makes of its full output, from the last settle. Its build and upkeep are one request there, so the lower share holds, times the
// script's energy factor; out of mass the script divides the mass factor out again. `perSecond`: what the unit asks
inline float UpgradingFeed(bool paused, float upkeepShare, float massShare, float energyShare, Amounts stored, Amounts perSecond,
	Amounts income, Amounts request) {
	const auto Frac = [](float held, float asks, float in, float all) {
		return held < asks && all > 0 ? std::min(1.0f, in / all) : 1.0f;
	};
	const float e = Frac(stored.e, perSecond.e, income.e, request.e);
	if (paused) return e * upkeepShare;
	const float low = std::min(massShare, energyShare);
	if (!(stored.m < 1)) return e * low;
	const float m = Frac(stored.m, perSecond.m, income.m, request.m);
	return m > 0 ? low / m : 0.0f;
}

struct Upkeep {
	Amounts perSecond;             // the def's, plus installed enhancements
	bool on = true;
	bool pay = false;              // took part in the last settle (its toggle on, no restart wait)
	bool stalled = false;          // got nothing: waits for its restart delay once supply returns
	bool hasShare = false;
	float share = 0;               // of the last settle that reached it
	Step restartAt = NO_STEP;
};

// before the settle. True: it is a standing consumer of `perSettle` now (a fixed-time army runs free and is not).
bool BeginUpkeep(Upkeep& k, bool active, Step now, bool freeArmy, float adjacency, float settlesPerSecond, Amounts& perSettle);

// after the settle: its share. isField: a radar, sonar or jamming unit waits per army, not here. restartSteps: its delay.
void EndUpkeep(Upkeep& k, float share, Step now, bool isField, Step restartSteps);

// a producer's booked output per second (ECO-014 v2 R3: adjacency adds to the base; extra is added after)
Amounts Booked(Amounts def, Amounts engineMake, Amounts adjacency, Amounts extra, bool off);

// one army's energy share averaged over the window (a ring with a running sum)
class PowerWindow {
public:
	// share: this settle's energy share. window: its length in settles. wait: the field restart wait in steps.
	void Settle(float share, Step now, int32_t window, Step wait);

	float Fraction() const { return fraction; }      // fields: with the restart wait
	float RawFraction() const { return raw; }        // shields and abilities: without it
	float Scale() const { return scale; }            // the field range factor, in whole per cents
	void Save(Registry::Writer& out) const;          // a saved game (EconomySave.cpp)
	bool Load(Registry::Reader& in);

private:
	std::vector<float> fed;
	std::vector<float> plain;
	float sum = 0;
	float plainSum = 0;
	float last = 1;
	int32_t at = 0;                // the slot written last, 1-based as the Lua's
	Step waitUntil = NO_STEP;
	float fraction = 1;
	float raw = 1;
	float scale = 1;
};

// a field's range: written only when it moves by `step` elmos or more, or reaches 0 or full. True: write `range`.
bool FieldRange(float full, float fraction, bool hasHad, float had, float step, float& range);

} // namespace KT1::Core::Economy
