/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: see AiTypes.h.

#include "Game/KT1/Core/AI/AiTypes.h"

#include <algorithm>
#include <cstdio>

namespace KT1::Core::AI {

namespace {
constexpr std::array<const char*, KINDS> NAMES = {"", "cu", "engineer", "fac_land", "fac_air", "fac_nav", "strike", "abm", "naval",
	"gen", "trans", "mstor", "estor", "mfab", "aa", "pd", "mex", "scout", "arty", "land", "support", "air", "other", "radar", "aa_def", "airpad"};

std::string Number(float v) {
	char b[40];
	std::snprintf(b, sizeof b, "%.9g", static_cast<double>(v));   // KT1 lint: allow double printf's argument
	return b;
}
} // namespace

const char* KindName(Kind k) { return NAMES[At(k)]; }

Kind KindNamed(std::string_view name) {
	if (name.empty() || name == "none") return Kind::None;
	for (size_t i = 1; i < KINDS; ++i) if (name == NAMES[i]) return static_cast<Kind>(i);
	return Kind::Count;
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
