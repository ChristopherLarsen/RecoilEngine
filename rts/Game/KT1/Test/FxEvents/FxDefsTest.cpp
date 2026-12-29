/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free tests of Core/FxEvents/FxDefs* (LUA-FREE S30): the per def tables against the start-up code of fx_core,
// fx_blasts, fx_build_sets, fx_death_sets and their gamedata files. Every table here is made up for the tests.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <cstdint>
#include <string>
#include <vector>

using namespace KT1::Core::Fx;
using KT1::Core::Rate;

#define CHECK(c, msg) KT1_CHECK_MSG(c, msg)

namespace {

// an id per name, in the order asked
struct Ids {
	std::vector<std::string> names;
	static int32_t Of(void* ctx, const std::string& name) {
		std::vector<std::string>& n = static_cast<Ids*>(ctx)->names;
		for (size_t i = 0; i < n.size(); ++i)
			if (n[i] == name) return static_cast<int32_t>(i);
		n.push_back(name);
		return static_cast<int32_t>(n.size()) - 1;
	}
	FxEffectIds Ref() { return {this, &Of}; }
	std::string Name(int32_t id) const { return id < 0 ? std::string("-") : names[id]; }
};

std::string Library(const std::string& faction, const std::string& cls, const std::string& scale, const std::string& part,
	const std::string& variant = "") {
	const std::string name = LibraryName(faction, variant.empty() ? cls : cls + "_" + variant, scale, part);
	return name + " " + faction + " " + cls + " " + scale + " " + part;
}

FxFacts Facts() {
	FxFacts f;
	for (const char* cls : {"shell", "rail", "depth", "own"}) {
		for (const char* scale : {"s", "m", "l", "xl"}) {
			for (const char* part : {"hit", "hitcore", "confirm", "puff", "muzzle"})
				f.effects.push_back(Library("hum", cls, scale, part));
		}
	}
	f.effects.push_back(Library("hum", "shell", "l", "hit", "mortar"));
	f.effects.push_back(Library("gry", "bare", "s", "hit"));
	for (const char* name : {"sp_blast_tank_shell", "sp_blast_artillery", "sp_blast_experimental_death", "fxs_dth_H1",
		"fxs_dth_H2", "fxs_dth_S1", "fxs_bld_A4", "fxs_bld_C4B"})
		f.effects.push_back(name);
	f.factions = {"hum", "arachnid", "gry", "hadean"};
	f.blastClasses = {"small_arms", "tank_shell", "artillery", "building_death", "experimental_death"};
	f.blastFamilies = {"cannon", "beam", "missile", "flak", "torpedo", "plasma", "flame"};
	f.slotLetters = {"a", "x", "y", "z"};
	f.familyOfClass = {{"beam", "beam"}, {"depth", "torpedo"}, {"odd", "charged"}};
	f.deathOfWeapon = {{"sp_death_unit", "unit"}, {"sp_death_structure", "structure"}, {"spc_death_blast", "experimental"}};
	f.treeOfClass = {{"bmb_e", "nuk_dq"}, {"stm_l", "stm_dh"}};
	f.noCore = {"depth", "charged", "own"};
	f.codeLetters = {{"A", "a"}, {"X", "x"}, {"Y", "y"}, {"Z", "z"}};
	f.namePrefixes = {{"hum", "a"}, {"ara", "x"}};
	FxLookFacts own;
	own.fxClass = "own";
	own.hasGated = true;
	own.gate = 0.25f;
	own.radius = 9.0f;
	FxLookFacts again = own;
	again.radius = 3.0f;
	again.hasDecal = true;
	again.decalSize = 88.0f;
	again.decalLife = 120.0f;
	again.decalCut = 2000.0f;
	FxLookFacts flat = own;
	flat.fxClass = "depth";
	flat.radius = 0.0f;
	f.looks = {own, again, flat};
	return f;
}

FxEventsConfig Config() {
	FxEventsConfig c;
	c.blast.cores = {{"artillery", "sp_blast_artillery"}, {"tank_shell", "sp_blast_tank_shell"}};
	c.death.bound_xz_factor = 0.25f;
	c.death.timed_set = "H1";
	c.death.air_kill_set = "H2";
	c.death.selection = {{"land", 0.0f, -1.0f, "S1", "S9", 0.0f}};
	c.build.slots = {{2, "fxs_bld_A4+fxs_bld_NONE+fxs_bld_A4", 0.2f, true}, {3, "fxs_bld_C4B", 0.4f, false}, {9, "fxs_bld_A4", 0.2f, false}};
	return c;
}

struct Fixture {
	FxEventsConfig config = Config();
	FxFacts facts = Facts();
	Ids ids;
	SynWeapon Weapon(const FxWeaponFacts& w, const FxModOptions& mods = {}) {
		const FxDefsPlan plan(config, facts, mods, ids.Ref());
		return plan.Weapon(w);
	}
	SynUnitDef Unit(const FxUnitFacts& u, const FxModOptions& mods = {}) {
		const FxDefsPlan plan(config, facts, mods, ids.Ref());
		return plan.Unit(u);
	}
};

FxWeaponFacts Gun(const std::string& cls, const std::string& scale, FxTextMap more = {}) {
	FxWeaponFacts w;
	w.name = "t1_gun";
	w.type = "Cannon";
	w.areaOfEffect = 16.0f;
	w.params = {{"fx_class", cls}, {"fx_faction", "hum"}, {"fx_scale", scale}, {"fx_hit", LibraryName("hum", cls, scale, "hit")}};
	for (auto& [k, v] : more) w.params[k] = v;
	return w;
}

} // namespace

