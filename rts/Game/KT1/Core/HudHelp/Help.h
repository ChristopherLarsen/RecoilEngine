/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The help screen's texts and the search it shares with the key editor (code/LuaUI/Widgets/hud_help.lua, hud_options.lua,
// LuaUI/config/ring_palette.lua Legend). No engine include.

#ifndef KT1_CORE_HUD_HELP_HELP_H
#define KT1_CORE_HUD_HELP_HELP_H

#include "Game/KT1/Core/HudActions/Keys.h"
#include "Game/KT1/Core/HudKit/Amount.h"
#include "Game/KT1/Core/HudKit/UnitText.h"

#include <array>

namespace KT1::Core::HudHelp {

struct Row { std::string term, text, search, detail = {}; };

// placeholder wording (UI-BUILD-NOTES 3.6)
struct Term { const char* term; const char* text; };
inline constexpr Term GLOSSARY[] = {
	{"Material", "Mined from deposits by extractors; spent on everything you build."},
	{"Power", "From generators; spent while building and by some weapons and shields."},
	{"Storage", "How much of a resource you can hold; income beyond it is wasted unless shared with allies."},
	{"Stall", "Spending faster than income with empty storage: all building slows down."},
	{"Command unit", "Your starting unit; it builds and fights. Losing it can lose the match."},
	{"Engineer", "A mobile builder; it builds structures, repairs, reclaims and assists."},
	{"Assist", "A builder helping another builder or factory adds its build rate to the job."},
	{"Reclaim", "Taking material and power back from wrecks and props."},
	{"Tier", "Technology level; higher tiers unlock stronger units and structures."},
	{"Upgrade", "Turning a structure into its next tier in place, or adding an enhancement to a unit."},
	{"Template", "A saved group of structures you can place again in one click."},
	{"Control group", "Units saved under a number key; press it to select them again, twice to look at them."},
	{"Attack-move", "Moving while engaging any enemy met on the way."},
	{"Area attack", "With Attack armed, drag a circle: the ground in it is shelled, each unit adding a point."},
	{"Strategic icon", "The symbol a unit shows when zoomed out; its shape tells the kind, its colour the army."},
	{"Overview map", "The small map; left click moves the camera, right click gives orders there."},
	{"Moving panels", "Hold Ctrl and drag the scoreboard header, chat feed or team colour panel to move it. Ctrl-right-click the same area to reset its position."},
};

inline std::string Words(std::string_view s) {
	auto out = HudKit::Lower(s);
	std::replace(out.begin(), out.end(), '+', ' ');
	return out;
}
// every word of the query in the text
inline bool Matches(const std::string& query, const std::string& text) {
	const auto hay = Words(text);
	std::string word;
	for (const char c: Words(query) + " ") {
		if (!HudKit::Space(c)) {
			word += c;
			continue;
		}
		if (!word.empty() && hay.find(word) == std::string::npos) return false;
		word.clear();
	}
	return true;
}

inline std::string Joined(const HudActions::Specs& list, const char* between) {
	std::string out;
	for (const auto& s: list) out += (out.empty() ? "" : between) + s;
	return out;
}
inline std::string PrettyKeys(HudActions::Specs keys) {
	for (auto& k: keys) k = HudKit::PrettyKey(k);
	return Joined(keys, ", ");
}

// "Rings: orange direct fire, ..."; proposed: the approved colours (DESIGN, HudRingScheme 1)
inline std::string Legend(bool proposed) {
	struct Role { const char* before; const char* approved; const char* name; };
	constexpr Role ROLES[] = {
		{"red", "orange", "direct fire"}, {"orange", "light orange", "indirect fire"}, {"lime", "magenta", "anti-air"},
		{"pink", "rust", "anti-naval"}, {"gold tint", "sand tint", "defensive structures"}, {"green", "cream", "build reach"},
		{"cyan", "cyan", "radar"}, {"blue", "sky teal", "sonar"}, {"violet", "pale cyan", "omni"}, {"grey", "lilac", "radar stealth"},
		{"slate", "deep violet", "sonar stealth"}, {"white", "lavender", "cloak field"}, {"yellow", "violet", "jamming"},
	};
	std::string out;
	for (const auto& r: ROLES) out += (out.empty() ? "" : ", ") + std::string(proposed ? r.approved : r.before) + " " + r.name;
	return "Rings: " + out;
}

inline Row Control(const HudActions::Action& a, const HudActions::Specs& keys, bool proposed) {
	Row out{a.desc.empty() ? a.id : a.desc, a.cat + ": " + (keys.empty() ? "unbound" : PrettyKeys(keys)), {}};
	if (a.id == "ranges") out.text += ". " + Legend(proposed);
	out.search = out.term + " " + out.text + " " + Joined(keys, " ");
	if (a.id != out.term) out.detail = "Action: " + a.id;
	return out;
}
// nothing: not a unit of the game
inline std::optional<Row> Unit(const HudKit::Def& d, const HudKit::UnitValues& values) {
	if (!d.params.contains("eco_code") && !d.CommandUnit()) return std::nullopt;
	const auto c = HudKit::ClassOf(d);
	const auto whole = [](float v) { return HudKit::Thousands(static_cast<int>(v)); };
	Row out;
	out.term = d.title.empty() ? d.name : d.title;
	if (d.tooltip != out.term) out.detail = d.tooltip;
	out.text = (c.kind.empty() ? "?" : c.kind) + (c.tier ? ", tier " + std::to_string(*c.tier) : "") + (c.faction.empty() ? "" : ", " + c.faction)
		+ "; cost " + HudKit::AmountText(d.metalCost) + " / " + HudKit::AmountText(d.energyCost) + ", build time " + whole(d.buildTime) + "; health " + whole(d.health);
	if (d.speed > 0.0f) out.text += HudKit::Fmt("; speed %.1f", HudKit::MapUnits(d.speed));
	const auto intel = HudKit::IntelLine(d, values);
	if (!intel.empty()) out.text += "; " + intel;
	out.text += "; " + Joined(HudKit::MetaLines(d, values), ", ");
	out.search = d.title + " " + d.name + " " + out.text + " " + out.detail;
	return out;
}

} // namespace KT1::Core::HudHelp

#endif
