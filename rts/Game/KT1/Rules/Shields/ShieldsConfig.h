/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: the system's config, game/data/kt1/shields.json (LUA-FREE S22). Engine-free.
// Replaces the shd section of gamedata/cmb_values.lua (cmb_roster.toml, design/rules.toml) and the gadget's constants.
// The defaults are the design layer's numbers; the development roster's values come from the data file.

#ifndef KT1_RULES_SHIELDS_CONFIG_H
#define KT1_RULES_SHIELDS_CONFIG_H

#include "Game/KT1/Data/Schema.h"

namespace KT1 {

struct ShieldsConfig {
	float elmosPerMu = 8;                  // REQ OUT-0001: elmos in one map unit (shd_radius, shd_center_height are map units)
	float spillFractionDefault = 0.2f;     // PLACEHOLDER (Q31, own numbers): CMB-010 R5 when a def gives no shd_spill
	float rechargeTimeDefault = 6.0f;      // PLACEHOLDER (Q31, own numbers): CMB-009 R4, seconds, when a def gives none
	float decayTime = 5.0f;                // DESIGN (owner 2026-11-20): CMB-009 v4 R10, seconds from zero power to down
	float energyReturnRatio = 0.1f;        // DESIGN (owner 2026-11-20): CMB-009 v3 R2, share of the store capacity
	float energyReturnLargeStore = 10000;  // DESIGN (owner 2026-11-20): capacity from which the fixed amount applies
	float energyReturnAmount = 1000;       // DESIGN (2026-11-10): energy stored, for a large store
	float blastKeepS = 1.0f;               // DESIGN (2026-10-30): seconds a blast is kept for the farther units (30 frames)

	void Describe(Data::Schema& s) {
		s.Field("elmos_per_mu", elmosPerMu, Data::AtLeast(0));
		s.Field("spill_fraction_default", spillFractionDefault, Data::Between(0, 1));
		s.Field("recharge_time_default", rechargeTimeDefault, Data::AtLeast(0));
		s.Field("decay_time", decayTime, Data::AtLeast(0));
		s.Field("energy_return_ratio", energyReturnRatio, Data::Between(0, 1));
		s.Field("energy_return_large_store", energyReturnLargeStore, Data::AtLeast(0));
		s.Field("energy_return_amount", energyReturnAmount, Data::AtLeast(0));
		s.Field("blast_keep_s", blastKeepS, Data::AtLeast(0));
	}
};

} // namespace KT1

#endif