KT1_CASE("FXDEFS-NAMES", "library names, the name table and the tier a large hit is drawn at below scale 1") {
	Fixture f;
	CHECK(LibraryName("hum", "shell", "s", "hit") == "sp_hum_shell_s_hit", "the library name");
	const FxCatalog catalog(f.facts.effects, f.ids.Ref());
	CHECK(catalog.Known("sp_hum_shell_s_hit") && catalog.Known("fxs_dth_H1") && !catalog.Known("fxs_dth_h1"), "names as written");
	const EffectRef large = catalog.Ref("sp_hum_shell_xl_hit");
	CHECK(f.ids.Name(large.effect) == "sp_hum_shell_xl_hit" && f.ids.Name(large.lowEffect) == "sp_hum_shell_m_hit", "xl hit to m");
	const EffectRef core = catalog.Ref("sp_hum_shell_l_hitcore");
	CHECK(f.ids.Name(core.lowEffect) == "sp_hum_shell_m_hitcore", "l hitcore to m");
	const EffectRef variant = catalog.Ref("sp_hum_shell_mortar_l_hit");
	CHECK(f.ids.Name(variant.lowEffect) == "sp_hum_shell_m_hit", "a variant falls to the base class");
	const EffectRef same = catalog.Ref("sp_hum_shell_l_confirm");
	CHECK(same.lowEffect == same.effect && catalog.Ref("sp_hum_shell_s_hit").lowEffect == catalog.Ref("sp_hum_shell_s_hit").effect,
		"other parts and small tiers stay");
	const EffectRef none = catalog.Ref("sp_blast_artillery_noflash");
	CHECK(none.effect == NO_EFFECT && none.lowEffect == NO_EFFECT && !none.pooled, "an unknown name is never asked for");
	const FxCatalog lone({"sp_gry_bare_l_hit gry bare l hit", "sp_gry_bare_l_hit"}, f.ids.Ref());
	const EffectRef bare = lone.Ref("sp_gry_bare_l_hit");
	CHECK(f.ids.Name(bare.lowEffect) == "sp_gry_bare_m_hit", "the first entry counts; the lower name is asked for unknown or not");
}

KT1_CASE("FXDEFS-POOLED", "a pooled weapon claims its muzzle, hit, hitcore and confirm names") {
	Fixture f;
	FxCatalog catalog(f.facts.effects, f.ids.Ref());
	catalog.Pool({{"fx_hit", "sp_hum_rail_s_hit"}, {"fx_muzzle", "sp_hum_rail_s_muzzle"}});
	CHECK(!catalog.Ref("sp_hum_rail_s_hit").pooled, "only pooled weapons claim names");
	catalog.Pool({{"fx_pooled", "1"}, {"fx_hit", "sp_hum_shell_s_hit"}, {"fx_muzzle", "sp_hum_shell_s_muzzle"}});
	for (const char* part : {"hit", "hitcore", "confirm", "muzzle"})
		CHECK(catalog.Ref(LibraryName("hum", "shell", "s", part)).pooled, part);
	CHECK(!catalog.Ref("sp_hum_shell_m_hit").pooled && !catalog.Ref("sp_hum_shell_s_puff").pooled, "its own tier and parts only");
}

