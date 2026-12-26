/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What the unit cards say (LuaUI/lib/unit_info.lua, eco_readout.lua's unit line, hover_rules.lua's card rules, silo_state.lua,
// hud_infocard.lua's veterancy section). No engine include.

#ifndef KT1_CORE_HUD_KIT_UNIT_INFO_H
#define KT1_CORE_HUD_KIT_UNIT_INFO_H

#include "UnitText.h"

namespace KT1::Core::HudKit {

inline std::string InfoNumber(float v) {
	const float whole = std::floor(v + 0.5f);   // DESIGN: to the nearest
	return std::abs(v - whole) < 1e-6f ? Fmt("%.0f", whole) : Fmt("%.3f", v);   // DESIGN: unit_info.lua's tolerance; the engine's Lua prints its "%.3g" with three decimals
}
inline std::string CardFigure(float v) {  // the hover card's: whole, one or two decimals by size
	const float a = std::abs(v);
	if (a >= 100.0f) return Fmt("%d", static_cast<int>(std::floor(v + 0.5f)));   // DESIGN: the card's rounding
	return a >= 10.0f ? Fmt("%.1f", v) : Fmt("%.2f", v);                         // DESIGN: the card's rounding
}
// audit-unit-rollover: as the original, the hover card shows any seen unit's economy and kills, own, ally or enemy;
// a unit out of sight (radar only) shows none
inline bool CardShowsEconomy(bool allied, bool inSight, bool fullView) { return allied || inSight || fullView; }
// PARITY:UI21 (unitview.lua:138-195): a net rate in its short form, "+2", "-1.25", "+20", "+350": three digits, two from `coarse` to 10,
// whole from 100 on
inline std::string SignedFigure(float v, float coarse) {
	const float a = std::abs(v);
	if (a < 0.005f) return "+0";          // DESIGN: no "+4e-05"
	if (a >= 100.0f) return Fmt("%+d", static_cast<int>(std::floor(v + 0.5f)));   // PARITY:UI21
	return Fmt(a >= coarse && a < 10.0f ? "%+.2g" : "%+.3g", v);   // PARITY:UI21
}
inline constexpr float COARSE_MATERIAL = 5.0f, COARSE_POWER = 0.0f;   // PARITY:UI21 unitview.lua:149-153, 184
// as the original: a resource the unit neither makes nor uses has no figure; neither: no row
struct CardFlow { float made = 0.0f, used = 0.0f; };
inline std::string EconomyRow(CardFlow material, CardFlow power) {
	const auto cell = [](const char* cls, const char* word, CardFlow f, float coarse) {
		if (!(f.made > 0.0f || f.used > 0.0f)) return std::string();
		return std::string("<span class=\"ic-cell ") + cls + "\">" + word + " " + SignedFigure(f.made - f.used, coarse) + "</span>";
	};
	const auto cells = cell("ic-r1", "Material", material, COARSE_MATERIAL) + cell("ic-r2", "Power", power, COARSE_POWER);
	return cells.empty() ? cells : "<div class=\"ic-row\">" + cells + "</div>";
}

struct OrderName { int id; const char* key; const char* label; const char* glyph; };
// DESIGN: the order ids the cards name: the engine's (static_assert in Host/HudUnitReads.cpp) and the game's own
inline constexpr std::array<OrderName, 16> ORDER_NAMES{{
	{10, "move", "Move", "move"}, {16, "amove", "Attack-move", "fight"}, {20, "attack", "Attack", "attack"}, {15, "patrol", "Patrol", "patrol"},   // DESIGN: ids
	{25, "guard", "Guard", "guard"}, {40, "repair", "Repair", "repair"}, {90, "reclaim", "Reclaim", "reclaim"}, {130, "capture", "Capture", "capture"},   // DESIGN: ids
	{75, "load", "Load", "load"}, {80, "unload", "Unload", "unload"}, {39402, "ferry", "Ferry", "ferry"}, {39520, "sacrifice", "Sacrifice", "sacrifice"},   // DESIGN: ids
	{39511, "nuke", "Nuke", "nuke"}, {39510, "tactical", "Tactical", "tactical"}, {39100, "special", "Special", "special"},   // DESIGN: ids
	{39415, "guard", "Guard", "guard"},   // DESIGN: ids; the guard of a spot, Core/Orders/OrderTypes.h
}};
inline constexpr OrderName ASSIST{25, "assist", "Assist", "guard"};   // DESIGN: the guard id
inline const OrderName* NamedOrder(int id, bool assist) {
	if (assist && id == ASSIST.id) return &ASSIST;
	for (const auto& o: ORDER_NAMES) if (o.id == id) return &o;
	return nullptr;
}
inline std::string OrderIcon(const OrderName& o, const char* id = "") {
	return std::string("<span class=\"ic-ord ic-ord-") + o.key + "\"" + id + ">" + o.glyph + "</span> ";
}

inline std::string RateLine(const Def& d) {
	std::string out;
	if (d.buildSpeed > 0.0f) out = "Build rate " + InfoNumber(d.buildSpeed) + "/s";
	if (d.reclaimSpeed > 0.0f) out += (out.empty() ? "" : "  ") + ("Reclaim rate " + InfoNumber(d.reclaimSpeed) + "/s");
	return out;
}

struct Ability { std::string key, label, text; };
struct AbilityFacts { float shield = 0.0f; bool teleport = false, command = false; std::string silo, upgrade, enhance; };
inline std::vector<Ability> Abilities(const Def& d, const AbilityFacts& extra) {
	std::vector<Ability> out;
	const auto rate = [&](const char* label, const char* key, float v, const char* unit) { if (v > 0.0f) out.push_back({key, label, InfoNumber(v) + unit}); };
	const auto word = [&](const char* label, const char* key, const std::string& v) { if (!v.empty()) out.push_back({key, label, v}); };
	rate("Build", "build", d.buildSpeed, "/s");
	rate("Reclaim", "reclaim", d.reclaimSpeed, "/s");
	if (d.repairSpeed != d.buildSpeed) rate("Repair", "repair", d.repairSpeed, "/s");
	rate("Capture", "capture", d.captureSpeed, "/s");
	const auto intel = IntelOf(d, {});
	rate("Radar", "radar", intel.radar, "");
	rate("Sonar", "sonar", intel.sonar, "");
	rate("Jamming", "jam", static_cast<float>(d.jammer), "");
	rate("Shield", "shield", extra.shield, "");
	if (d.CargoTransport()) {
		if (d.params.contains("spc_slots_small") || d.params.contains("spc_slots_medium") || d.params.contains("spc_slots_large")) {
			const auto slots = [&](const char* key) { return InfoNumber(d.Number(key).value_or(0)); };
			word("Transport", "transport", "S " + slots("spc_slots_small") + " / M " + slots("spc_slots_medium") + " / L " + slots("spc_slots_large"));
		} else {
			rate("Transport", "transport", static_cast<float>(d.transportCapacity), " units");
		}
	}
	word("Cloak", "cloak", d.canCloak ? "yes" : "");
	word("Self-destruct", "sacrifice", d.canKamikaze ? "yes" : "");
	word("Teleport", "teleport", extra.teleport ? "yes" : "");
	word("Silo", "silo", extra.silo);
	word("Upgrade", "upgrade", extra.upgrade);
	word("Enhancement", "enhance", extra.enhance);
	word("Command unit", "command", extra.command ? "yes" : "");
	return out;
}

// the status line of a unit that is held, stopped by a full store or stalled; empty: none (eco_readout.lua UnitLine)
inline std::string HeldLine(std::optional<float> hold, std::optional<float> full, std::optional<float> work) {
	if (hold == 1.0f) return "Held: unit leaving";
	if (hold == 2.0f) return "Held: paused";               // DESIGN: game_eco's hold code
	if (hold == 3.0f) return "Held: tech locked";          // DESIGN: game_eco's hold code
	if (full == 1.0f) return "Reclaim stopped: store full";
	if (!work || *work >= 100.0f) return {};               // DESIGN: per cent
	return Fmt("Stalled: work at %d %%", static_cast<int>(std::min(99.0f, std::floor(100.0f * (*work / 100.0f) + 0.5f))));   // DESIGN: whole per cent, never 100
}

inline int Percent(float part) { return static_cast<int>(std::floor(100.0f * part + 0.5f)); }   // DESIGN: to the nearest
inline std::string Bar(const char* id, float part, const char* colour, int height) {
	return Fmt("<div class=\"ic-bar\" id=\"%s\" style=\"height: %ddp;\"><div class=\"ic-bar-fill\" style=\"width: %d%%; background-color: %s;\"></div></div>",
		id, height, Percent(std::clamp(part, 0.0f, 1.0f)), colour);
}

struct Veteran { float level = 0.0f, xp = 0.0f, previous = 0.0f; std::optional<float> next; };
// the vet bar's figure: whole below 10K, then K or M (unitview.lua's steps; our own code)
inline std::string VetFigure(float v, float scale) {
	if (scale >= 1000000.0f) return Fmt("%.2fM", v / 1000000.0f);
	if (scale >= 100000.0f) return Fmt("%.0fK", v / 1000.0f);
	if (scale >= 10000.0f) return Fmt("%.1fK", v / 1000.0f);
	return Fmt("%d", static_cast<int>(std::floor(v + 1e-4f)));   // DESIGN: whole, never rounded up
}
// leaf hud-unit-minor: the bar reads "Veterancy xp/next", at the top level "Mass killed total", as the original
inline std::string VeteranSection(const Veteran& v) {
	constexpr const char* MARK = "#e8c84a";                // PLACEHOLDER (art pass)
	if (!v.next && v.level <= 0.0f && v.xp <= 0.0f) return {};
	std::string out = "<div class=\"ic-vet\" id=\"ic-vet\" style=\"height: 14dp;\">";
	for (int i = 1; static_cast<float>(i) <= v.level; ++i)
		out += "<img class=\"vet-star\" src=\"../../LuaUI/skin/img/vet_star.png\" style=\"width: 11dp; height: 11dp; margin-right: 2dp;\"/>";   // PARITY ui/game/unitview.lua vetIcons: a star per level (our own art, tools/ui/make_vet_star.py)
	std::optional<float> part;
	std::string label;
	if (v.next && *v.next > 0.0f) {
		part = std::clamp((v.xp - v.previous) / std::max(1e-6f, *v.next - v.previous), 0.0f, 1.0f);   // DESIGN: not by zero
		label = "Veterancy  " + VetFigure(v.xp, *v.next) + "/" + VetFigure(*v.next, *v.next);
	} else if (v.next == 0.0f) {
		part = 1.0f;
		label = "Mass killed  " + VetFigure(v.xp, v.xp);
	} else {
		label = Fmt("Level %d", static_cast<int>(v.level));
	}
	out += "<span>" + label + "</span></div>";
	if (part) out += Fmt("<div id=\"ic-vet-bar\" style=\"height: 3dp; background-color: #0e1116; margin: 1dp 0dp 2dp 0dp;\">"
		"<div style=\"height: 3dp; width: %d%%; background-color: %s;\"></div></div>", Percent(*part), MARK);
	return out;
}
// PARITY:UI21 (unitview.lua:536, 769-776): "hp / max"; the detailed view (option udmore, off) adds the repair rate, "+N/s"
inline std::string HealthLine(float hp, float most, float regen, bool detailed) {
	return Whole(hp) + " / " + Whole(most)
		+ (detailed ? Fmt(" +%d/s", static_cast<int>(std::floor(std::max(0.0f, regen) + 1e-4f))) : std::string());
}
// PARITY:UI21 (unitview.lua:499-504, 778-802): the shield is a bar; only the detailed view names its figures, and the regeneration of
// a shield that has one
inline std::string ShieldLine(float fill, float most, float regen, bool detailed) {
	if (!detailed || most <= 0.0f) return {};
	return Fmt("Shield %d / %d", static_cast<int>(std::floor(most * std::clamp(fill, 0.0f, 1.0f) + 1e-3f)), static_cast<int>(most))
		+ (regen > 0.0f ? Fmt(" +%d/s", static_cast<int>(regen)) : std::string());
}

struct SiloFacts { std::string kind; float store = 0.0f, most = 1.0f, progress = 0.0f; bool paused = false, buildOn = true; };
struct SiloText { std::string state, line, word; float part = 0.0f; };
inline SiloText SiloOf(const SiloFacts& f) {
	SiloText out;
	const int store = std::max(0, static_cast<int>(std::floor(f.store + 1e-6f)));   // DESIGN: silo_state.lua's tolerance
	const int most = static_cast<int>(std::max(1.0f, f.most));
	out.part = std::clamp(f.progress, 0.0f, 1.0f);
	if (store >= most) {
		out.state = "full";
		out.part = 1.0f;
	} else out.state = !f.buildOn ? "off" : f.paused ? "paused" : "building";
	const char* title = f.kind == "strategic missile" ? "Strategic missiles" : f.kind == "missile interceptor" ? "Interceptors" : "Missiles";
	out.word = out.state == "building" ? Fmt("building %d%%", static_cast<int>(std::floor(100.0f * out.part))) : out.state == "off" ? "build off" : out.state;   // DESIGN: per cent
	out.line = Fmt("%s %d / %d", title, store, most);
	return out;
}

// names with counts in first-seen order: "Tank x2, Engineer"
inline std::string NameList(const std::vector<std::string>& names) {
	std::vector<std::pair<std::string, int>> seen;
	for (const auto& n: names) {
		const auto at = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == n; });
		if (at == seen.end()) seen.emplace_back(n, 1);
		else ++at->second;
	}
	std::string out;
	for (const auto& [name, n]: seen) out += (out.empty() ? "" : ", ") + name + (n > 1 ? " x" + std::to_string(n) : "");
	return out;
}
inline std::string Age(float seconds) {
	seconds = std::max(0.0f, seconds);
	if (seconds < 2.0f) return "just now";                                              // DESIGN: hover_rules.lua
	if (seconds < 90.0f) return Fmt("%d s ago", static_cast<int>(std::floor(seconds))); // DESIGN: hover_rules.lua
	return Fmt("%d min ago", static_cast<int>(std::floor(seconds / 60.0f + 0.5f)));     // DESIGN: to the nearest minute
}
// a shield that is down reads empty; nothing for a unit without one
inline std::optional<float> ShieldFill(std::optional<float> health, float most, bool up) {
	if (most <= 0.0f || !health) return std::nullopt;
	return up ? std::clamp(*health / most, 0.0f, 1.0f) : 0.0f;
}

} // namespace KT1::Core::HudKit

#endif
