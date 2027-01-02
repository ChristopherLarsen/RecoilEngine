/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The unit detail view's rows (LuaUI/lib/unit_info.lua, hud_unitdetail.lua). No engine include.

#ifndef KT1_CORE_HUD_UNIT_DETAIL_DETAIL_H
#define KT1_CORE_HUD_UNIT_DETAIL_DETAIL_H

#include "../HudKit/CardFacts.h"

namespace KT1::Core::HudUnitDetail {

using HudKit::ArmourClass;
using HudKit::ArmourLine;
using HudKit::Def;
using HudKit::Esc;
using HudKit::InfoNumber;
using Row = std::pair<std::string, std::string>;

inline std::string RowRml(const Row& r) {
	return "<div class=\"ud-row\"><span class=\"ud-k\">" + Esc(r.first) + "</span><span class=\"ud-v\">" + Esc(r.second) + "</span></div>";
}
inline std::string BarRml(const char* cls, float part) {
	return HudKit::Fmt("<div class=\"ud-bar\"><div class=\"ud-fill %s\" style=\"width: %d%%;\"></div></div>", cls, HudKit::Percent(std::clamp(part, 0.0f, 1.0f)));
}
inline std::string Section(const char* title, const std::string& rows) { return std::string("<div class=\"ud-sec\"><div class=\"ud-h\">") + title + "</div>" + rows + "</div>"; }

// PARITY:lua ui/game/unitviewDetail.lua: the same weapon lines as the build card (HudKit/CardFacts.h)
inline std::string LinesRml(const std::vector<HudKit::CardLine>& lines) {
	std::string out;
	for (const auto& l: lines) out += std::string("<div class=\"ud-wline ud-") + HudKit::LineClass(l.kind) + "\">" + Esc(l.text) + "</div>";
	return out;
}
inline std::string WeaponsRml(const Def& d) {
	const auto rows = LinesRml(HudKit::WeaponLines(d));
	return rows.empty() ? rows : Section("Weapons", rows);
}
inline std::string MovementRml(const Def& d) {
	std::string rows;
	for (const auto& line: HudKit::MoveLines(d)) rows += "<div class=\"ud-wline\">" + Esc(line) + "</div>";
	return rows.empty() ? rows : Section("Movement", rows);
}

// repair rates, then the shield's numbers; a rate that is zero or absent gives no row (UI-160)
inline std::vector<Row> Regen(const Def& d) {
	std::vector<Row> out;
	const auto add = [&](const char* label, float v, const char* unit) { if (v > 0.0f) out.emplace_back(label, InfoNumber(v) + unit); };
	const auto number = [&](const char* key) { return d.Number(key).value_or(0.0f); };
	add("Regeneration", d.autoHeal, "/s");
	add("Idle regeneration", d.idleAutoHeal, "/s");
	float shield = number("shd_max_health");
	if (shield <= 0.0f) {
		shield = 0.0f;
		for (const auto& w: d.weapons) shield += std::max(0.0f, w.shield);
	}
	if (shield > 0.0f) {
		add("Shield capacity", shield, "");
		add("Shield regeneration", number("shd_regen_rate"), "/s");
		add("Shield regeneration delay", number("shd_regen_delay"), " s");
		add("Shield recharge time", number("shd_recharge_time"), " s");
	}
	return out;
}

inline std::string RatesRml(const Def& d) {
	std::string rows;
	if (d.buildSpeed > 0.0f) rows += RowRml({"Build rate", InfoNumber(d.buildSpeed) + "/s"});
	if (d.reclaimSpeed > 0.0f) rows += RowRml({"Reclaim rate", InfoNumber(d.reclaimSpeed) + "/s"});
	return rows.empty() ? rows : Section("Rates", rows);
}

inline std::string EconomyRml(const Def& d) {
	const auto number = [&](const char* key) { return d.Number(key).value_or(0.0f); };
	const auto flow = [](float metal, float energy) { return "Material " + HudKit::AmountText(metal) + "/s / Power " + HudKit::AmountText(energy) + "/s"; };
	std::string rows = RowRml({"Cost", "Material " + HudKit::AmountText(d.metalCost) + " / Power " + HudKit::AmountText(d.energyCost)})
		+ RowRml({"Build work", InfoNumber(d.buildTime)});  // seconds also depend on the producer's build rate
	const float pm = number("eco_production_mass"), pe = number("eco_production_energy");
	const float um = d.Number("eco_upkeep_mass").value_or(d.metalUpkeep), ue = d.Number("eco_upkeep_energy").value_or(d.energyUpkeep);
	if (pm > 0.0f || pe > 0.0f) rows += RowRml({"Makes", flow(pm, pe)});
	if (um > 0.0f || ue > 0.0f) rows += RowRml({"Upkeep", flow(um, ue)});
	if (const float v = number("eco_build_rate"); v > 0.0f) rows += RowRml({"Upgrade rate", InfoNumber(v) + "/s"});
	if (const float v = number("eco_rolloff"); v > 0.0f) rows += RowRml({"Roll-off", InfoNumber(v) + " s"});
	if (const float v = number("eco_enhance_work"); v > 0.0f) rows += RowRml({"Enhancement", InfoNumber(v) + " work"});
	return Section("Economy", rows);
}

// Contiguous production runs preserve the order shown on the factory and hover cards.
struct Run { int def = 0, count = 0; };
inline std::vector<Run> Runs(const std::vector<int>& orders) {
	std::vector<Run> out;
	for (const int id: orders) {
		if (id >= 0) continue;
		if (out.empty() || out.back().def != -id) out.push_back({-id, 1});
		else ++out.back().count;
	}
	return out;
}

} // namespace KT1::Core::HudUnitDetail

#endif