KT1_CASE("FXDEFS-FACTS", "the facts file's lines and its checks, and the mod options") {
	FxTextMap map;
	CHECK(ReadLines({"a b", "k v w"}, map) && map["a"] == "b" && map["k"] == "v w", "key, then the rest");
	CHECK(!ReadLines({"nospace"}, map), "a line without a value");
	const FxEventsConfig config = Config();
	CHECK(CheckFacts(Facts(), config).empty(), "good facts");
	FxFacts bad = Facts();
	bad.factions.pop_back();
	CHECK(!CheckFacts(bad, config).empty(), "a faction short");
	bad = Facts();
	bad.treeOfClass["x"] = "nuk_zz";
	CHECK(!CheckFacts(bad, config).empty(), "an unknown tree");
	bad = Facts();
	bad.effects.clear();
	CHECK(!CheckFacts(bad, config).empty(), "no names");
	FxEventsConfig other = Config();
	other.blast.cores.push_back({"huge", "x"});
	CHECK(!CheckFacts(Facts(), other).empty(), "a core of an unknown class");
	const FxModOptions mods = ReadFxModOptions("1", "design", "1");
	CHECK(mods.frontend && mods.designData && mods.critFxOff, "all set");
	const FxModOptions unset = ReadFxModOptions("", "parity", "0");
	CHECK(!unset.frontend && !unset.designData && !unset.critFxOff, "none set");
}

KT1_CASE("FXDEFS-HIT", "hitcore where another effect owns the flash; none where another draws the hit") {
	Fixture f;
	const auto hit = [&](const FxWeaponFacts& w, const FxModOptions& mods = {}) { return f.ids.Name(f.Weapon(w, mods).hit.effect); };
	const FxModOptions off = {false, false, true};
	CHECK(hit(Gun("shell", "m")) == "sp_hum_shell_m_hitcore", "the criteria flash owns every hit's flash");
	CHECK(hit(Gun("shell", "m"), off) == "sp_hum_shell_m_hitcore", "tank shell: the blast core owns it");
	CHECK(hit(Gun("shell", "s"), off) == "sp_hum_shell_s_hit", "small arms keep the flash");
	f.config.core.criteria_owns_hits = false;
	CHECK(hit(Gun("shell", "s")) == "sp_hum_shell_s_hit", "the config turns it off too");
	CHECK(hit(Gun("shell", "s"), {true, false, false}) == "sp_hum_shell_s_hitcore", "a front end's config does not change names");
	f.config.core.criteria_owns_hits = true;
	FxWeaponFacts death = Gun("shell", "m");
	death.name = "sp_death_unit";
	CHECK(hit(death) == "sp_hum_shell_m_hit", "a death weapon keeps its hit");
	CHECK(hit(Gun("shell", "m", {{"fx_hit_owner", "strategic"}})) == "-", "the strategic blast");
	CHECK(hit(Gun("shell", "m", {{"fx_pooled", "1"}})) == "-", "pooled");
	CHECK(hit(Gun("shell", "m", {{"fx_hit", "sp_nobody"}})) == "-", "an unknown name");
	CHECK(hit(Gun("shell", "l", {{"fx_hit", "sp_hum_shell_mortar_l_hit"}})) == "sp_hum_shell_mortar_l_hit", "no hitcore in the table");
}

KT1_CASE("FXDEFS-SWITCHES", "fx_hit_ball 0 gives the weapon its whole hit back; fx_hit_throw 1 turns the throw on; both change nothing else") {
	Fixture f;
	const auto hit = [&](const FxWeaponFacts& w) { return f.ids.Name(f.Weapon(w).hit.effect); };
	CHECK(hit(Gun("shell", "m", {{"fx_hit_ball", "0"}})) == "sp_hum_shell_m_hit", "nothing else owns the flash");
	CHECK(hit(Gun("shell", "m", {{"fx_hit_ball", "1"}})) == "sp_hum_shell_m_hitcore" && hit(Gun("shell", "m")) == "sp_hum_shell_m_hitcore", "on by default");
	CHECK(f.Weapon(Gun("shell", "m", {{"fx_hit_ball", "0"}})).blastClass == BlastClass::TankShell, "the blast stays");
	CHECK(!f.Weapon(Gun("shell", "m")).throws && !f.Weapon(Gun("shell", "m", {{"fx_hit_throw", "0"}})).throws, "upright by default");
	CHECK(f.Weapon(Gun("shell", "m", {{"fx_hit_throw", "1"}})).throws, "thrown");
}

