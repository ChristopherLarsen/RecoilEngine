/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The quick strip (code/LuaUI/Widgets/hud_quick.lua, hud/idle_rules.lua, hud/idle_face.lua): its kinds, which units count, the
// flyout's entries and the markup. No engine include.

#ifndef KT1_CORE_HUD_QUICK_STRIP_H
#define KT1_CORE_HUD_QUICK_STRIP_H

#include "Game/KT1/Core/HudKit/UnitText.h"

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
	if (d.Param("idle_exclude") == "1") return true;
	const auto name = HudKit::Lower(d.name);
	return name.find("gate") != std::string::npos || name.find("orbital") != std::string::npos;
}
inline bool Builder(const Def& d) { return d.builder && d.speed > 0.0f && d.options > 0; }   // a mobile one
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

struct Entry { std::string key, label; std::vector<int> units; };
constexpr int FLY_TIERS = 3;              // DESIGN: the flyout's tiers
inline std::vector<Entry> FlyEntries(std::string_view kind) {
	std::vector<Entry> out;
	if (kind == "builders") {
		for (int t = 1; t <= FLY_TIERS; ++t) out.push_back({"t" + std::to_string(t), "Tier " + std::to_string(t), {}});
		return out;
	}
	for (const auto domain: DOMAINS) {
		if (kind != "factories" && kind != "fac_" + std::string(domain)) continue;
		std::string name(domain);
		name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
		for (int t = 1; t <= FLY_TIERS; ++t) out.push_back({std::string(domain) + std::to_string(t), name + " " + std::to_string(t), {}});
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
inline std::string Button(const Kind& kind, const Tip& tip, bool busy, const std::string& face, const std::string& inner) {
	std::string out = std::string("<div class=\"qbtn") + (busy ? " busy" : "") + "\" id=\"qb-" + kind.id + "\" tip=\"" + HudKit::Esc(tip.title)
		+ "\" tipdesc=\"" + HudKit::Esc(tip.text) + "\"";
	if (kind.action[0] != '\0') out += std::string(" tipaction=\"") + kind.action + "\"";
	return out + "><div class=\"qicon\">" + face + "</div>" + inner + "</div>";
}

} // namespace KT1::Core::HudQuick

#endif
