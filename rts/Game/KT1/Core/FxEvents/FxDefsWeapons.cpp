/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: one weapon's row of the def tables: fx_core.lua's Initialize, gamedata/fx_blast.lua OfWeapon and
// SizeClass with fx_blasts.lua, and the watch lists of gfx_scorch, fx_script_relay, fx_depth and fx_wreck_physics.
// No engine include.

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <algorithm>
#include <optional>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxDefsText.h"

namespace KT1::Core::Fx {

namespace {

using DefsText::Find;
using DefsText::IndexOf;
using DefsText::Number;
using DefsText::TIER_NAMES;
using DefsText::TierOf;
using DefsText::Value;

constexpr float CONTACT_STEPS_PER_S = 30;   // KT1 lint: allow frame-literal DESIGN: fx_contact_every counts frames of the 30 Hz the looks were written for

// gamedata/fx_blast.lua B.SizeClass; death: B.DEATH_OF_WEAPON's value, "" for a weapon's hit
std::string_view SizeClass(std::string_view death, std::string_view scale, std::string_view arc) {
	if (death == "experimental") return "experimental_death";
	if (death == "structure") return "building_death";
	if (death == "unit") return "tank_shell";
	if (arc == "high" || scale == "l" || scale == "xl") return "artillery";
	if (scale == "m") return "tank_shell";
	return "small_arms";
}

ScriptTree TreeOf(std::string_view name) {
	if (name == "nuk_dq") return ScriptTree::NukDq;
	if (name == "nuk_dp") return ScriptTree::NukDp;
	if (name == "nuk_dz") return ScriptTree::NukDz;
	if (name == "cls_a") return ScriptTree::ClsA;
	if (name == "stm_dh") return ScriptTree::StmDh;
	if (name == "lch_dz") return ScriptTree::LchDz;
	return ScriptTree::None;
}

// a hit drawn whole by the large blast (B.OwnedElsewhere)
bool OwnedElsewhere(const FxTextMap& params) { return Value(params, "fx_hit_owner") == "strategic"; }

} // namespace

FxDefsPlan::FxDefsPlan(const FxEventsConfig& config, const FxFacts& facts, const FxModOptions& mods, FxEffectIds effectIds)
	: config(config), facts(facts), mods(mods), catalog(facts.effects, effectIds) {
	// a front end has no criteria deaths, which the caller may say in the config; its weapons' hit names do not change
	criteriaOwnsHits = !mods.critFxOff && (mods.frontend || config.core.criteria_owns_hits);
}

FxDefsPlan::BlastPick FxDefsPlan::PickBlast(const FxWeaponFacts& weapon) const {
	const FxTextMap& p = weapon.params;
	const std::string* death = Find(facts.deathOfWeapon, weapon.name);
	const std::string* fxClass = Find(p, "fx_class");
	if (death == nullptr && fxClass == nullptr) return {};
	const std::string_view cls = fxClass != nullptr ? std::string_view(*fxClass) : std::string_view();
	// a look without a core: its hits are its own ("charged" keeps one)
	if (death == nullptr && IndexOf(facts.noCore, cls) >= 0 && cls != "charged") return {};
	BlastPick pick;
	const std::string_view scale = Value(p, "fx_scale");
	pick.cls = SizeClass(death != nullptr ? std::string_view(*death) : std::string_view(), scale, Value(p, "arc"));
	if (death == nullptr) {
		if (cls == "rail" || cls == "charged" || cls == "dart" || cls == "plasma") pick.cls = "small_arms";
		if (const std::string* own = Find(p, "fx_core")) pick.cls = *own;   // a variant's own core size
		if (cls == "bomb") pick.cls = (scale == "l" || scale == "xl") ? "artillery" : "tank_shell";
	}
	pick.family = Value(facts.familyOfClass, cls, "cannon");
	pick.faction = Value(p, "fx_faction", "hum");
	return pick;
}

const BlastCoreRow* FxDefsPlan::CoreOf(std::string_view blastClass) const {
	for (const BlastCoreRow& row : config.blast.cores)
		if (row.blast_class == blastClass) return &row;
	return nullptr;
}

// fx_core: the hit the explosion spawns; "hitcore" (no flash, no glow) where something else owns the flash
void FxDefsPlan::Hit(const FxWeaponFacts& weapon, const BlastPick& pick, SynWeapon& out) const {
	const std::string* named = Find(weapon.params, "fx_hit");
	if (named == nullptr || OwnedElsewhere(weapon.params) || Value(weapon.params, "fx_pooled") == "1") return;
	std::string name = *named;
	const bool death = Find(facts.deathOfWeapon, weapon.name) != nullptr;
	const bool ball = Value(weapon.params, "fx_hit_ball") != "0";     // without the ball nothing else owns the flash: the whole hit
	if (ball && !death && (criteriaOwnsHits || CoreOf(pick.cls) != nullptr) && name.ends_with("_hit")) {
		const std::string core = name + "core";
		if (catalog.Known(core)) name = core;
	}
	if (catalog.Known(name)) out.hit = catalog.Ref(name);
}

// fx_blasts: the classified blast and its core
void FxDefsPlan::Blast(const FxWeaponFacts& weapon, const BlastPick& pick, SynWeapon& out) const {
	if (mods.frontend || pick.cls.empty() || OwnedElsewhere(weapon.params)) return;
	const bool death = Find(facts.deathOfWeapon, weapon.name) != nullptr;
	// PARITY: lua/sim/Unit.lua DeathThread, lua/defaultexplosions.lua:233-326: what a dying unit shows is its one death by layer and size,
	// which the death sets play. The weapon it dies with has no look: no hit flash, smoke or shock beside them
	if (death && config.death.one_timeline) return;
	out.blastClass = static_cast<BlastClass>(IndexOf(facts.blastClasses, pick.cls) + 1);     // unknown: None
	out.blastFamily = static_cast<BlastFamily>(IndexOf(facts.blastFamilies, pick.family) + 1);
	out.faction = static_cast<Faction>(std::max(0, IndexOf(facts.factions, pick.faction)));
	out.beamBlast = pick.family == "beam";
	const BlastCoreRow* core = CoreOf(pick.cls);
	if (core == nullptr || death) return;   // a death's own effect is its core
	// the name table has no core without its flash, so the Lua spawns none while the criteria flash owns hits
	out.blastCore = catalog.Ref(criteriaOwnsHits ? core->effect + config.blast.noflash_suffix : core->effect);
}

// the look's detonation decal and its gated ground puff
void FxDefsPlan::Marks(const FxTextMap& params, SynWeapon& out) const {
	const std::string* fxClass = Find(params, "fx_class");
	if (fxClass == nullptr) return;
	const FxLookFacts* gated = nullptr;
	const FxLookFacts* decal = nullptr;
	const FxLookFacts* beam = nullptr;
	for (const FxLookFacts& look : facts.looks) {   // a later look of the class replaces an earlier one
		if (look.fxClass != *fxClass) continue;
		if (look.hasGated) gated = &look;
		if (look.hasDecal) decal = &look;
		if (look.hasBeamScorch) beam = &look;
	}
	if (decal != nullptr) {
		out.decal = true;
		out.decalSize = decal->decalSize;
		out.decalLife = decal->decalLife;
		out.decalCut = decal->decalCut;
	}
	if (beam != nullptr && beam->beamEveryS > 0.0f) {
		BeamScorch& b = out.beamScorch;
		b.on = true;
		b.everySteps = Rate::Every(beam->beamEveryS);
		b.moveMin = beam->beamMove * config.core.gate_radius_unit;
		b.size = beam->beamSize * config.core.gate_radius_unit;
		b.sizePlus = beam->beamSizePlus * config.core.gate_radius_unit;
		b.lifeS = beam->beamLifeTicks * 0.1f;   // the pack's ticks of 0.1 s (G0-WVFXBEAM [scorch])
	}
	if (gated == nullptr || !(gated->radius > 0)) return;
	GatedPuff& g = out.gated;
	g.on = true;
	g.gate = gated->gate;
	g.radius = gated->radius * config.core.gate_radius_unit;
	if (const std::string* faction = Find(params, "fx_faction"))
		g.puff = catalog.Ref(LibraryName(*faction, *fxClass, Value(params, "fx_scale", "s"), "puff"));
}

// fx_core: the unit-hit confirmation, the unit set, a beam's contact gap and the depth class
// The weapon's own set shows where a shot strikes a unit (FxLogic HitSet); a weapon without one confirms each damaged unit
// with the set of its class, faction and tier.
void FxDefsPlan::UnitHits(const FxWeaponFacts& weapon, SynWeapon& out) const {
	const FxTextMap& params = weapon.params;
	const std::string* fxClass = Find(params, "fx_class");
	const std::string* faction = Find(params, "fx_faction");
	const std::string_view scale = Value(params, "fx_scale", "s");
	out.throws = Value(params, "fx_hit_throw") == "1";
	out.shieldSet = catalog.OwnShieldSet(Value(params, "fx_hit"));
	if (Value(params, "fx_pooled") != "1") {
		const std::string_view hit = Value(params, "fx_hit");
		out.unitSet = catalog.OwnUnitSet(hit);
		// a hit thrown along the shot is drawn for every surface: without a set for units it is its own on them too
		if (out.unitSet.effect == NO_EFFECT && out.throws) out.unitSet = catalog.OwnHit(hit);
		if (out.unitSet.effect == NO_EFFECT && fxClass != nullptr && faction != nullptr) {
			for (size_t t = 0; t < TIER_NAMES.size(); ++t)
				out.confirm[t] = catalog.Ref(LibraryName(*faction, *fxClass, TIER_NAMES[t], "confirm"));
		}
	}
	if (Value(params, "fx_unit_hit") == "1") out.unitHitTier = static_cast<int8_t>(TierOf(scale));
	if (const std::optional<float> every = Number(Find(params, "fx_contact_every")))
		out.contactSteps = Rate::Steps(*every / CONTACT_STEPS_PER_S);
	if (weapon.type == "BeamLaser" && out.contactSteps == 0) out.unitSetSteps = Rate::Steps(config.core.confirm_gap_s);
	// the design look under water (Draw/FxFields/Depth). PARITY:lua EffectTemplates.lua AQuasarAntiTorpedoHit and the like: with
	// the original's data a weapon shows its own hit, muzzle and splash alone (film L21994: two hits on one spot)
	if (mods.designData && fxClass != nullptr && *fxClass == "depth") {
		out.depthTier = static_cast<uint8_t>(TierOf(scale) + 1);
		out.depthLaunch = true;
	}
}

SynWeapon FxDefsPlan::Weapon(const FxWeaponFacts& weapon) const {
	SynWeapon out;
	const BlastPick pick = PickBlast(weapon);
	Hit(weapon, pick, out);
	Marks(weapon.params, out);
	UnitHits(weapon, out);
	Blast(weapon, pick, out);
	// PARITY:lua Projectile.lua:399: a mark for every shot with a damage radius, none without; its size by the weapon (Draw/Decals)
	out.scorchWatched = weapon.areaOfEffect > config.relay.scorch_min_area && weapon.type != "BeamLaser";
	if (!mods.designData) out.script = TreeOf(Value(facts.treeOfClass, Value(weapon.params, "fx_class")));
	out.push = PushWeaponOf(config.wreck, weapon.damage, weapon.areaOfEffect);
	return out;
}

} // namespace KT1::Core::Fx
