/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the engine-free rules of what Rules/FxEvents publishes for the draw systems (FxSamples.h): the draw
// side's def rows (the start-up reads of gfx_unit_fx, LuaUI/fx/muzzle.lua, gfx_build_fx, gfx_tracks, fx_cloak,
// gfx_criteria_fx and fx_blasts) and the small per step choices (builder moving, weld pieces, feet, charged weapons).
// The def rows are made by FxDefsPlan (FxDefsPlan.h SampleWeapon, SampleUnit, SampleFeature). No engine include.

#ifndef KT1_FX_SAMPLE_PLAN_H
#define KT1_FX_SAMPLE_PLAN_H

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "Game/KT1/Core/IntelCoverage/FieldReach.h"

namespace KT1::Core::Fx {

// the draw side's def rows by def id, only ids the engine has; `*Count`: ids are below this
struct FxDrawDefs {
	std::vector<std::pair<int32_t, WeaponFx>> weapons;
	std::vector<std::pair<int32_t, UnitDefFx>> units;
	std::vector<std::pair<int32_t, FeatureDefFx>> features;
	int32_t weaponCount = 0, unitCount = 0, featureCount = 0;
};

// ---------------------------------------------------------------- def facts

// the engine's weaponType; a type the effects do not tell apart: Other
WeaponType WeaponTypeOf(std::string_view name);
// "r g b" anywhere in the text (muzzle.lua fx_muzzle_color); false: no three numbers, `rgb` untouched
bool ReadMuzzleColour(std::string_view text, float (&rgb)[3]);
// the effect set of a race; none: the Human one
Faction FactionOf(Ident::Race race);
// customParams effect_race where a unit borrows another race's effects, else its own race
Faction UnitFactionOf(const Ident::Unit& is, std::string_view effectRace);
// a jammer by spc_jam_radius, else customParams ambient_kind: "power", "radar" or "extract"
AmbientKind AmbientKindOf(std::string_view kind, bool jams, bool stealthField = false);
uint8_t AmbientTierOf(AmbientKind kind, const Ident::Unit& is);     // UnitDefFx::ambientTier
// the movement descriptor (customParams pm_desc, "key=value;..."): fills loco, legs, parts, desc*, and the TreadMarks and
// AnimatedDeath flags
void ReadMoveDesc(std::string_view desc, UnitDefFx& out);
// U.TreePoints: how many points a burning plant of this prop_class has; 0: not a plant that burns
uint8_t TreePointsOf(std::string_view propClass);
// a feature of this def gets a FeatureFxSample
bool FeatureSampled(const FeatureDefFx& def);

// ---------------------------------------------------------------- per step

// what a unit def's units need besides their UnitFxSample
struct UnitNeed {
	float buildDistance = 0.0f;
	uint8_t legs = 0;                  // feet to publish, at most TRACK_FEET; 0: no TrackSample
	bool builder = false;              // may have a BuildSample
	bool mayCloak = false;             // its rules param int_cloak is asked
	bool contrail = false;             // flies: may have a ContrailSample
	bool charged = false;              // has a charged weapon: may have a MuzzleSample (the caller sets it)
	AmbientKind field = AmbientKind::None;  // only field emitters need live coverage
	bool extractor = false;           // only extractor ambience reads the production switch
	bool submarine = false;           // its mover is asked whether it is surfacing
};
UnitNeed NeedOf(const UnitDefFx& def);

// A disabled coverage rule leaves the legacy activation check in charge.
inline bool FieldOff(AmbientKind kind, bool coverage, const IntelCoverage::RingRadii& reach) {
	if (!coverage) return false;
	if (kind == AmbientKind::Jammer) return reach.jam <= 0;
	if (kind == AmbientKind::Stealth) return reach.stealthRadar <= 0 && reach.stealthSonar <= 0;
	if (kind == AmbientKind::Radar) return reach.radar <= 0 && reach.omni <= 0;
	return false;
}

// horizontal speed above the reclaim stream's limit (gfx_reclaim_particles.lua); velocity in elmos per step
bool BuilderMoving(float velX, float velZ, float stepSeconds);
// the build effect's source on a builder without a nano piece, and its aim at a feature
Vec3 BuilderTop(const Vec3& pos, float height);
Vec3 FeatureAim(const Vec3& pos);
// the work whose zaps land on the target's pieces (fx_build_logic.lua L.Welds; units only)
bool WantsTargetPieces(BuildWork kind, bool targetIsFeature);
// up to BUILD_POINTS different pieces of `pieces`, evenly spread; the spread moves one piece a step, so every piece is
// published within ceil(pieces / BUILD_POINTS) steps. No random draw. Returns the entries used.
int32_t SpreadPieces(int32_t pieces, int32_t step, std::array<int32_t, BUILD_POINTS>& out);
// the foot piece of leg k (from 1): "sole<k>", else "foot<k>", else "leg<k>" (gfx_tracks.lua); -1: none. A later piece
// of the same name wins, as in the Lua's piece map.
// `out[i]` is leg i + 1. Returns the legs from the first that all have a piece: only those can be published.
int32_t FootPieces(std::span<const std::string_view> pieces, int32_t legs, std::array<int32_t, TRACK_FEET>& out);
// the pieces whose names start "contrail" (any case), in model order, at most CONTRAIL_POINTS. Returns the entries used.
int32_t ContrailPieces(std::span<const std::string_view> pieces, std::array<int32_t, CONTRAIL_POINTS>& out);
// Fill an otherwise empty contrail binding from a complete, unambiguous pair of wingtip sockets.
bool FighterWingPair(const UnitDefFx& def, std::span<const std::string_view> pieces, std::array<int32_t, CONTRAIL_POINTS>& out);
// appends weapon number `index + 1` to the sample; false: the sample is full
bool AddMuzzle(MuzzleSample& sample, int32_t index, const Vec3& muzzle);

} // namespace KT1::Core::Fx

#endif
