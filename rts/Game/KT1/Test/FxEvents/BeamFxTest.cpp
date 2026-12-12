/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free tests of the BeamLaser beam row (07-008): SampleWeapon's beam* fields on WeaponFx, against the
// blueprint defaults nudged near (FxDefsPlan.h FxWeaponFacts, FxSampleDefs.cpp). Every table here is made up.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <string>

using namespace KT1::Core::Fx;
using KT1::Core::Rate;

namespace {

struct Plan {
	FxEventsConfig config;
	FxFacts facts;
	FxDefsPlan plan;

	static FxFacts Facts() {
		FxFacts f;
		f.factions = {"hum", "arachnid", "gry", "hadean"};
		f.blastClasses = {"small_arms", "tank_shell", "artillery", "building_death", "experimental_death"};
		f.blastFamilies = {"cannon", "beam", "missile", "flak", "torpedo", "plasma", "flame"};
		f.slotLetters = {"a", "x", "y", "z"};
		f.familyOfClass = {{"beam", "beam"}};
		f.deathOfWeapon = {{"sp_death_structure", "structure"}};
		return f;
	}
	Plan() : facts(Facts()), plan(config, facts, FxModOptions{true, false, false}, {}) {}
};

FxWeaponFacts Weapon(const char* name, const char* type) {
	FxWeaponFacts w;
	w.name = name;
	w.type = type;
	w.damage = 400.0f;
	w.areaOfEffect = 24.0f;
	w.rgb[0] = 0.25f;
	w.rgb[1] = 0.5f;
	w.rgb[2] = 1.0f;
	return w;
}

bool Has(uint32_t flags, uint32_t bit) { return (flags & bit) != 0; }

} // namespace

