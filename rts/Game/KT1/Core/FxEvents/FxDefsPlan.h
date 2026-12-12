/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the rules that make the per def tables (FxState.h FxDefs) from what a def and the game's look tables
// say: effect names, tiers, and which weapon, unit and feature gets which row. It ports the start-up parts of fx_core,
// fx_blasts (gamedata/fx_blast.lua), fx_build_sets, fx_death_sets, fx_script_relay, fx_wreck_physics, gfx_scorch,
// gfx_criteria_fx and fx_depth. Rules/FxEvents/FxDefsBuild.cpp fills the facts (engine defs and gamedata/kt1/fxfacts.lua)
// and resolves effect names. The draw side's def rows (FxSamplePlan.h) come from the same facts. No engine include.

#ifndef KT1_FX_DEFS_PLAN_H
#define KT1_FX_DEFS_PLAN_H

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Core/FxEvents/FxState.h"

namespace KT1::Core::Fx {

using FxTextMap = std::map<std::string, std::string, std::less<>>;   // a def's customParams, or a map of the facts file

// ---------------------------------------------------------------- the facts of gamedata/kt1/fxfacts.lua

struct FxLookFacts {                     // one look class with a gated scorch row or a detonation decal
	std::string fxClass;
	bool hasGated = false, leaves = false;
	float gate = 0.0f, size = 0.0f, sizePlus = 0.0f, life = 0.0f, lifePlus = 0.0f;
	float radius = 0.0f;                 // map units; 0: the row marks nothing
	bool hasDecal = false;
	float decalSize = 0.0f, decalLife = 0.0f;
	bool hasBeamScorch = false;          // WVFX-BEAM-001 R7: a beam class's sweeping scorch
	float beamEveryS = 0.0f, beamMove = 0.0f, beamSize = 0.0f, beamSizePlus = 0.0f, beamLifeTicks = 0.0f;   // seconds; map units; ticks
};

struct FxFacts {
	std::vector<std::string> effects;    // the effect budget's name table: "name", a library effect "name faction class scale part"
	std::vector<std::string> factions;   // in the order of Faction
	std::vector<std::string> blastClasses;    // in the order of BlastClass, from SmallArms
	std::vector<std::string> blastFamilies;   // in the order of BlastFamily, from Cannon
	std::vector<std::string> noCore;     // look classes without a blast core
	std::vector<std::string> slotLetters;     // the faction letter of build slot 1, 2 ...
	FxTextMap familyOfClass, deathOfWeapon, treeOfClass;
	FxTextMap codeLetters, namePrefixes; // the development lists' two maps; both empty in a player build
	std::vector<FxLookFacts> looks;      // in the looks' load order
};

// "key value" lines into a map; false: a line has no space
bool ReadLines(const std::vector<std::string>& lines, FxTextMap& out);
// "": the facts can be used, else what is wrong with them
std::string CheckFacts(const FxFacts& facts, const FxEventsConfig& config);

// ---------------------------------------------------------------- what a def says

struct FxModOptions { bool frontend = false, designData = false, critFxOff = false; };
// the values of the mod options frontend, data and crit_fx_off ("": unset)
FxModOptions ReadFxModOptions(std::string_view frontend, std::string_view data, std::string_view critFxOff);

struct FxWeaponFacts {
	std::string name, type;              // the engine's weapon def name and weaponType
	FxTextMap params;
	float damage = 0.0f;                 // armour class 0
	float areaOfEffect = 0.0f;           // damages.damageAreaOfEffect, elmos
	float rgb[3] = {0.0f, 0.0f, 0.0f};   // visuals.color
	// BeamLaser-only beam facts (Rules/FxEvents/FxDefsBuild.cpp fills these from visuals.*): 0 is unset, except
	// lodCutoff, which defaults to the blueprint's 200 here and where an explicit 0 means no cull (SampleWeapon).
	float thickness = 0.0f, coreThickness = 0.0f, flareSize = 0.0f, tileLength = 0.0f;
	float scrollSpeed = 0.0f, pulseSpeed = 0.0f, beamDecay = 0.0f, lodCutoff = 200.0f;
	float uShift = 0.0f, vShift = 0.0f, repeatRate = 0.0f, fallbackLength = 0.0f, lifetimeTicks = 0.0f;
	float rgb2[3] = {0.0f, 0.0f, 0.0f};   // visuals.color2, the beam core colour
	bool largeBeam = false;               // wd->largeBeamLaser
	std::string tex1;                     // visuals.texNames[0], the beam texture name
};

struct FxUnitFacts {
	std::string name;
	FxTextMap params;
	bool canFly = false, building = false, immobile = false, canMove = false;
	float minWaterDepth = 0.0f, waterline = 0.0f, speed = 0.0f;
	float radius = 0.0f;                 // the model's, elmos; 0: no model
	// read by the draw side's row only
	float height = 0.0f, buildDistance = 0.0f;   // the model's height; elmos
	int32_t xsize = 0, zsize = 0;        // engine squares
	bool builds = false;                 // isBuilder or buildSpeed > 0
	bool canCloak = false;               // the def's canCloak
};

// ---------------------------------------------------------------- names

// the effect library's name sp_<faction>_<class>_<scale>_<part>
std::string LibraryName(std::string_view faction, std::string_view fxClass, std::string_view scale, std::string_view part);

struct FxEffectIds {                     // an effect's engine explosion generator id by name; NO_EFFECT: none
	void* ctx = nullptr;
	int32_t (*id)(void* ctx, const std::string& name) = nullptr;
};

// The names the Lua's budget knows, and those a pooled look claims.
class FxCatalog {
public:
	FxCatalog(const std::vector<std::string>& lines, FxEffectIds effectIds);
	bool Known(std::string_view name) const { return knownNames.find(name) != knownNames.end(); }
	void Pool(const FxTextMap& weaponParams);          // a pooled weapon's muzzle, hit, hitcore and confirm names
	EffectRef Ref(std::string_view name) const;        // an unknown name: no effect

private:
	FxEffectIds ids;
	std::map<std::string, std::string, std::less<>> knownNames;   // known name -> what a hit of it is drawn as below scale 1
	std::set<std::string, std::less<>> pooledNames;
};

// ---------------------------------------------------------------- the tables

class FxDefsPlan {
public:
	// after Core::Rate is set; config and facts must outlive this
	FxDefsPlan(const FxEventsConfig& config, const FxFacts& facts, const FxModOptions& mods, FxEffectIds effectIds);
	// every weapon first: a pooled name is refused whichever weapon asks for it
	void NotePooled(const FxTextMap& weaponParams) { catalog.Pool(weaponParams); }
	SynWeapon Weapon(const FxWeaponFacts& weapon) const;
	SynUnitDef Unit(const FxUnitFacts& unit) const;
	SynFeatureDef Feature(const FxTextMap& params) const;
	// death plan and sets, build slots, wreck values, the giant's core; false: a death roster row was left out
	bool Sets(FxDefs& defs) const;
	// the draw side's rows (FxSampleDefs.cpp)
	WeaponFx SampleWeapon(const FxWeaponFacts& weapon) const;
	UnitDefFx SampleUnit(const FxUnitFacts& unit) const;
	FeatureDefFx SampleFeature(const FxTextMap& params, float radius, float height) const;

private:
	struct BlastPick {                   // gamedata/fx_blast.lua OfWeapon; cls "": no blast
		std::string cls, family, faction;
	};
	BlastPick PickBlast(const FxWeaponFacts& weapon) const;
	const BlastCoreRow* CoreOf(std::string_view blastClass) const;
	void Hit(const FxWeaponFacts& weapon, const BlastPick& pick, SynWeapon& out) const;
	void Blast(const FxWeaponFacts& weapon, const BlastPick& pick, SynWeapon& out) const;
	void Marks(const FxTextMap& params, SynWeapon& out) const;
	void UnitHits(const FxTextMap& params, SynWeapon& out) const;
	uint8_t BuildSlotOf(const FxUnitFacts& unit) const;

	const FxEventsConfig& config;
	const FxFacts& facts;
	FxModOptions mods;
	FxCatalog catalog;
	bool criteriaOwnsHits = true;
};

} // namespace KT1::Core::Fx

#endif
