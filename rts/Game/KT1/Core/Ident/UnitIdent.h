/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What a unit is: race, tier, domain and role, as the game's unit table gives them (customParams unit_race, unit_tier, unit_domain,
// unit_role, unit_variant; docs/reference/unit-classes.md in the game repository). Read once when the definitions load
// (UnitDef::ident, HudKit::Def::ident). A unit's name or code is an identity and nothing else: never take it apart.

#ifndef KT1_CORE_UNIT_IDENT_H
#define KT1_CORE_UNIT_IDENT_H

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::Ident {

// None: shared by every race (drones, markers), or a test unit
enum class Race : uint8_t { None, Human, Arachnid, Grey, Hadean, Unknown };
inline constexpr std::array<std::string_view, 5> RACES{"none", "human", "arachnid", "grey", "hadean"};

enum class Domain : uint8_t { None, Land, Air, Naval, Building, Unknown };
inline constexpr std::array<std::string_view, 5> DOMAINS{"", "land", "air", "naval", "building"};

// None: no unit of the table (a test unit, a marker of a test). Unknown: a text that is not in ROLES
enum class Role : uint8_t {
	None,
	// units
	AntiAir, Amphibious, Artillery, Assault, Bot, Commander, Deputy, Emp, Engineer, CombatEngineer, Ferry, Giant, Remnant, Hover, Jammer,
	Missile, Sapper, Scout, Shield, Tank, Vision, Blip, Bomber, Drone, Drop, Fighter, FighterBomber, Gunship, Orbital, Pod, Torpedo,
	Transport, Battleship, Carrier, Cruiser, Destroyer, Escort, Frigate, MissileSub, Sonar, Submarine,
	// a deputy with a loadout of the gate
	DeputyAntiAir, DeputyAssault, DeputyCloak, DeputyCombat, DeputyEconomy, DeputyElite, DeputyEngineer, DeputyJammer, DeputyMissile,
	DeputyPod, DeputyRepair, DeputyShield, DeputyStealth,
	// buildings; some roles above also have one (anti-air, artillery, shield, sonar, torpedo, jammer)
	AirPad, AnnexAir, AnnexLand, AnnexNaval, EggAntiAir, EggArtillery, EggAssault, EggEngineer, EngineeringStation, FactoryAir, FactoryLand,
	FactoryNaval, Gantry, Gate, Hydro, Extractor, Fabricator, MassStorage, Omni, Optics, PointDefence, Generator, EnergyStorage, Radar,
	StrategicDefence, StrategicLauncher, Teleport, MissileDefence, MissileLauncher, Wall,
	Unknown
};
inline constexpr std::array<std::string_view, static_cast<std::size_t>(Role::Unknown)> ROLES{"",
	"AA", "AMPH", "ARTY", "ASSAULT", "BOT", "CMD", "DEPUTY", "EMP", "ENG", "ENG-COMBAT", "FERRY", "GIANT", "GIANT-REMNANT", "HOVER", "JAM",
	"MSL", "SAPPER", "SCOUT", "SHIELD", "TANK", "VISION", "BLIP", "BOMB", "DRONE", "DROP", "FIGHT", "FIGHTBOMB", "GUN", "ORBIT", "POD", "TORP",
	"TRANS", "BATT", "CARR", "CRUISER", "DEST", "ESCORT", "FRIG", "MSLSUB", "SONAR", "SUB",
	"DEPUTY-ANTIAIR", "DEPUTY-ASSAULT", "DEPUTY-CLOAK", "DEPUTY-COMBAT", "DEPUTY-ECONOMY", "DEPUTY-ELITE", "DEPUTY-ENGINEER", "DEPUTY-JAMMER",
	"DEPUTY-MISSILE", "DEPUTY-POD", "DEPUTY-REPAIR", "DEPUTY-SHIELD", "DEPUTY-STEALTH",
	"AIRPAD", "ANNEX-AIR", "ANNEX-LAND", "ANNEX-NAV", "EGG-AA", "EGG-ARTY", "EGG-ASSAULT", "EGG-ENG", "ENGSTN", "FAC-AIR", "FAC-LAND",
	"FAC-NAV", "GANTRY", "GATE", "HYDRO", "MEX", "MFAB", "MSTOR", "OMNI", "OPTICS", "PD", "PGEN", "PSTOR", "RADAR",
	"SMD", "SML", "TELE", "TMD", "TML", "WALL"};

// a word's place in its list; no text: None; a text that is not in the list: Unknown
template<class E, std::size_t N> constexpr E Word(const std::array<std::string_view, N>& list, std::string_view text) {
	if (text.empty()) return E::None;
	for (std::size_t i = 0; i < N; ++i) if (list[i] == text) return static_cast<E>(i);
	return E::Unknown;
}

struct Unit {
	Race race = Race::None;
	Domain domain = Domain::None;
	Role role = Role::None;
	uint8_t tier = 0;
	uint8_t variant = 0;                  // 1 the first of its role, 2, 3 ...; 0: no unit of the table

	constexpr bool Listed() const { return role != Role::None; }
	constexpr bool Is(Role r) const { return role == r; }
	constexpr bool Is(Domain d, Role r) const { return domain == d && role == r; }
	constexpr bool In(std::initializer_list<Role> roles) const {
		for (const Role r : roles) if (r == role) return true;
		return false;
	}
	constexpr bool Land() const { return domain == Domain::Land; }
	constexpr bool Air() const { return domain == Domain::Air; }
	constexpr bool Naval() const { return domain == Domain::Naval; }
	constexpr bool Building() const { return domain == Domain::Building; }
	constexpr bool Annex() const { return In({Role::AnnexLand, Role::AnnexAir, Role::AnnexNaval}); }
	// a factory of this domain or its annex
	constexpr bool FactoryOf(Domain d) const {
		return d == Domain::Land ? In({Role::FactoryLand, Role::AnnexLand}) : d == Domain::Air ? In({Role::FactoryAir, Role::AnnexAir})
			: d == Domain::Naval && In({Role::FactoryNaval, Role::AnnexNaval});
	}
	constexpr bool Factory() const { return FactoryOf(Domain::Land) || FactoryOf(Domain::Air) || FactoryOf(Domain::Naval); }
	constexpr bool Deputy() const { return role == Role::Deputy || (role >= Role::DeputyAntiAir && role <= Role::DeputyStealth); }
	constexpr bool Engineer() const { return In({Role::Engineer, Role::CombatEngineer}); }
	// made by the rules, never built from a list: the dropship, the pods and the drones of no race, the markers, a giant's remnant
	constexpr bool Helper() const {
		return In({Role::Drop, Role::Pod, Role::Blip, Role::Vision, Role::Ferry, Role::Remnant}) || (role == Role::Drone && race == Race::None);
	}
	// its tier says how advanced it is: not a commander's nor a helper's
	constexpr bool Tiered() const { return Listed() && !Helper() && role != Role::Commander; }
	// drops bombs: the bombers and the tier 2 fighter-bombers; the tier 3 one fights with guns and missiles
	constexpr bool Bombs() const { return role == Role::Bomber || (role == Role::FighterBomber && tier == 2); }
	constexpr bool operator==(const Unit&) const = default;
};

// a data file names a kind of unit, all races of it, as "T1-BLD-PD": tier, domain, role
inline constexpr std::array<std::string_view, 5> DOMAIN_WORDS{"", "LAND", "AIR", "NAV", "BLD"};
struct Kind {
	uint8_t tier = 0;
	Domain domain = Domain::None;
	Role role = Role::None;
	constexpr bool Has(const Unit& u) const { return role != Role::None && u.role == role && u.domain == domain && u.tier == tier; }
	constexpr auto operator<=>(const Kind&) const = default;
};
constexpr Kind KindOf(const Unit& u) { return {u.tier, u.domain, u.role}; }
// the same unit of every race: its kind and which one of that kind (the second shield generator ...)
struct Line {
	Kind kind;
	uint8_t variant = 1;
	constexpr bool Listed() const { return kind.role != Role::None; }
	constexpr auto operator<=>(const Line&) const = default;
};
constexpr Line LineOf(const Unit& u) { return u.Listed() ? Line{KindOf(u), u.variant} : Line{}; }
// "T1-BLD-PD"; role None: the text is no kind
constexpr Kind ReadKind(std::string_view text) {
	constexpr std::size_t HEAD = 3;       // DESIGN: "T1-"
	if (text.size() <= HEAD || text[0] != 'T' || text[1] < '0' || text[1] > '9' || text[2] != '-') return {};   // DESIGN: the form
	const std::string_view rest = text.substr(HEAD);
	const std::size_t dash = rest.find('-');
	if (dash == std::string_view::npos || dash == 0) return {};
	const Domain domain = Word<Domain>(DOMAIN_WORDS, rest.substr(0, dash));
	const Role role = Word<Role>(ROLES, rest.substr(dash + 1));
	if (domain == Domain::Unknown || role == Role::Unknown || role == Role::None) return {};
	return {static_cast<uint8_t>(text[1] - '0'), domain, role};
}
// "BLD-PD", of any tier; "": no unit of the table
inline std::string RoleText(const Unit& u) {
	if (!u.Listed() || u.role == Role::Unknown || u.domain == Domain::Unknown) return {};
	return std::string(DOMAIN_WORDS[static_cast<std::size_t>(u.domain)]) + "-" + std::string(ROLES[static_cast<std::size_t>(u.role)]);
}
inline std::string KindText(const Unit& u) {
	const std::string role = RoleText(u);
	return role.empty() ? role : "T" + std::to_string(u.tier) + "-" + role;
}
// a list of a data file: each entry a kind, or one unit by its whole code
inline bool Listed(const std::vector<std::string>& list, const Unit& u, std::string_view code) {
	for (const std::string& entry : list) if ((!code.empty() && entry == code) || ReadKind(entry).Has(u)) return true;
	return false;
}

// the same for a comma separated text of kinds
inline bool Listed(std::string_view list, const Unit& u) {
	while (!list.empty()) {
		const std::size_t end = std::min(list.find(','), list.size());
		if (ReadKind(list.substr(0, end)).Has(u)) return true;
		list.remove_prefix(std::min(end + 1, list.size()));
	}
	return false;
}
// the letter of a race in the names of looks, tiles and templates; 0: none
constexpr char Letter(Race race) {
	constexpr std::string_view LETTERS = "axyz";
	const auto at = static_cast<std::size_t>(race);
	return at >= 1 && at <= LETTERS.size() ? LETTERS[at - 1] : '\0';
}

// from a definition's customParams (any map of text to text)
inline Race ReadRace(std::string_view text) { return Word<Race>(RACES, text); }
template<class Params> Unit Read(const Params& params) {
	const auto text = [&params](const char* key) {
		const auto it = params.find(key);
		return it == params.end() ? std::string_view() : std::string_view(it->second);
	};
	const auto number = [&text](const char* key) { return static_cast<uint8_t>(std::atoi(std::string(text(key)).c_str())); };
	Unit u;
	u.race = Word<Race>(RACES, text("unit_race"));
	u.domain = Word<Domain>(DOMAINS, text("unit_domain"));
	u.role = Word<Role>(ROLES, text("unit_role"));
	u.tier = number("unit_tier");
	u.variant = number("unit_variant");
	return u;
}
// the field of a definition that says something the engine does not know; "": none
inline const char* UnknownField(const Unit& u) {
	if (u.race == Race::Unknown) return "unit_race";
	if (u.domain == Domain::Unknown) return "unit_domain";
	return u.role == Role::Unknown ? "unit_role" : "";
}

} // namespace KT1::Core::Ident

#endif