KT1_CASE("FXDEFS-BLAST", "the size class, family, faction and core of a weapon's blast") {
	Fixture f;
	const auto cls = [&](const FxWeaponFacts& w) { return static_cast<int>(f.Weapon(w).blastClass); };
	const int small = 1, tank = 2, artillery = 3, building = 4, giant = 5;
	CHECK(cls(Gun("shell", "s")) == small && cls(Gun("shell", "m")) == tank && cls(Gun("shell", "l")) == artillery, "by tier");
	CHECK(cls(Gun("shell", "s", {{"arc", "high"}})) == artillery, "an arcing shell");
	CHECK(cls(Gun("rail", "xl")) == small && cls(Gun("plasma", "m")) == small, "sharp hits are small");
	CHECK(cls(Gun("rail", "xl", {{"fx_core", "artillery"}})) == artillery, "a variant's own core");
	CHECK(cls(Gun("bomb", "m")) == tank && cls(Gun("bomb", "xl", {{"fx_core", "small_arms"}})) == artillery, "a bomb by its area");
	CHECK(cls(Gun("depth", "m")) == 0 && cls(Gun("charged", "l")) == small, "no core, but charged keeps one");
	CHECK(f.Weapon(Gun("charged", "l")).blastClass != BlastClass::None, "charged");
	FxWeaponFacts bare;
	bare.name = "dev";
	CHECK(cls(bare) == 0, "no class, no blast");
	bare.name = "sp_death_structure";
	CHECK(cls(bare) == building, "a structure's death");
	bare.name = "spc_death_blast";
	CHECK(cls(bare) == giant && f.Weapon(bare).blastFamily == BlastFamily::Cannon && f.Weapon(bare).blastCore.effect == NO_EFFECT,
		"a death has no core");
	// PARITY: lua/defaultexplosions.lua:233-326: a death is its sets alone
	f.config.death.one_timeline = true;
	bool quiet = true;
	for (const char* name : {"sp_death_unit", "sp_death_structure", "spc_death_blast"}) {
		bare.name = name;
		quiet = quiet && cls(bare) == 0;
	}
	CHECK(quiet && cls(Gun("shell", "m")) == tank, "with one timeline the weapon a unit dies with draws nothing, a shot still does");
	f.config.death.one_timeline = false;
	const SynWeapon beam = f.Weapon(Gun("beam", "m", {{"fx_faction", "gry"}}));
	CHECK(beam.beamBlast && beam.blastFamily == BlastFamily::Beam && beam.faction == Faction::Grey, "beam, faction");
	CHECK(f.Weapon(Gun("odd", "m")).blastFamily == BlastFamily::None, "a family the list does not name");
	CHECK(f.Weapon(Gun("shell", "m")).blastCore.effect == NO_EFFECT, "the core without flash is not in the name table");
	const SynWeapon off = f.Weapon(Gun("shell", "m"), {false, false, true});
	CHECK(f.ids.Name(off.blastCore.effect) == "sp_blast_tank_shell", "the core with its flash");
	CHECK(f.Weapon(Gun("shell", "m"), {true, false, false}).blastClass == BlastClass::None, "a front end has no blasts");
	CHECK(f.Weapon(Gun("shell", "m", {{"fx_hit_owner", "strategic"}})).blastClass == BlastClass::None, "owned elsewhere");
}

