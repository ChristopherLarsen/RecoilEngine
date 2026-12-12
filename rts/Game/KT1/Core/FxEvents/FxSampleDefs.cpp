/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the draw side's def rows (FxSamplePlan.h, and FxDefsPlan.h SampleWeapon, SampleUnit, SampleFeature).
// Each field is the start-up read of the Lua draw file that used it: LuaUI/fx/muzzle.lua, gfx_unit_fx.lua with
// gamedata/fx_unit_fx.lua, gfx_build_fx.lua, track_classes.lua T.Parse, fx_cloak.lua and gfx_criteria_fx.lua.
// No engine include.

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <algorithm>
#include <array>
#include <cctype>

#include "Game/KT1/Core/FxEvents/FxDefsText.h"

namespace KT1::Core::Fx {

namespace {

using DefsText::Find;
using DefsText::IndexOf;
using DefsText::Number;
using DefsText::TierOf;
using DefsText::Value;

constexpr float PART_LIMIT = 255.0f;          // DESIGN: legs and parts are one byte

// engine weaponType strings in the order of WeaponType, from Cannon
constexpr std::array<std::string_view, 13> TYPE_NAMES = {"Cannon", "EmgCannon", "LaserCannon", "BeamLaser",
	"LightningCannon", "MissileLauncher", "StarburstLauncher", "Flame", "DGun", "AircraftBomb", "TorpedoLauncher", "Shield",
	"Melee"};   // DESIGN: one per WeaponType

struct FactionLetter { char letter; Faction faction; };
// DESIGN: gamedata/fx_factions.lua F.factions[].letters
constexpr std::array<FactionLetter, 6> LETTERS = {{{'A', Faction::Human}, {'B', Faction::Human}, {'C', Faction::Human},
	{'X', Faction::Arachnid}, {'Y', Faction::Grey}, {'Z', Faction::Hadean}}};

struct FactionPrefix { std::string_view prefix; Faction faction; };
// DESIGN: gamedata/fx_unit_fx.lua NAME_FACTION
constexpr std::array<FactionPrefix, 6> PREFIXES = {{{"hum", Faction::Human}, {"arachnid", Faction::Arachnid},
	{"gry", Faction::Grey}, {"grey", Faction::Grey}, {"had", Faction::Hadean}, {"hadean", Faction::Hadean}}};

// DESIGN: gamedata/fx_criteria.lua C.ANIMATED: death classes with the model's own animation
constexpr std::array<std::string_view, 6> ANIMATED = {"topple", "collapse", "sink", "crash", "fold", "slump"};

bool Letter(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool Digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
bool Space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool KeyChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
bool NumberChar(char c) { return Digit(c) || c == '.'; }

// the text cut to a NAME_LEN field
void CopyName(char (&out)[NAME_LEN], std::string_view text) {
	const size_t n = std::min(text.size(), static_cast<size_t>(NAME_LEN - 1));
	std::copy_n(text.begin(), n, out);
	std::fill(out + n, out + NAME_LEN, '\0');
}

float NumberOr(std::string_view text, float fallback) {
	const std::string copy(text);
	return Number(&copy).value_or(fallback);
}

uint8_t Byte(float value) { return static_cast<uint8_t>(std::clamp(value, 0.0f, PART_LIMIT)); }

// the next run of digits and points at or after `at`; empty: none
std::string_view NumberRun(std::string_view text, size_t at) {
	while (at < text.size() && !NumberChar(text[at])) ++at;
	size_t end = at;
	while (end < text.size() && NumberChar(text[end])) ++end;
	return text.substr(std::min(at, text.size()), end - std::min(at, text.size()));
}

// gfx_criteria_fx: desc:match("<key>=(%a+)" or "(%d+)"): the first place the key is followed by such a run
template<class Take> std::string_view Match(std::string_view desc, std::string_view key, Take take) {
	for (size_t at = desc.find(key); at != std::string_view::npos; at = desc.find(key, at + 1)) {
		const size_t from = at + key.size();
		size_t end = from;
		while (end < desc.size() && take(desc[end])) ++end;
		if (end > from) return desc.substr(from, end - from);
	}
	return {};
}

// track_classes.lua T.Parse: the last "key=value" of a key counts
std::string_view DescValue(std::string_view desc, std::string_view key, bool& found) {
	std::string_view value;
	found = false;
	while (!desc.empty()) {
		const size_t end = std::min(desc.find(';'), desc.size());
		const std::string_view item = desc.substr(0, end);
		desc.remove_prefix(std::min(end + 1, desc.size()));
		const size_t equals = item.find('=');
		if (equals == std::string_view::npos) continue;
		size_t start = equals;
		while (start > 0 && KeyChar(item[start - 1])) --start;
		if (item.substr(start, equals - start) != key) continue;
		value = item.substr(equals + 1);
		found = true;
	}
	return value;
}

float DescNumber(std::string_view desc, std::string_view key, float fallback) {
	bool found = false;
	const std::string_view value = DescValue(desc, key, found);
	return found ? NumberOr(value, fallback) : fallback;
}

bool ListHas(std::string_view list, std::string_view item) {
	while (!list.empty()) {
		const size_t end = std::min(list.find('|'), list.size());
		if (list.substr(0, end) == item) return true;
		list.remove_prefix(std::min(end + 1, list.size()));
	}
	return false;
}

Locomotion LocomotionOf(std::string_view name) {
	if (name == "treads") return Locomotion::Treads;
	if (name == "wheels") return Locomotion::Wheels;
	if (name == "legs") return Locomotion::Legs;
	if (name == "hover") return Locomotion::Hover;
	if (name == "rotor") return Locomotion::Rotor;
	return Locomotion::Fixed;
}

void Flag(uint32_t& flags, uint32_t bit, bool on) {
	if (on) flags |= bit;
}

// a beam lane's near value where the def carries <= 0 (unset) or exactly an old default `original` (a blueprint
// default, or the engine tag default once WeaponDef has filled it: either way indistinguishable from unset);
// an authored value passes through
float BeamFallback(float value, float original, float fallback) {
	return value <= 0.0f || value == original ? fallback : value;
}
// thickness has two old defaults to recognise: the blueprint's 1 and the engine tag's 2 (WeaponDef.cpp thickness)
float BeamThickness(float value) {
	return value <= 0.0f || value == 1.0f || value == 2.0f ? 1.05f : value;
}
float BeamCoreThickness(float value) {   // the 0.25 engine default nudged, then clamped to [0, 1]
	return value <= 0.0f || value == 0.25f ? 0.26f : std::clamp(value, 0.0f, 1.0f);
}
float BeamLodCutoff(float value) {       // <= 0 stays 0 (no cull); the old defaults nudged to near values
	if (value <= 0.0f) return 0.0f;
	if (value == 200.0f) return 210.0f;   // the blueprint default
	if (value == 150.0f) return 160.0f;   // the create-params path's
	if (value == 1000.0f) return 210.0f;  // the engine lodDistance tag default (FxDefsBuild sources lodCutoff from it)
	return value;
}
bool SameColour(const float (&rgb)[3], float r, float g, float b) {
	return rgb[0] == r && rgb[1] == g && rgb[2] == b;
}
bool ColourUnset(const float (&rgb)[3], float r, float g, float b) {   // all zero, or exactly the engine default
	return SameColour(rgb, 0.0f, 0.0f, 0.0f) || SameColour(rgb, r, g, b);
}

uint32_t WeaponFlags(const FxWeaponFacts& weapon, bool death) {
	const FxTextMap& p = weapon.params;
	const std::string_view cls = Value(p, "fx_class"), scale = Value(p, "fx_scale");
	const bool heavy = scale == "l" || scale == "xl";
	uint32_t flags = 0;
	Flag(flags, WeaponFlag::Pooled, Value(p, "fx_pooled") == "1");
	Flag(flags, WeaponFlag::Charged, Number(Find(p, "shot_cost_energy")).value_or(0.0f) > 0.0f);
	Flag(flags, WeaponFlag::XlBeam, cls == "beam" && (scale == "xl" || Value(p, "fx_variant") == "orbital"));
	Flag(flags, WeaponFlag::Depth, cls == "depth");
	Flag(flags, WeaponFlag::DeathWeapon, death);
	Flag(flags, WeaponFlag::OwnedElsewhere, Value(p, "fx_hit_owner") == "strategic");
	Flag(flags, WeaponFlag::Gauss, cls == "rail" && heavy && weapon.name.find("_nav_") != std::string::npos);
	Flag(flags, WeaponFlag::MuzzleOff, Value(p, "fx_muzzle") == "0");
	Flag(flags, WeaponFlag::Bomb, cls == "bomb");
	return flags;
}

} // namespace

WeaponType WeaponTypeOf(std::string_view name) {
	for (size_t i = 0; i < TYPE_NAMES.size(); ++i)
		if (TYPE_NAMES[i] == name) return static_cast<WeaponType>(i + 1);
	return WeaponType::Other;
}

bool ReadMuzzleColour(std::string_view text, float (&rgb)[3]) {
	for (std::string_view first = NumberRun(text, 0); !first.empty();
			first = NumberRun(text, static_cast<size_t>(first.data() - text.data()) + first.size())) {
		std::array<std::string_view, 3> runs = {first};
		size_t found = 1;
		while (found < runs.size()) {
			const std::string_view last = runs[found - 1];
			size_t at = static_cast<size_t>(last.data() - text.data()) + last.size();
			const size_t gap = at;
			while (at < text.size() && Space(text[at])) ++at;
			if (at == gap || at >= text.size() || !NumberChar(text[at])) break;
			runs[found++] = NumberRun(text, at);
		}
		if (found < runs.size()) continue;
		float out[3] = {};
		for (size_t i = 0; i < runs.size(); ++i) {
			const std::string copy(runs[i]);
			const std::optional<float> value = Number(&copy);
			if (!value) return false;
			out[i] = *value;
		}
		std::copy_n(out, runs.size(), rgb);
		return true;
	}
	return false;
}

Faction UnitFactionOf(std::string_view ecoCode, bool hasEcoCode, std::string_view name) {
	// "%-(%u)$": the code ends in a dash and one capital
	constexpr size_t TAIL = 2;   // DESIGN: the dash and the letter
	if (hasEcoCode && ecoCode.size() >= TAIL && ecoCode[ecoCode.size() - TAIL] == '-' &&
			std::isupper(static_cast<unsigned char>(ecoCode.back())) != 0) {
		for (const FactionLetter& row : LETTERS)
			if (row.letter == ecoCode.back()) return row.faction;
		return Faction::Human;
	}
	size_t n = 0;
	while (n < name.size() && Letter(name[n])) ++n;
	if (n == 0 || n >= name.size() || name[n] != '_') return Faction::Human;
	for (const FactionPrefix& row : PREFIXES)
		if (row.prefix == name.substr(0, n)) return row.faction;
	return Faction::Human;
}

AmbientKind AmbientKindOf(std::string_view ecoCode, bool jams) {
	if (jams) return AmbientKind::Jammer;
	// "^T%d+%-(%u+)"
	if (ecoCode.empty() || ecoCode[0] != 'T') return AmbientKind::None;
	size_t at = 1;
	while (at < ecoCode.size() && Digit(ecoCode[at])) ++at;
	if (at == 1 || at >= ecoCode.size() || ecoCode[at] != '-') return AmbientKind::None;
	size_t end = ++at;
	while (end < ecoCode.size() && std::isupper(static_cast<unsigned char>(ecoCode[end])) != 0) ++end;
	const std::string_view cls = ecoCode.substr(at, end - at);
	if (cls == "PGEN" || cls == "HYDRO") return AmbientKind::Power;
	return cls == "MEX" ? AmbientKind::Extract : AmbientKind::None;
}

void ReadMoveDesc(std::string_view desc, UnitDefFx& out) {
	bool found = false;
	out.loco = LocomotionOf(DescValue(desc, "a_loco", found));
	out.legs = Byte(DescNumber(desc, "a_legs", DescNumber(desc, "legs", 0.0f)));
	out.descW = DescNumber(desc, "w", 0.0f);
	out.descL = DescNumber(desc, "l", 0.0f);
	out.descVmax = DescNumber(desc, "vmax", 0.0f);
	out.descGait = DescNumber(desc, "gait", 1.0f);
	out.descStride = DescNumber(desc, "stride", 0.0f);
	out.parts = Byte(NumberOr(Match(desc, "nparts=", Digit), 0.0f));
	Flag(out.flags, UnitDefFlag::TreadMarks, ListHas(DescValue(desc, "a_trail", found), "tread_marks"));
	const std::string_view death = Match(desc, "a_dclass=", Letter);
	Flag(out.flags, UnitDefFlag::AnimatedDeath, std::find(ANIMATED.begin(), ANIMATED.end(), death) != ANIMATED.end());
}

uint8_t TreePointsOf(std::string_view propClass) {
	if (propClass == "knockable_single") return 1;
	return propClass == "knockable_cluster" ? 3 : 0;   // REQ: FxSamples.h FeatureDefFx treePoints (U.TreePoints)
}

bool FeatureSampled(const FeatureDefFx& def) {
	return def.treePoints > 0 || (def.flags & FeatureDefFlag::UnitWreck) != 0;
}

UnitNeed NeedOf(const UnitDefFx& def) {
	UnitNeed need;
	need.buildDistance = def.buildDistance;
	if (def.loco == Locomotion::Legs) need.legs = static_cast<uint8_t>(std::min<int32_t>(def.legs, TRACK_FEET));
	need.builder = (def.flags & UnitDefFlag::Builder) != 0;
	need.mayCloak = (def.flags & UnitDefFlag::CanCloak) != 0;
	return need;
}

// `look` stays NO_KEY: no data names the shot recipes' rows yet (docs/engine/rules/fxevents.md)
WeaponFx FxDefsPlan::SampleWeapon(const FxWeaponFacts& weapon) const {
	const FxTextMap& p = weapon.params;
	WeaponFx out;
	CopyName(out.fxClass, Value(p, "fx_class"));
	CopyName(out.fxVariant, Value(p, "fx_variant"));
	out.type = WeaponTypeOf(weapon.type);
	out.faction = static_cast<Faction>(std::max(0, IndexOf(facts.factions, Value(p, "fx_faction", "hum"))));
	out.tier = static_cast<Tier>(TierOf(Value(p, "fx_scale", "s")));
	const BlastPick pick = PickBlast(weapon);
	if (!pick.cls.empty()) {
		out.blastClass = static_cast<BlastClass>(IndexOf(facts.blastClasses, pick.cls) + 1);     // unknown: None
		out.blastFamily = static_cast<BlastFamily>(IndexOf(facts.blastFamilies, pick.family) + 1);
	}
	out.flags = WeaponFlags(weapon, Find(facts.deathOfWeapon, weapon.name) != nullptr);
	out.damage = weapon.damage;
	// one engine value: the def's areaOfEffect feeds it, and the Lua reads only damageAreaOfEffect
	out.damageAreaOfEffect = out.areaOfEffect = weapon.areaOfEffect;
	if (const std::string* colour = Find(p, "fx_muzzle_color"))
		Flag(out.flags, WeaponFlag::MuzzleColour, ReadMuzzleColour(*colour, out.muzzleRgb));
	std::copy_n(weapon.rgb, 3, out.beamRgb);   // DESIGN: red, green, blue
	out.flags |= WeaponFlag::BeamColour;       // every engine weapon has a visual colour
	if (out.type == WeaponType::BeamLaser) {
		Flag(out.flags, WeaponFlag::BeamFx, true);
		out.beamThickness = BeamThickness(weapon.thickness);
		out.beamCoreThickness = BeamCoreThickness(weapon.coreThickness);
		out.beamFlareSize = BeamFallback(weapon.flareSize, 15.0f, 15.5f);
		out.beamTileLength = BeamFallback(weapon.tileLength, 200.0f, 210.0f);
		out.beamScrollSpeed = BeamFallback(weapon.scrollSpeed, 5.0f, 5.25f);
		out.beamPulseSpeed = BeamFallback(weapon.pulseSpeed, 1.0f, 1.05f);
		out.beamDecay = BeamFallback(weapon.beamDecay, 1.0f, 0.98f);
		out.beamLodCutoff = BeamLodCutoff(weapon.lodCutoff);
		out.beamUShift = weapon.uShift == 0.0f ? 0.02f : weapon.uShift;
		out.beamVShift = weapon.vShift == 0.0f ? 0.02f : weapon.vShift;
		out.beamRepeatRate = std::max(weapon.repeatRate, 0.0f);   // 0 is the single-stretch sentinel, kept exact
		out.beamFallbackLength = BeamFallback(weapon.fallbackLength, 10.0f, 10.5f);
		out.beamLifetimeTicks = BeamFallback(weapon.lifetimeTicks, 1.0f, 1.05f);
		if (ColourUnset(weapon.rgb, 1.0f, 0.5f, 0.0f)) {
			out.beamRgb[0] = 1.0f;
			out.beamRgb[1] = 0.52f;
			out.beamRgb[2] = 0.0f;
		}
		if (ColourUnset(weapon.rgb2, 1.0f, 1.0f, 1.0f)) {
			out.beamRgb2[0] = 1.0f;
			out.beamRgb2[1] = 1.0f;
			out.beamRgb2[2] = 0.98f;
		} else {
			std::copy_n(weapon.rgb2, 3, out.beamRgb2);
		}
		out.beamLargeBeam = weapon.largeBeam;
		CopyName(out.beamTex, weapon.tex1);
	}
	return out;
}

UnitDefFx FxDefsPlan::SampleUnit(const FxUnitFacts& unit) const {
	const FxTextMap& p = unit.params;
	const SynUnitDef synced = Unit(unit);
	UnitDefFx out;
	CopyName(out.name, unit.name);
	Flag(out.flags, UnitDefFlag::Building, unit.building);
	Flag(out.flags, UnitDefFlag::Immobile, unit.immobile);
	Flag(out.flags, UnitDefFlag::CanFly, unit.canFly);
	Flag(out.flags, UnitDefFlag::CanMove, unit.canMove);
	Flag(out.flags, UnitDefFlag::Command, Value(p, "command_unit") == "1");
	Flag(out.flags, UnitDefFlag::Builder, unit.builds);
	const bool byDef = Value(p, "int_cloak") == "1";
	Flag(out.flags, UnitDefFlag::CanCloak, unit.canCloak || byDef || Value(p, "int_cloak_param") == "1");
	Flag(out.flags, UnitDefFlag::CloakByDef, byDef);
	Flag(out.flags, UnitDefFlag::Giant, Value(p, "eco_tier") == config.blast.giant_tier);
	out.radius = unit.radius;
	out.height = unit.height;
	out.speed = unit.speed;
	out.buildDistance = unit.buildDistance;
	out.xsize = static_cast<int16_t>(unit.xsize);
	out.zsize = static_cast<int16_t>(unit.zsize);
	const std::string* code = Find(p, "eco_code");
	out.faction = UnitFactionOf(code != nullptr ? std::string_view(*code) : std::string_view(), code != nullptr, unit.name);
	out.deathKind = synced.deathKind;
	out.ambient = AmbientKindOf(Value(p, "eco_code"), Find(p, "spc_jam_radius") != nullptr);
	out.buildSlot = synced.buildSlot;
	ReadMoveDesc(Value(p, "pm_desc"), out);
	return out;
}

FeatureDefFx FxDefsPlan::SampleFeature(const FxTextMap& params, float radius, float height) const {
	FeatureDefFx out;
	Flag(out.flags, FeatureDefFlag::UnitWreck, Feature(params).unitWreck);
	out.radius = radius;
	out.height = height;
	out.treePoints = TreePointsOf(Value(params, "prop_class"));
	return out;
}

} // namespace KT1::Core::Fx