KT1_CASE("FXBM-DEFAULTS", "unset beam fields take the nudged fallbacks; a cannon's beam row stays zero") {
	Rate::SetStepsPerSecond(30);   // DESIGN
	Plan p;
	// every beam field unset (0, lodCutoff at its 200 default): the section 2 fallbacks, BeamFx set
	const WeaponFx beam = p.plan.SampleWeapon(Weapon("beam", "BeamLaser"));
	KT1_CHECK(Has(beam.flags, WeaponFlag::BeamFx));
	KT1_CHECK(Has(beam.flags, WeaponFlag::BeamColour));
	KT1_CHECK_EQ(beam.beamThickness, 1.05f);
	KT1_CHECK_EQ(beam.beamCoreThickness, 0.26f);
	KT1_CHECK_EQ(beam.beamFlareSize, 15.5f);
	KT1_CHECK_EQ(beam.beamTileLength, 210.0f);
	KT1_CHECK_EQ(beam.beamScrollSpeed, 5.25f);
	KT1_CHECK_EQ(beam.beamPulseSpeed, 1.05f);
	KT1_CHECK_EQ(beam.beamDecay, 0.98f);
	KT1_CHECK_EQ(beam.beamLodCutoff, 210.0f);
	KT1_CHECK_EQ(beam.beamUShift, 0.02f);
	KT1_CHECK_EQ(beam.beamVShift, 0.02f);
	KT1_CHECK_EQ(beam.beamRepeatRate, 0.0f);        // the single-stretch sentinel stays exact
	KT1_CHECK_EQ(beam.beamFallbackLength, 10.5f);
	KT1_CHECK_EQ(beam.beamLifetimeTicks, 1.05f);
	KT1_CHECK_EQ(beam.beamRgb[0], 0.25f);           // an authored edge colour passes through
	KT1_CHECK_EQ(beam.beamRgb2[0], 1.0f);           // an unset core colour takes its fallback
	KT1_CHECK_EQ(beam.beamRgb2[1], 1.0f);
	KT1_CHECK_EQ(beam.beamRgb2[2], 0.98f);
	KT1_CHECK(!beam.beamLargeBeam);
	KT1_CHECK(std::string(beam.beamTex).empty());
	// unset colours (all zero, or exactly the engine defaults) take the nudged edge and core fallbacks
	FxWeaponFacts unset = Weapon("beam2", "BeamLaser");
	unset.rgb[0] = unset.rgb[1] = unset.rgb[2] = 0.0f;
	unset.rgb2[0] = unset.rgb2[1] = unset.rgb2[2] = 1.0f;
	const WeaponFx bare = p.plan.SampleWeapon(unset);
	KT1_CHECK_EQ(bare.beamRgb[0], 1.0f);
	KT1_CHECK_EQ(bare.beamRgb[1], 0.52f);
	KT1_CHECK_EQ(bare.beamRgb[2], 0.0f);
	KT1_CHECK_EQ(bare.beamRgb2[2], 0.98f);
	// a cannon gets no beam row, whatever its facts carry (beamRgb is the older every-weapon colour, not the row)
	FxWeaponFacts cannon = Weapon("gun", "Cannon");
	cannon.thickness = 9.0f;
	cannon.coreThickness = 0.5f;
	cannon.flareSize = 9.0f;
	cannon.tileLength = 9.0f;
	cannon.scrollSpeed = 9.0f;
	cannon.pulseSpeed = 9.0f;
	cannon.beamDecay = 0.5f;
	cannon.lodCutoff = 9.0f;
	cannon.uShift = 9.0f;
	cannon.vShift = 9.0f;
	cannon.repeatRate = 9.0f;
	cannon.fallbackLength = 9.0f;
	cannon.lifetimeTicks = 9.0f;
	cannon.rgb2[0] = cannon.rgb2[1] = cannon.rgb2[2] = 1.0f;
	cannon.largeBeam = true;
	cannon.tex1 = "gun_tex";
	const WeaponFx plain = p.plan.SampleWeapon(cannon);
	KT1_CHECK(!Has(plain.flags, WeaponFlag::BeamFx));
	KT1_CHECK_EQ(plain.beamThickness, 0.0f);
	KT1_CHECK_EQ(plain.beamCoreThickness, 0.0f);
	KT1_CHECK_EQ(plain.beamFlareSize, 0.0f);
	KT1_CHECK_EQ(plain.beamTileLength, 0.0f);
	KT1_CHECK_EQ(plain.beamScrollSpeed, 0.0f);
	KT1_CHECK_EQ(plain.beamPulseSpeed, 0.0f);
	KT1_CHECK_EQ(plain.beamDecay, 0.0f);
	KT1_CHECK_EQ(plain.beamLodCutoff, 0.0f);
	KT1_CHECK_EQ(plain.beamUShift, 0.0f);
	KT1_CHECK_EQ(plain.beamVShift, 0.0f);
	KT1_CHECK_EQ(plain.beamRepeatRate, 0.0f);
	KT1_CHECK_EQ(plain.beamFallbackLength, 0.0f);
	KT1_CHECK_EQ(plain.beamLifetimeTicks, 0.0f);
	KT1_CHECK_EQ(plain.beamRgb2[0], 0.0f);
	KT1_CHECK_EQ(plain.beamRgb2[1], 0.0f);
	KT1_CHECK_EQ(plain.beamRgb2[2], 0.0f);
	KT1_CHECK(!plain.beamLargeBeam);
	KT1_CHECK(std::string(plain.beamTex).empty());
}

