/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Port leaves 17-051/052 (the original's context-based templates): one key cycles the templates that fit what the player points at.
// Engine-free. PARITY: the candidate rule and the cycle (own words below); the template set and its offsets are our own (PLACEHOLDER).

#ifndef KT1_CORE_HUD_TEMPLATES_CONTEXT_H
#define KT1_CORE_HUD_TEMPLATES_CONTEXT_H

#include "Game/KT1/Core/HudTemplates/Templates.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::HudTemplates {

struct CtxPart { std::string base; int dx = 0, dz = 0; };   // base: "T<tier>-<family>", the faction letter left out (Base(eco_code))
struct CtxTemplate {
	std::string name;
	int order = 0;                                           // PARITY: ascending order is the cycle order
	bool land = false, water = false, mass = false, hydro = false;
	std::vector<std::string> onUnit;                         // families (the code's middle word) of a unit that triggers it
	std::vector<CtxPart> parts;                              // the first is the template's anchor
};

// PLACEHOLDER: our own set and offsets (elmos, a multiple of the 16 grid); PARITY: which kind of spot or unit triggers which
inline const std::vector<CtxTemplate>& CtxBuiltIn() {
	static const std::vector<CtxTemplate> all = {
		{"Point defense", 10, true, false, false, false, {}, {{"T2-PD", 0, 0}}},
		{"Air defense", 20, true, true, false, false, {}, {{"T2-AA", 0, 0}}},
		{"Torpedo defense", 10, false, true, false, false, {}, {{"T2-TORP", 0, 0}}},
		{"Hydrocarbon", 100, false, false, false, true, {}, {{"T1-HYDRO", 0, 0}}},
		{"Extractor", 100, false, false, true, false, {}, {{"T3-MEX", 0, 0}}},
		{"Extractor and power", 10, false, false, false, false, {"MEX"}, {{"T3-MEX", 0, 0}, {"T1-PGEN", 32, 0}, {"T1-PGEN", -32, 0}}},
		{"Artillery and power", 10, false, false, false, false, {"ARTY"}, {{"T3-ARTY", 0, 0}, {"T2-PGEN", 48, 0}}},
		{"Missile and power", 10, false, false, false, false, {"TML"}, {{"T2-TML", 0, 0}, {"T2-PGEN", 32, 0}}},
		{"Radar and power", 10, false, false, false, false, {"RADAR"}, {{"T2-RADAR", 0, 0}, {"T1-PGEN", 32, 0}}},
	};
	return all;
}

// what the player points at (or arms): the unit's family, else the ground
struct CtxContext {
	std::string family;        // empty: no unit context
	std::string unitBase;      // the unit's own base, for its singleton template
	bool fromCommand = false;  // the unit came from the armed build command: no singleton
	int mass = 0, hydro = 0;   // deposits in reach of the mouse
	bool onLand = true;
};

inline std::string FamilyOf(const std::string& code) {   // "T2-MEX-A" -> "MEX"
	const auto a = code.find('-');
	const auto b = a == std::string::npos ? a : code.find('-', a + 1);
	return b == std::string::npos ? std::string() : code.substr(a + 1, b - a - 1);
}

// PARITY: with a unit context only the templates triggered by that unit (its singleton first when it was not an armed command);
// only without one, the ground's: a mass spot, else a hydro spot, else (no spot) land or water; a last try by the land or water alone
inline std::vector<size_t> CtxCandidates(const CtxContext& c, const std::vector<CtxTemplate>& all) {
	std::vector<size_t> out;
	if (!c.family.empty())
		for (size_t i = 0; i < all.size(); ++i)
			if (std::find(all[i].onUnit.begin(), all[i].onUnit.end(), c.family) != all[i].onUnit.end()) out.push_back(i);
	const bool unitContext = !c.family.empty() && !out.empty();
	if (!unitContext) {
		const auto by = [&](bool strict) {
			for (size_t i = 0; i < all.size(); ++i) {
				const auto& t = all[i];
				const bool ground = (c.onLand && t.land) || (!c.onLand && t.water);
				const bool hit = strict ? ((c.mass > 0 && t.mass) || (c.mass <= 0 && c.hydro > 0 && t.hydro) || (c.mass <= 0 && c.hydro <= 0 && ground && !t.mass && !t.hydro))
				                        : ground;
				if (hit) out.push_back(i);
			}
		};
		by(true);
		if (out.empty()) by(false);
	}
	std::stable_sort(out.begin(), out.end(), [&](size_t a, size_t b) { return all[a].order < all[b].order; });
	return out;
}

// the parts as a selection can build them: every part must be buildable; the anchor may fall back to the next lower tier of its family
inline std::optional<std::vector<Part>> CtxResolve(const std::vector<CtxPart>& parts, const std::set<std::string>& can, const CodeOf& codeOf) {
	std::map<std::string, std::string> byBase;
	for (const auto& name: can) if (const auto b = Base(codeOf(name)); !b.empty()) byBase.emplace(b, name);
	std::vector<Part> out;
	for (size_t i = 0; i < parts.size(); ++i) {
		auto it = byBase.find(parts[i].base);
		for (int tier = parts[i].base.size() > 1 ? parts[i].base[1] - '0' : 0; i == 0 && it == byBase.end() && tier > 1;) {
			--tier;
			it = byBase.find("T" + std::to_string(tier) + parts[i].base.substr(2));
		}
		if (it == byBase.end()) return std::nullopt;
		out.push_back({it->second, parts[i].dx, parts[i].dz, 0, 1});
	}
	return out;
}

// the singleton of a unit the player points at, as a part list of its own base
inline CtxTemplate CtxSingleton(const std::string& base) { return {"Single", -1, false, false, false, false, {}, {{base, 0, 0}}}; }

// PARITY: the step grows per press and wraps; 1-based position in the cycle
inline int CtxStep(int step, int count) { return count <= 0 ? 0 : step % count; }

} // namespace KT1::Core::HudTemplates

#endif