KT1_CASE("FXDEFS-MARKS", "the look's decal and gated puff row, the later look of a class winning") {
	Fixture f;
	const SynWeapon w = f.Weapon(Gun("own", "m"));
	CHECK(w.decal && w.decalSize == 88.0f && w.decalLife == 120.0f && w.decalCut == 2000.0f, "decal");
	CHECK(w.gated.on && w.gated.gate == 0.25f, "row");
	CHECK(w.gated.radius == 3.0f * f.config.core.gate_radius_unit, "radius in elmos, of the later row");
	CHECK(f.ids.Name(w.gated.puff.effect) == "sp_hum_own_m_puff", "puff");
	CHECK(!f.Weapon(Gun("depth", "m")).gated.on, "no radius, no puff");
	CHECK(!f.Weapon(Gun("shell", "m")).decal && !f.Weapon(Gun("shell", "m")).gated.on, "other classes");
	CHECK(f.Weapon(Gun("own", "m", {{"fx_faction", "gry"}})).gated.puff.effect == NO_EFFECT, "an unknown puff");
}

KT1_RATE_CASE("FXDEFS-UNITHIT", "confirmations, the unit set, a beam's gap, depth, scorch, script and wreck push") {
	Fixture f;
	const SynWeapon w = f.Weapon(Gun("shell", "l", {{"fx_unit_hit", "1"}, {"fx_contact_every", "9"}}));
	CHECK(f.ids.Name(w.confirm[0].effect) == "sp_hum_shell_s_confirm" && f.ids.Name(w.confirm[3].effect) == "sp_hum_shell_xl_confirm",
		"a confirmation per tier");
	CHECK(w.unitHitTier == 2, "the unit set's tier");
	CHECK(w.contactSteps == (testCase.StepsPerSecond() == 30 ? 9 : 3), "9 frames of 30 Hz");
	const SynWeapon plain = f.Weapon(Gun("shell", "l", {{"fx_contact_every", "x"}}));
	CHECK(plain.unitHitTier == -1 && plain.contactSteps == 0 && plain.depthTier == 0 && !plain.depthLaunch, "none");
	CHECK(f.Weapon(Gun("shell", "l", {{"fx_pooled", "1"}})).confirm[2].effect == NO_EFFECT, "pooled: no confirmation");
	const FxModOptions design = {false, true, false};
	const SynWeapon depth = f.Weapon(Gun("depth", "xl"), design);
	CHECK(depth.depthTier == 4 && depth.depthLaunch, "depth");
	CHECK(f.Weapon(Gun("depth", "?"), design).depthTier == 1, "an unknown scale is the smallest");
	const SynWeapon own = f.Weapon(Gun("depth", "xl"));
	CHECK(own.depthTier == 0 && !own.depthLaunch, "with the original's data its own effects alone");   // PARITY:lua EffectTemplates.lua AQuasarAntiTorpedoHit
	FxWeaponFacts watched = Gun("shell", "s");
	watched.areaOfEffect = 2.0f;                                                 // PARITY:lua Projectile.lua:399: any damage radius marks
	CHECK(f.Weapon(watched).scorchWatched, "a small blast");
	watched.type = "BeamLaser";
	CHECK(!f.Weapon(watched).scorchWatched, "no beam");
	watched.type = "Cannon";
	watched.areaOfEffect = 0.0f;
	CHECK(!f.Weapon(watched).scorchWatched, "a direct hit has none");
	CHECK(f.Weapon(Gun("bmb_e", "l")).script == ScriptTree::NukDq && f.Weapon(Gun("stm_l", "l")).script == ScriptTree::StmDh, "trees");
	CHECK(f.Weapon(Gun("bmb_e", "l"), {false, true, false}).script == ScriptTree::None, "design data has no trees");
	FxWeaponFacts big = Gun("shell", "l");
	big.damage = f.config.wreck.tumble_min_damage;
	big.areaOfEffect = 2.0f * f.config.wreck.push_min_radius;
	const SynWeapon push = f.Weapon(big);
	CHECK(push.push.moves && push.push.tumbles && push.push.radius == f.config.wreck.push_min_radius, "the Lua's half radius");
}