KT1_CASE("FXBM-AUTHORED", "authored beam values pass through, core clamped, texture name cut") {
	Plan p;
	FxWeaponFacts w = Weapon("beam", "BeamLaser");
	w.thickness = 3.5f;
	w.coreThickness = 1.4f;
	w.flareSize = 20.0f;
	w.tileLength = 123.0f;
	w.scrollSpeed = 7.0f;
	w.pulseSpeed = 2.0f;
	w.beamDecay = 0.9f;
	w.lodCutoff = 321.0f;
	w.uShift = -1.5f;
	w.vShift = 2.5f;
	w.repeatRate = 2.5f;
	w.fallbackLength = 42.0f;
	w.lifetimeTicks = 9.0f;
	w.rgb2[0] = 0.2f;
	w.rgb2[1] = 0.4f;
	w.rgb2[2] = 0.6f;
	w.largeBeam = true;
	w.tex1 = "phason_laser_beam_01_emit_bp_long";
	const WeaponFx beam = p.plan.SampleWeapon(w);
	KT1_CHECK(Has(beam.flags, WeaponFlag::BeamFx));
	KT1_CHECK_EQ(beam.beamThickness, 3.5f);
	KT1_CHECK_EQ(beam.beamCoreThickness, 1.0f);     // clamped to [0, 1]
	KT1_CHECK_EQ(beam.beamFlareSize, 20.0f);
	KT1_CHECK_EQ(beam.beamTileLength, 123.0f);
	KT1_CHECK_EQ(beam.beamScrollSpeed, 7.0f);
	KT1_CHECK_EQ(beam.beamPulseSpeed, 2.0f);
	KT1_CHECK_EQ(beam.beamDecay, 0.9f);
	KT1_CHECK_EQ(beam.beamLodCutoff, 321.0f);
	KT1_CHECK_EQ(beam.beamUShift, -1.5f);
	KT1_CHECK_EQ(beam.beamVShift, 2.5f);
	KT1_CHECK_EQ(beam.beamRepeatRate, 2.5f);
	KT1_CHECK_EQ(beam.beamFallbackLength, 42.0f);
	KT1_CHECK_EQ(beam.beamLifetimeTicks, 9.0f);
	KT1_CHECK_EQ(beam.beamRgb2[0], 0.2f);
	KT1_CHECK_EQ(beam.beamRgb2[1], 0.4f);
	KT1_CHECK_EQ(beam.beamRgb2[2], 0.6f);
	KT1_CHECK(beam.beamLargeBeam);
	KT1_CHECK_EQ(std::string(beam.beamTex).size(), static_cast<size_t>(NAME_LEN - 1));
	KT1_CHECK(std::string(beam.beamTex) == w.tex1.substr(0, NAME_LEN - 1));
}

KT1_CASE("FXBM-CLAMPS", "clamps and the no-cull zero, old lod defaults nudged") {
	Plan p;
	FxWeaponFacts w = Weapon("beam", "BeamLaser");
	w.thickness = -2.0f;
	w.repeatRate = -1.0f;
	w.lodCutoff = 0.0f;
	w.beamDecay = 0.9f;
	const WeaponFx clamped = p.plan.SampleWeapon(w);
	KT1_CHECK_EQ(clamped.beamThickness, 1.05f);
	KT1_CHECK_EQ(clamped.beamRepeatRate, 0.0f);
	KT1_CHECK_EQ(clamped.beamLodCutoff, 0.0f);      // 0 is no cull, not the 210 fallback
	KT1_CHECK_EQ(clamped.beamDecay, 0.9f);          // an authored decay passes through
	FxWeaponFacts lod200 = Weapon("lod200", "BeamLaser");
	lod200.lodCutoff = 200.0f;
	KT1_CHECK_EQ(p.plan.SampleWeapon(lod200).beamLodCutoff, 210.0f);
	FxWeaponFacts lod150 = Weapon("lod150", "BeamLaser");
	lod150.lodCutoff = 150.0f;
	KT1_CHECK_EQ(p.plan.SampleWeapon(lod150).beamLodCutoff, 160.0f);
	FxWeaponFacts lodNeg = Weapon("lodneg", "BeamLaser");
	lodNeg.lodCutoff = -5.0f;
	KT1_CHECK_EQ(p.plan.SampleWeapon(lodNeg).beamLodCutoff, 0.0f);
	FxWeaponFacts lod1000 = Weapon("lod1000", "BeamLaser");
	lod1000.lodCutoff = 1000.0f;   // the engine lodDistance tag default FxDefsBuild passes for an unauthored lodDistance
	KT1_CHECK_EQ(p.plan.SampleWeapon(lod1000).beamLodCutoff, 210.0f);
	FxWeaponFacts thick2 = Weapon("thick2", "BeamLaser");
	thick2.thickness = 2.0f;       // the engine thickness tag default FxDefsBuild passes for an unauthored thickness
	KT1_CHECK_EQ(p.plan.SampleWeapon(thick2).beamThickness, 1.05f);
}
