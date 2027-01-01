/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Common: the scale of the economy's amounts (docs/engine/rules/ecoscale.md). The game's data hold amounts that are
// already scaled; this says by how much, for the two things data alone cannot carry:
//   - fixed amounts in code, written in the original's amounts: Mass(10.0f), Energy(10000.0f)
//   - rules that compare mass with energy or with a build time: they compare the amounts with the factor taken out again
// Read once before the definitions load (Data/EcoScaleLoad.h) from data/kt1/ecoscale.json, the same file for every player;
// it does not change during a match. Without the file both factors are 1 and every function here is the identity. No engine include.

#ifndef KT1_CORE_COMMON_ECOSCALE_H
#define KT1_CORE_COMMON_ECOSCALE_H

namespace KT1::Core {

struct EcoScale {
	float mass = 1;                // DESIGN: this game's mass for one of the original's
	float energy = 1;              // DESIGN: the same for energy
	float shortFrom = 0;           // DESIGN: the interface shortens amounts from here up (17.5k); 0: never (Core/HudKit/Amount.h)
	// of the data build only (gamedata/eco_scale.lua), named here so that the file is read without a warning
	bool rule = false;             // the build scales the set's source amounts; false: they are written in this scale
	bool roundCosts = false;       // the build rounds costs to whole numbers where that moves them little
	bool roundUpkeep = false;      // the build rounds an upkeep to the one decimal the interface shows

	// a fixed amount of the original's, in this game's amounts
	constexpr float Mass(float amount) const { return amount * mass; }
	constexpr float Energy(float amount) const { return amount * energy; }
	// an amount of this game's, in the original's: for comparing one resource with the other or with a time
	constexpr float MassOut(float amount) const { return amount / mass; }
	constexpr float EnergyOut(float amount) const { return amount / energy; }

	bool Valid() const { return shortFrom >= 0 && mass > 0 && mass <= 1 && energy > 0 && energy <= 1; }

	template<class S> void Describe(S& s) {
		s.Field("mass", mass);
		s.Field("energy", energy);
		s.Field("short_from", shortFrom);
		s.Field("rule", rule);
		s.Field("round_costs", roundCosts);
		s.Field("round_upkeep", roundUpkeep);
	}
};

inline EcoScale ecoScaleNow;       // written by SetEcoScale only
inline const EcoScale& Eco() { return ecoScaleNow; }
inline void SetEcoScale(const EcoScale& scale) { ecoScaleNow = scale.Valid() ? scale : EcoScale{}; }

} // namespace KT1::Core

#endif
