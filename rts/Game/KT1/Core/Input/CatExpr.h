/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Category-expression select (ports 17-181, 17-198; owner rule: match the community-patched original).
// An expression is words split by spaces: a plain word is a category all picked units must be in, "-word" removes
// units in that category, "+idle", "+inview", "+nearest", "+zoom" and "+add" are modifiers. A word we do not know makes the whole
// expression select nothing. No engine include.

#ifndef KT1_CORE_INPUT_CATEXPR_H
#define KT1_CORE_INPUT_CATEXPR_H

#include "Pick.h"

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::Input {

constexpr size_t CATEGORY_SLOTS = 8;
inline std::string CategoryKey(const std::string& action) {
	constexpr std::string_view prefix = "catselect_";
	if (!action.starts_with(prefix) || action.size() != prefix.size() + 1) return {};
	const int slot = action.back() - '0';
	return slot > 0 && slot <= static_cast<int>(CATEGORY_SLOTS) ? "catexpr" + std::to_string(slot) : std::string();
}

struct CatExpr {
	std::vector<std::string> yes, no;      // upper-case category words
	bool idle = false, inView = false, add = false, valid = true, nearest = false, zoom = false;
};

inline std::string UpperWord(std::string w) {
	for (auto& c: w) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
	return w;
}

// whether the unit is in the category word; unknown: nullopt
// DESIGN: the words are the original's common category names, read from the unit's facts and the code's words
inline std::optional<bool> InCategory(const std::string& word, const PickFacts& u) {
	const bool mobile = !u.kind.immobile;
	if (word == "ALLUNITS") return true;
	if (word == "MOBILE") return mobile;
	if (word == "STRUCTURE") return u.kind.immobile;
	if (word == "AIR") return (u.kind.layer == Layer::Air && mobile) || (u.factory && HasToken(u.code, "AIR"));
	if (word == "NAVAL") return u.kind.layer == Layer::Naval || (u.factory && HasToken(u.code, "NAV"));
	if (word == "LAND") return (u.kind.layer == Layer::Land && mobile) || (u.factory && HasToken(u.code, "LAND"));
	if (word == "ENGINEER") return u.kind.engineer;
	if (word == "COMMAND") return u.command;
	if (word == "FACTORY") return u.factory;
	if (word == "EXTERNALFACTORYUNIT") return Picked(Pick::MobileFactories, u);
	if (word == "STATIONASSISTPOD") return Picked(Pick::StationDrones, u);
	if (word == "PODSTAGINGPLATFORM") return Picked(Pick::DroneStations, u);
	if (word == "OVERLAYDIRECTFIRE") return Picked(Pick::Direct, u);
	if (word == "OVERLAYINDIRECTFIRE") return Picked(Pick::Indirect, u);
	if (word == "TRANSPORTATION") return u.transport;
	if (word == "RADAR") return u.radar;
	if (word == "SONAR") return u.sonar;
	if (word == "MOBILESONAR") return mobile && u.sonar;
	if (word == "MASSEXTRACTION") return u.extractor;
	if (word == "TECH1") return u.kind.tier == 1;
	if (word == "TECH2") return u.kind.tier == 2;
	if (word == "TECH3") return u.kind.tier == 3;
	if (word == "EXPERIMENTAL") return u.kind.tier == 4 || HasToken(u.code, "MEGA") || HasToken(u.code, "ORBIT");
	if (word == "BOMBER") return Bomber(u);
	if (word == "GUNSHIP" || word == "GROUNDATTACK") return HasToken(u.code, "GUN");
	if (word == "FIGHTER") return HasToken(u.code, "FIGHT");
	if (word == "SCOUT") return HasToken(u.code, "SCOUT");
	if (word == "TORPEDOBOMBER") return HasToken(u.code, "TORP") && u.kind.layer == Layer::Air;
	if (word == "SUBMARINE") return HasToken(u.code, "SUB") || HasToken(u.code, "STRIKESUB");
	if (word == "BATTLESHIP") return HasToken(u.code, "BATT");
	if (word == "ARTILLERY") return HasToken(u.code, "ARTY");
	if (word == "TACTICALMISSILEPLATFORM") return HasToken(u.code, "TML");
	return std::nullopt;
}

inline CatExpr ParseCatExpr(const std::string& text) {
	CatExpr e;
	for (size_t at = 0; at < text.size();) {
		const auto end = std::min(text.find(' ', at), text.size());
		const std::string word = UpperWord(text.substr(at, end - at));
		at = end + 1;
		if (word.empty()) continue;
		const PickFacts none;
		if (word == "+IDLE") e.idle = true;
		else if (word == "+EXCLUDEENGINEERS") e.no.push_back("ENGINEER");
		else if (word == "+INVIEW") e.inView = true;
		else if (word == "+NEAREST") e.nearest = true;
		else if (word == "+ZOOM") e.zoom = true;
		else if (word == "+ADD") e.add = true;
		else if (word[0] == '+') e.valid = false;                       // a modifier we do not know
		else if (word[0] == '-') {
			if (word.size() < 2 || !InCategory(word.substr(1), none)) e.valid = false;
			else e.no.push_back(word.substr(1));
		} else if (!InCategory(word, none)) e.valid = false;
		else e.yes.push_back(word);
	}
	// An unconfigured key must leave the selection alone.
	if (e.yes.empty() && e.no.empty() && !e.idle && !e.inView) e.valid = false;
	return e;
}

inline Units NearestCategory(const Members& units, float x, float z) {
	const Member* found = nullptr;
	float distance = 0;
	for (const auto& u: units) {
		const float dx = x - u.x, dz = z - u.z, d = dx * dx + dz * dz;
		if (!found || d < distance || (d == distance && u.id < found->id)) {
			found = &u;
			distance = d;
		}
	}
	return found ? Units{found->id} : Units{};
}

inline bool Matches(const CatExpr& e, const PickFacts& u) {
	if (!e.valid) return false;
	if (e.idle && !u.idle) return false;
	for (const auto& w: e.yes) if (!InCategory(w, u).value_or(false)) return false;
	for (const auto& w: e.no) if (InCategory(w, u).value_or(false)) return false;
	return true;
}

} // namespace KT1::Core::Input

#endif
