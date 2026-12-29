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

// DESIGN: only the final KT1 gates have these pads. The design placeholders share their eco codes.
bool HasMusterPad(std::string_view code, std::string_view model) {
	return (code == "T3-GATE-A" && model == "t3_gate_a") || (code == "T3-GATE-X" && model == "t3_gate_x")
		|| (code == "T3-GATE-Y" && model == "t3_gate_y") || (code == "T3-GATE-Z" && model == "t3_gate_z");
}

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
	Flag(flags, WeaponFlag::BallOff, Value(p, "fx_hit_ball") == "0");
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

AmbientKind AmbientKindOf(std::string_view ecoCode, bool jams, bool stealthField) {
	if (jams) return AmbientKind::Jammer;
	if (stealthField) return AmbientKind::Stealth;
	// "^T%d+%-(%u+)"
	if (ecoCode.empty() || ecoCode[0] != 'T') return AmbientKind::None;
	size_t at = 1;
	while (at < ecoCode.size() && Digit(ecoCode[at])) ++at;
	if (at == 1 || at >= ecoCode.size() || ecoCode[at] != '-') return AmbientKind::None;
	size_t end = ++at;
	while (end < ecoCode.size() && std::isupper(static_cast<unsigned char>(ecoCode[end])) != 0) ++end;
	const std::string_view cls = ecoCode.substr(at, end - at);
	if (cls == "PGEN" || cls == "HYDRO") return AmbientKind::Power;
	if (cls == "RADAR" || cls == "OMNI") return AmbientKind::Radar;
	return cls == "MEX" ? AmbientKind::Extract : AmbientKind::None;
}

uint8_t AmbientTierOf(std::string_view ecoCode) {
	constexpr uint8_t HYDRO = 4, TOP = 3;
	const AmbientKind kind = AmbientKindOf(ecoCode, false);
	if (kind != AmbientKind::Power && kind != AmbientKind::Extract) return 0;
	if (ecoCode.find("-HYDRO") != std::string_view::npos) return HYDRO;
	return static_cast<uint8_t>(std::clamp(ecoCode[1] - '0', 1, static_cast<int>(TOP)));
}