KT1_RATE_CASE("FXDEFS-UNIT-SET", "a weapon's own set for a unit that is hit, else its class's") {
	Fixture f;
	for (const char* name : {"fxw_h001_hit", "fxw_h001_confirm", "fxw_h002_hit"}) f.facts.effects.push_back(name);
	const auto sets = [&](const FxWeaponFacts& w) {   // the own set, then the confirmation of each tier
		const SynWeapon made = f.Weapon(w);
		std::string names = f.ids.Name(made.unitSet.effect) + " ";
		for (const EffectRef& r : made.confirm) names += f.ids.Name(r.effect) + " ";
		return names;
	};
	const std::string own = "fxw_h001_confirm - - - - ";
	const std::string shared = "- sp_hum_shell_s_confirm sp_hum_shell_m_confirm sp_hum_shell_l_confirm sp_hum_shell_xl_confirm ";
	const std::string none = "- - - - - ";
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h001_hit"}, {"fx_unit_hit", "1"}})) == own, "its own, and no confirmation");
	CHECK(sets(Gun("odd", "l", {{"fx_hit", "fxw_h001_hit"}})) == own, "its own where the class has none");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h002_hit"}})) == shared, "its own hit without a unit set");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h002_hit"}, {"fx_hit_throw", "1"}, {"fx_unit_hit", "1"}})) == "fxw_h002_hit - - - - ",
		"a thrown hit without a unit set shows on units itself, in place of the class's");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h001_hit"}, {"fx_hit_throw", "1"}})) == own, "a thrown hit with a unit set keeps that set");
	CHECK(sets(Gun("shell", "l", {{"fx_hit_throw", "1"}})) == shared, "a thrown library hit keeps a set per tier");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h002_hit"}, {"fx_hit_throw", "1"}, {"fx_pooled", "1"}})) == none, "thrown and pooled: none");
	CHECK(sets(Gun("shell", "l")) == shared, "a library hit keeps a set per tier");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h009_hit"}})) == shared, "an unknown hit");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h001_confirm"}})) == shared, "a name that is no hit");
	CHECK(sets(Gun("odd", "l")) == none, "neither");
	CHECK(sets(Gun("shell", "l", {{"fx_hit", "fxw_h001_hit"}, {"fx_pooled", "1"}})) == none, "pooled: no confirmation");
	FxWeaponFacts beam = Gun("beam", "m", {{"fx_hit", "fxw_h001_hit"}});
	CHECK(f.Weapon(beam).unitSetSteps == 0, "a shell shows every strike");
	beam.type = "BeamLaser";
	CHECK(f.Weapon(beam).unitSetSteps == Rate::Steps(f.config.core.confirm_gap_s), "a beam without a contact gap has the confirmation's");
	beam.params["fx_contact_every"] = "3";
	CHECK(f.Weapon(beam).unitSetSteps == 0 && f.Weapon(beam).contactSteps > 0, "a beam with a contact gap keeps that one");
}

KT1_RATE_CASE("FXDEFS-SHIELD-SET", "a weapon's own set for a shield it strikes is its hit's name with _shield, where that is listed") {
	Fixture f;
	for (const char* name : {"fxw_h001_hit", "fxw_h001_shield", "fxw_h002_hit"}) f.facts.effects.push_back(name);
	const auto set = [&](const char* hit) { return f.ids.Name(f.Weapon(Gun("shell", "l", {{"fx_hit", hit}})).shieldSet.effect); };
	CHECK(set("fxw_h001_hit") == "fxw_h001_shield", "its own");
	CHECK(set("fxw_h002_hit") == "-" && set("fxw_h009_hit") == "-" && set("fxw_h001_shield") == "-", "none");
}

