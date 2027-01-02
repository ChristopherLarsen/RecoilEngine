/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: see AiTypes.h.

#include "Game/KT1/Core/AI/AiTypes.h"

#include <algorithm>
#include <cstdio>

namespace KT1::Core::AI {

namespace {
bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

constexpr std::array<const char*, KINDS> NAMES = {"", "cu", "engineer", "fac_land", "fac_air", "fac_nav", "strike", "abm", "naval",
	"gen", "trans", "mstor", "estor", "mfab", "aa", "pd", "mex", "scout", "arty", "land", "support", "air", "other", "radar", "aa_def", "airpad"};

std::string Number(float v) {
	char b[40];
	std::snprintf(b, sizeof b, "%.9g", static_cast<double>(v));   // KT1 lint: allow double printf's argument
	return b;
}
} // namespace

const char* KindName(Kind k) { return NAMES[At(k)]; }

Kind KindOfCode(const std::string* code, bool commandUnit) {
	if (commandUnit) return Kind::Cu;
	if (code == nullptr) return Kind::None;
	const std::string& c = *code;
	if (Has(c, "-ENG-") || Has(c, "-LAND-DEPUTY-")) return Kind::Engineer;
	if (Has(c, "-AIRPAD-")) return Kind::AirPad;
	if (Has(c, "FAC-LAND")) return Kind::FacLand;
	if (Has(c, "FAC-AIR")) return Kind::FacAir;
	if (Has(c, "FAC-NAV")) return Kind::FacNav;
	if (Has(c, "-STRIKE-")) return Kind::Strike;
	if (Has(c, "-ABM-") || Has(c, "-SABM-")) return Kind::Abm;
	if (Has(c, "-NAV-") && !Has(c, "STRIKESUB")) return Kind::Naval;
	if (Has(c, "PGEN")) return Kind::Gen;
	if (Has(c, "AIR-TRANS")) return Kind::Trans;
	if (Has(c, "MSTOR")) return Kind::Mstor;
	if (Has(c, "ESTOR")) return Kind::Estor;
	if (Has(c, "MFAB")) return Kind::Mfab;
	if (Has(c, "LAND-AA") || Has(c, "LAND-FLAK")) return Kind::Aa;
	if (Has(c, "-PD-")) return Kind::Pd;
	if (Has(c, "-RADAR-")) return Kind::Radar;
	if (Has(c, "-AA-")) return Kind::AaDef;   // after LAND-AA and -NAV-: the anti-air defence structure
	if (Has(c, "MEX")) return Kind::Mex;
	if (Has(c, "LAND-SCOUT") || Has(c, "AIR-SCOUT")) return Kind::Scout;
	if (Has(c, "LAND-ARTY") || Has(c, "LAND-MML")) return Kind::Arty;
	if (Has(c, "LAND-MSL")) return Kind::Arty;
	for (const char* p : {"LAND-TANK", "LAND-BOT", "AMPH-TANK", "HOVER-TANK", "LAND-AMPH", "LAND-ASSAULT", "LAND-SUICIDE", "LAND-MEGA"})
		if (Has(c, p)) return Kind::Land;
	if (Has(c, "LAND-SHIELD") || Has(c, "LAND-STEALTH")) return Kind::Support;
	for (const char* p : {"AIR-FIGHT", "AIR-BOMB", "AIR-HBOMB", "AIR-GUN", "AIR-FB", "AIR-TORP", "AIR-MEGA", "AIR-ORBIT"})
		if (Has(c, p)) return Kind::Air;
	return Kind::Other;
}

float* Values::Find(const std::string& name) {
#define KT1_AI_FIELD(field) if (name == #field) return &field;
	KT1_AI_VALUES(KT1_AI_FIELD)
#undef KT1_AI_FIELD
	return nullptr;
}

const std::vector<const char*>& ValueNames() {
	static const auto& names = *new std::vector<const char*>{   // leaked: mimalloc is gone at exit
#define KT1_AI_FIELD(field) #field,
		KT1_AI_VALUES(KT1_AI_FIELD)
#undef KT1_AI_FIELD
	};
	return names;
}

const std::set<std::string>& JobValues::Groups(const std::string& setting) const {
	if (setting == "level_low") return low;
	if (setting == "level_standard" || setting == "level_hard") return standard;
	return styles;
}

const Def& Config::DefAt(int id) const {
	static const Def& none = *new Def;   // leaked: mimalloc is gone at exit
	return (id >= 0 && static_cast<size_t>(id) < defs.size()) ? defs[static_cast<size_t>(id)] : none;
}

void MarkGiantFactories(Config& c) {
	for (Def& d : c.defs) d.gantryMade = false;
	for (Def& d : c.defs) {
		d.giantFactory = d.known && !d.canMove && !d.testOnly && !IsFactory(d.kind)
			&& std::any_of(d.options.begin(), d.options.end(), [&c](int id) { return c.DefAt(id).Fights(); });
		if (!d.giantFactory) continue;
		for (const int id : d.options)
			if (c.DefAt(id).Fights()) c.defs[static_cast<size_t>(id)].gantryMade = true;
	}
}

int GantryFor(const Config& c, const Def& builder) {
	const std::vector<int>& own = builder.options;
	for (const int id : own) {
		const Def& d = c.DefAt(id);
		if (!d.giantFactory) continue;
		for (const int made : d.options)
			if (c.DefAt(made).Fights() && std::find(own.begin(), own.end(), made) == own.end()) return id;
	}
	return NONE;
}

bool Config::ArmyRole(const std::string& role) const { return std::find(army.begin(), army.end(), role) != army.end(); }

std::string Parts(const Event& e) {
	std::vector<std::string> parts;
	for (const Field& f : e.fields) {
		std::string v = f.text;
		if (f.type == Field::Type::Number) v = Number(f.number);
		if (f.type == Field::Type::Bool) v = f.flag ? "true" : "false";
		parts.push_back(f.key + "=" + v);
	}
	std::sort(parts.begin(), parts.end());
	std::string out;
	for (const std::string& p : parts) out += " " + p;
	return out;
}
std::string LogText(const Event& e) {
	return "[AI] f=" + std::to_string(e.frame) + " team " + std::to_string(e.team) + " " + e.kind + Parts(e);
}
std::string TraceText(const Event& e) {
	return "[AITRACE] f=" + std::to_string(e.frame) + " e=" + e.kind + " t=" + std::to_string(e.team) + Parts(e);
}

} // namespace KT1::Core::AI