void ReadMoveDesc(std::string_view desc, UnitDefFx& out) {
	bool found = false;
	const auto loco = DescValue(desc, "a_loco", found);
	out.loco = LocomotionOf(loco);
	Flag(out.flags, UnitDefFlag::SurfaceHull, loco == "wake");
	out.legs = Byte(DescNumber(desc, "a_legs", DescNumber(desc, "legs", 0.0f)));
	out.descW = DescNumber(desc, "w", 0.0f);
	out.descL = DescNumber(desc, "l", 0.0f);
	out.descVmax = DescNumber(desc, "vmax", 0.0f);
	out.descGait = DescNumber(desc, "gait", 1.0f);
	out.descStride = DescNumber(desc, "stride", 0.0f);
	out.parts = Byte(NumberOr(Match(desc, "nparts=", Digit), 0.0f));
	Flag(out.flags, UnitDefFlag::TreadMarks, ListHas(DescValue(desc, "a_trail", found), "tread_marks"));
	Flag(out.flags, UnitDefFlag::Contrail, ListHas(DescValue(desc, "a_trail", found), "contrail"));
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
	need.contrail = (def.flags & UnitDefFlag::CanFly) != 0;
	need.submarine = (def.flags & UnitDefFlag::Submarine) != 0;
	if (def.ambient == AmbientKind::Jammer || def.ambient == AmbientKind::Stealth || def.ambient == AmbientKind::Radar)
		need.field = def.ambient;
	need.extractor = def.ambient == AmbientKind::Extract;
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
	out.hitShakeReachMu = NumberOr(Value(p, "kt1_hit_shake_reach"), 0.0f);
	out.hitShakeMax = NumberOr(Value(p, "kt1_hit_shake_max"), 0.0f);
	out.hitShakeMin = NumberOr(Value(p, "kt1_hit_shake_min"), 0.0f);
	out.hitShakeTimeS = NumberOr(Value(p, "kt1_hit_shake_time"), 0.0f);
	out.fireShakeReachMu = NumberOr(Value(p, "kt1_fire_shake_reach"), 0.0f);
	out.fireShakeMax = NumberOr(Value(p, "kt1_fire_shake_max"), 0.0f);
	out.fireShakeMin = NumberOr(Value(p, "kt1_fire_shake_min"), 0.0f);
	out.fireShakeTimeS = NumberOr(Value(p, "kt1_fire_shake_time"), 0.0f);
	out.width = std::max(0.0f, Number(Find(p, "fx_width")).value_or(0.0f));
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
	Flag(out.flags, UnitDefFlag::CanCloak, unit.canCloak || byDef || Value(p, "int_cloak_param") == "1"
		|| Value(p, "kt1_stillhide_on") == "1");
	Flag(out.flags, UnitDefFlag::CloakByDef, byDef);
	Flag(out.flags, UnitDefFlag::Submarine, Value(p, "supcom_submarine") == "1");
	// M001: the tier-one frigate art family and one verified Human destroyer. Exclude shared placeholders.
	constexpr std::string_view FRIGATE = "t1_nav_frig_";
	const auto model = Value(p, "art_model");
	const bool frigate = model.size() == FRIGATE.size() + 1 && model.starts_with(FRIGATE);
	if (frigate || model == "t2_nav_dest_a") {
		const auto desc = Value(p, "pm_desc");
		bool found = false;
		Flag(out.flags, frigate ? UnitDefFlag::FrigateCrest : UnitDefFlag::DestroyerCrest,
			DescValue(desc, "a_loco", found) == "wake"
			&& DescValue(desc, "a_class", found) == "light_ship");
	}
	Flag(out.flags, UnitDefFlag::SiteGrows, synced.SiteGrows());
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
	const bool stealthField = Number(Find(p, "int_stealth_radar")).value_or(0.0f) > 0.0f || Number(Find(p, "int_stealth_sonar")).value_or(0.0f) > 0.0f;   // INT-002 field radius (map units); self stealth has none
	out.ambient = AmbientKindOf(Value(p, "eco_code"), Find(p, "spc_jam_radius") != nullptr && Find(p, "spc_jam_enhancement") == nullptr, stealthField);
	out.ambientTier = AmbientTierOf(Value(p, "eco_code"));
	if (out.ambient == AmbientKind::None && code != nullptr && HasMusterPad(*code, Value(p, "art_model")))
		out.ambient = AmbientKind::MusterGate;
	out.buildSlot = synced.buildSlot;
	ReadMoveDesc(Value(p, "pm_desc"), out);
	out.footShakeReachMu = NumberOr(Value(p, "kt1_footfall_shake_reach"), 0.0f);
	out.footShakeMax = NumberOr(Value(p, "kt1_footfall_shake_max"), 0.0f);
	out.footShakeTimeS = NumberOr(Value(p, "kt1_footfall_shake_time"), 0.0f);
	out.footShakeMin = NumberOr(Value(p, "kt1_footfall_shake_min"), 0.0f);
	static const char* const deathKeys[3][5] = {
		{"kt1_death_shake_1_reach", "kt1_death_shake_1_max", "kt1_death_shake_1_min", "kt1_death_shake_1_time", "kt1_death_shake_1_delay"},
		{"kt1_death_shake_2_reach", "kt1_death_shake_2_max", "kt1_death_shake_2_min", "kt1_death_shake_2_time", "kt1_death_shake_2_delay"},
		{"kt1_death_shake_3_reach", "kt1_death_shake_3_max", "kt1_death_shake_3_min", "kt1_death_shake_3_time", "kt1_death_shake_3_delay"}};
	for (int i = 0; i < 3; i++) {
		out.deathShake[i].reachMu = NumberOr(Value(p, deathKeys[i][0]), 0.0f);
		out.deathShake[i].max = NumberOr(Value(p, deathKeys[i][1]), 0.0f);
		out.deathShake[i].min = NumberOr(Value(p, deathKeys[i][2]), 0.0f);
		out.deathShake[i].timeS = NumberOr(Value(p, deathKeys[i][3]), 0.0f);
		out.deathShake[i].delayS = NumberOr(Value(p, deathKeys[i][4]), 0.0f);
	}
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