KT1_CASE("FXDEFS-UNITS", "death class, build slot, giant, structure and footprint of a unit") {
	Fixture f;
	FxUnitFacts u;
	u.name = "t1_tank";
	u.canMove = true;
	u.speed = 60.0f;
	u.radius = 20.0f;
	u.minWaterDepth = -1000.0f;
	CHECK(f.Unit(u).deathKind == DeathKind::Mobile && !f.Unit(u).structure && f.Unit(u).footprintRadius == 2.5f, "mobile");
	u.minWaterDepth = 5.0f;
	CHECK(f.Unit(u).deathKind == DeathKind::Sea, "sea");
	u.waterline = 3.0f;
	CHECK(f.Unit(u).deathKind == DeathKind::Sub, "sub");
	u.params["command_unit"] = "1";
	CHECK(f.Unit(u).deathKind == DeathKind::Command, "command before water");
	u.immobile = true;
	CHECK(f.Unit(u).deathKind == DeathKind::Structure, "immobile before command");
	u.canFly = true;
	u.speed = 0.0f;
	CHECK(f.Unit(u).deathKind == DeathKind::Air && !f.Unit(u).structure, "air first");
	u.canFly = false;
	CHECK(f.Unit(u).structure, "no speed, no flight");
	FxUnitFacts clip = u, wall = u;
	clip.params["death_anim_s"] = "1.5";
	wall.params["wreck_smoke"] = "0";
	CHECK(f.Unit(u).wreckSmokes && !f.Unit(clip).wreckSmokes && !f.Unit(wall).wreckSmokes, "no smoke after a death animation");
	CHECK(f.Unit(clip).deathAnimS == 1.5f && f.Unit(u).deathAnimS == 0.0f, "the length of the death animation");
	FxUnitFacts tank = u, deputy = u;
	tank.speed = deputy.speed = 1.0f;
	tank.params["eco_code"] = "T1-LAND-TANK-Z";
	deputy.params["eco_code"] = "T3-LAND-DEPUTY-Z";
	CHECK(f.Unit(u).SiteGrows() && !f.Unit(tank).SiteGrows() && f.Unit(deputy).SiteGrows(), "whose site glow grows");
	u.params["eco_tier"] = "4";
	CHECK(f.Unit(u).giant && !f.Unit(u, {true, false, false}).giant, "giant, but not in a front end");
	const auto slot = [&](const std::string& name, const FxTextMap& params) {
		FxUnitFacts b;
		b.name = name;
		b.params = params;
		return static_cast<int>(f.Unit(b).buildSlot);
	};
	CHECK(slot("t1_a", {{"eco_code", "T1-LAND-TANK-X"}}) == 2, "the code's last part");
	CHECK(slot("hum_cmd", {}) == 1 && slot("ara_cmd", {}) == 2, "the name's prefix");
	CHECK(slot("HUM-Z", {{"eco_code", "HUM-Z"}}) == 4, "a def named by its code: the build sets' own rule");
	CHECK(slot("hum_x", {{"test_only", "1"}}) == 0 && slot("hum_x", {{"test_only", "1"}, {"eco_code", "T-Y"}}) == 3, "test units");
	CHECK(slot("marker", {{"eco_code", "T1-Q"}}) == 0 && slot("t1_a", {{"eco_code", "T1-x"}}) == 0, "no slot letter");
	f.facts.codeLetters.clear();
	f.facts.namePrefixes.clear();
	CHECK(slot("hum_cmd", {}) == 0 && slot("t1_a", {{"eco_code", "T1-A"}}) == 1, "a player build has no lists");
	const FxDefsPlan plan(f.config, f.facts, {}, f.ids.Ref());
	CHECK(plan.Feature({{"pm_unit_wreck", "1"}}).unitWreck && !plan.Feature({}).unitWreck, "unit wreck");
}

KT1_RATE_CASE("FXDEFS-SETS", "death sets by plan index, build slot effects and periods, wreck values and the giant core") {
	Fixture f;
	const FxDefsPlan plan(f.config, f.facts, {}, f.ids.Ref());
	FxDefs defs;
	defs.buildSlots[1].period = 99;
	CHECK(plan.Sets(defs), "every row known");
	CHECK(defs.deathSets.size() == defs.death.sets.size() && defs.death.sets.size() == 4, "one per set");
	for (size_t i = 0; i < defs.death.sets.size(); ++i) {
		const bool known = defs.death.sets[i] != "S9";
		CHECK(f.ids.Name(defs.deathSets[i].effect) == (known ? "fxs_dth_" + defs.death.sets[i] : std::string("-")), "prefix + set");
	}
	const int sps = testCase.StepsPerSecond();
	const BuildSlot& two = defs.buildSlots[2];
	CHECK(two.effects.size() == 2 && two.effects[1].effect == two.effects[0].effect && two.pool, "an unknown name is left out");
	CHECK(two.period == sps / 5 && defs.buildSlots[3].period == 2 * sps / 5, "periods in steps");
	CHECK(defs.buildSlots[1].effects.empty() && defs.buildSlots[1].period == 0 && !defs.buildSlots[3].pool, "no row, nothing");
	CHECK(f.ids.Name(defs.giantCore.effect) == "sp_blast_experimental_death", "giant core");
	CHECK(defs.wreck.thudGap == Rate::Steps(f.config.wreck.thud_gap_s), "wreck values");
}
