/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The quick strip (code/LuaUI/Widgets/hud_quick.lua, hud/idle_rules.lua, hud/idle_face.lua): its kinds, which units count, the
// flyout's entries and the markup. No engine include.

#pragma once

#include "Game/KT1/Core/HudKit/UnitInfo.h"

#include <cctype>

namespace KT1::Core::HudQuick {

using HudKit::Def;

struct Kind { const char* id; const char* name; const char* action; };
inline constexpr std::array<Kind, 3> KINDS_ONE{{{"cmd", "Commander", ""}, {"builders", "Idle engineers", "idleb"}, {"factories", "Idle factories", "idlefac"}}};
inline constexpr std::array<Kind, 5> KINDS_SPLIT{{{"cmd", "Commander", ""}, {"builders", "Idle engineers", "idleb"}, {"fac_land", "Idle land factories", "fac_land"},
	{"fac_air", "Idle air factories", "fac_air"}, {"fac_naval", "Idle naval factories", "fac_naval"}}};
inline constexpr std::array<std::string_view, 3> DOMAINS{"land", "air", "naval"};

// #15: gates and orbital factories never count as idle
inline bool Excluded(const Def& d) {
	if (d.Param("idle_exclude") == "1" || d.params.contains("kt1_orbitbase_child")) return true;
	const auto name = HudKit::Lower(d.name);
	return name.find("gate") != std::string::npos || name.find("orbital") != std::string::npos;
}
inline bool Builder(const Def& d) {
	// UI-177: a support commander can assist even with no build menu of its own.
	return d.builder && d.speed > 0.0f && (d.options > 0 || d.Param("icon_cmd") == "support") && !d.MobileFactory();
}
inline bool Relevant(const Def& d) { return d.CommandUnit() || d.ProductionFactory() || Builder(d); }

// a factory's own code or placement, else the domain of its first option
inline std::string_view Domain(const Def& d, const Def* first) {
	const auto code = d.Param("eco_code");
	if (code.find("-NAV") != std::string::npos || d.minWaterDepth > 0.0f || d.floats) return "naval";
	if (code.find("-AIR") != std::string::npos) return "air";
	if (first == nullptr) return "land";
	if (first->canFly) return "air";
	const auto mode = first->Param("eco_mode");
	return mode == "surface ship" || mode == "submarine" || first->minWaterDepth > 0.0f ? "naval" : "land";
}

inline float Tier(const Def& d) {
	if (const auto t = d.Number(d.params.contains("tier") ? "tier" : "eco_tier")) return *t;
	const auto code = d.Param("eco_code");
	if (code.size() > 1 && code[0] == 'T' && std::isdigit(static_cast<unsigned char>(code[1]))) return static_cast<float>(code[1] - '0');
	return 1.0f;
}
inline std::string TierText(float tier) { return HudKit::Fmt("%d", static_cast<int>(tier)); }

// PARITY:lua/keymap/misckeyactions.lua:269-317 (OR6c): the idle factory key goes from tier 3 down to 1, within a tier land, air,
// naval. DESIGN: a producer above tier 3 comes last (the original's key leaves it out).
inline int FactoryTurn(float tier, std::string_view domain) {
	constexpr int DOMAINS = 3, TOP = 3;
	const int t = static_cast<int>(tier);
	return (t > TOP ? TOP : TOP - t) * DOMAINS + (domain == "land" ? 0 : domain == "air" ? 1 : 2);
}
// the next place in that list: one on while the unit at `at` alone is selected, round at the end; else the first
inline size_t NextFactory(const std::vector<int>& list, const std::vector<int>& selection, size_t at) {
	const bool current = at < list.size() && selection.size() == 1 && selection.front() == list[at];
	return current && at + 1 < list.size() ? at + 1 : 0;
}

// REQ BATCH4 #13, UI-177. Special builders have their own rows and outrank their ordinary tier.
inline std::string_view SpecialBuilder(const Def& d) {
	if (d.Param("icon_cmd") == "support") return "support";
	if (d.Param("eco_code").find("-ENG-B-") != std::string::npos) return "field";
	return {};
}
inline float BuilderPriority(const Def& d) {
	return Tier(d) + (SpecialBuilder(d).empty() ? 0.0f : 0.5f);   // REQ BATCH4 #13: between adjacent tiers
}

struct Entry { std::string key, label; std::vector<int> units; };
constexpr int FLY_TIERS = 3;              // DESIGN: the flyout's tiers
inline std::vector<Entry> FlyEntries(std::string_view kind, int tiers = FLY_TIERS, bool field = false, bool support = false) {
	std::vector<Entry> out;
	if (kind == "builders") {
		for (int t = 1; t <= tiers; ++t) out.push_back({"t" + std::to_string(t), "Tier " + std::to_string(t), {}});
		if (field) out.push_back({"field", "Field", {}});
		if (support) out.push_back({"support", "Support", {}});
		return out;
	}
	for (const auto domain: DOMAINS) {
		if (kind != "factories" && kind != "fac_" + std::string(domain)) continue;
		std::string name(domain);
		name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
		for (int t = 1; t <= tiers; ++t) out.push_back({std::string(domain) + std::to_string(t), name + " " + std::to_string(t), {}});
	}
	return out;
}

constexpr int MOST = 99;                  // DESIGN: counts above this read "99+"
inline std::string Count(size_t n) { return n > MOST ? std::to_string(MOST) + "+" : std::to_string(n); }

struct Tip { std::string title, text; };
inline Tip KindTip(const Kind& kind, size_t count, bool ours) {
	if (std::string_view(kind.id) == "cmd") return {"Commander", "Click: select the commander, camera on it. The amber badge: idle."};
	const std::string title = std::string(kind.name) + ": " + std::to_string(count);
	if (ours) return {title, "Click: the next one, camera on it. Shift-click or double click: all of them. Ctrl adds. Right click: by tier."};
	return {title, "Left: the next one. Right: the next one, camera on it. Double click: all of them. Shift adds."};
}

inline std::string HealthBar(float share, bool lit) {
	const char* role = share >= 0.6f ? "healthy" : share >= 0.3f ? "damaged" : "critical";   // DESIGN: the health roles' steps
	return HudKit::Fmt("<div class=\"qhp\"><div class=\"ic-bar-fill %s\" style=\"width: %d%%;\"></div></div>", role, static_cast<int>(std::floor(100.0f * share)))   // DESIGN: percent
		+ "<div class=\"qbadge" + (lit ? " lit" : "") + "\">Z</div>";
}
// REQ UI-HANDOFF v7 UI-174: a commander with a shield has a second bar, empty when down.
inline std::string ShieldBar(const Def& d, bool granted, std::optional<float> health, bool up) {
	if (d.Param("shd_by_upgrade") == "1" && !granted) return {};
	const auto fill = HudKit::ShieldFill(health, d.Number("shd_max_health").value_or(0.0f), up);
	if (!fill) return {};
	// DESIGN: just below the health bar, using the info card's shield colour.
	return HudKit::Fmt("<div class=\"qhp\" style=\"top: 7dp;\"><div class=\"ic-bar-fill\" style=\"width: %d%%; background-color: #cdd0d9;\"></div></div>", HudKit::Percent(*fill));
}
inline std::string Flyout(const std::vector<Entry>& entries) {
	std::string out = "<div class=\"qfly\" id=\"qfly\">";
	int i = 0;
	for (const auto& e: entries) {
		const auto label = HudKit::Esc(e.label);
		out += "<div class=\"qrow" + std::string(e.units.empty() ? " empty" : "") + "\" id=\"qf-" + std::to_string(++i) + "\" tip=\"" + label + "\">"
			+ label + " " + std::to_string(e.units.size()) + "</div>";
	}
	return out + "</div>";
}
inline std::string Button(const Kind& kind, const Tip& tip, bool busy, const std::string& face, const std::string& inner, bool many = false, bool fly = false) {
	std::string out = std::string("<div class=\"qbtn") + (busy ? " busy" : "") + (many ? " many" : "") + (fly ? " fly" : "")
		+ "\" id=\"qb-" + kind.id + "\" tip=\"" + HudKit::Esc(tip.title)
		+ "\" tipdesc=\"" + HudKit::Esc(tip.text) + "\"";
	if (kind.action[0] != '\0') out += std::string(" tipaction=\"") + kind.action + "\"";
	return out + "><div class=\"qicon\">" + face + "</div>" + inner + "</div>";
}

inline std::string CommanderButton(size_t count, bool idle) {
	if (count == 0) return {};
	const bool many = count > 1;
	Tip tip{idle ? "Commander (idle)" : "Commander (busy)", many ? "Click: next commander. Double click: all." : "Click: select the commander, camera on it."};
	return Button(KINDS_ONE.front(), tip, !idle, {}, many ? "<div class=\"qcount\">" + Count(count) + "</div>" : "", many);
}

} // namespace KT1::Core::HudQuick
