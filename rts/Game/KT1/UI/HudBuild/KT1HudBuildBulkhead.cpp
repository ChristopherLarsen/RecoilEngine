/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Bulkhead stage 6: a builder's upper line of types with a submenu over the panel, a factory's tiers beside its units, and
// the work line under both.

#include "KT1HudBuild.h"

#include "../HudHost/HudDocument.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudUnitPanelReads.h"

#include <algorithm>
#include <cmath>

namespace KT1 {

namespace B = Core::HudBuild;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;
using HudKit::Class;

namespace {
constexpr int ICON = 36;                  // DESIGN: the work line's pictures, dp
constexpr int WAITING = 4;                // DESIGN (the mock-up): waiting pictures before "+N"
constexpr int GUARD = 25;                  // DESIGN: the engine's guard order
constexpr size_t LOOK = 40;               // DESIGN: builders of a selection looked at for work in progress
constexpr float SAMPLE = 1.0f;            // DESIGN: seconds between the samples of the work's speed
std::string GroupId(int g) { return "bt-g" + std::to_string(g); }
std::string TypeTabId(int t) { return std::string("bt-c") + B::TYPE_ID[t]; }
// a cell's two costs; the class counts their letters, a long pair is written smaller (bulkhead.rcss .bcost)
std::string CostLine(const std::string& material, const std::string& power) {
	constexpr size_t LONGEST = 14;       // DESIGN: 125,100 375,300
	return "<div class=\"bcost n" + std::to_string(std::min(material.size() + power.size(), LONGEST)) + "\"><span class=\"cm\">" + material
		+ "</span><span class=\"cp\">" + power + "</span></div>";
}
} // namespace

HudBuild::Deck HudBuild::DeckKind(const Model& model) const {
	for (int t = B::T1; t <= B::SUPER; ++t)
		for (const auto& it: model[B::BUILD][t])
			if (it.kind == Item::Kind::Option && it.def != nullptr && (it.def->Structure() || it.def->Placed())) return Deck::Builder;
	return Producers().empty() ? Deck::Plain : Deck::Factory;   // also with other units selected: DeckTabs adds the two buttons to their types
}

// the rows of a type's submenu: a row a tier, the highest first; upgrades a row a slot
std::vector<std::pair<std::string, std::vector<HudBuild::Item>>> HudBuild::DeckRows(const Model& model, int g) const {
	std::vector<std::pair<std::string, std::vector<Item>>> rows;
	if (g == B::SLOTS) {
		for (size_t s = 0; s < B::SLOT_LABEL.size(); ++s)
			if (!model[B::UPGRADES][s].empty()) rows.emplace_back(B::SLOT_LABEL[s], model[B::UPGRADES][s]);
	} else if (g == B::SAVED) {
		if (!model[B::BUILD][B::TEMPLATES].empty()) rows.emplace_back(std::string(), model[B::BUILD][B::TEMPLATES]);
	} else {
		for (int t = B::SUPER; t >= B::T1; --t) {
			std::vector<Item> row;
			for (const auto& it: model[B::BUILD][t])
				if (it.kind == Item::Kind::Option && it.def != nullptr && B::GroupOf(it.def->name, B::MenuTier(*it.def) == B::SUPER) == g) row.push_back(it);
			if (!row.empty()) rows.emplace_back(B::TIER_LABEL[t], std::move(row));
		}
	}
	return rows;
}

bool HudBuild::OpenGroup(int g) {
	if (g < 0 || g >= B::GROUPS || !groupUsable[g]) return false;
	HideDetail();
	group = g;
	firstCell = 0;
	dirty = true;
	return true;
}

bool HudBuild::TierKeys() const { return keys != Keys::Off && ProfileString("buildkeyscheme") != "ours"; }

void HudBuild::DeckTabs(const Model& model, const std::vector<int>& sel) {
	std::string types, tiers;
	bool builders = false, others = false;
	for (const int u: sel) {
		const auto* def = U::Of(L, u);
		if (def != nullptr) (def->options > 0 ? builders : others) = true;
	}
	const bool mixed = builders && others;        // two buttons at the left switch between building and types
	Class("build", "mixed", mixed);
	const auto button = [&](const std::string& id, const std::string& icon, bool on, const char* tip) {
		types += std::string("<div class=\"tab gtab") + (on ? " active" : "") + "\" id=\"" + id + "\" tip=\"" + tip + "\">" + icon + "</div>";
	};
	const auto mark = [](const std::string& name) { return "<div class=\"ti ic-" + name + "\"></div>"; };
	if (mixed) {
		button(TypeTabId(B::BUILD), mark("vbuild"), type != B::SELECTION, "Build");
		button(TypeTabId(B::SELECTION), mark("vsel"), type == B::SELECTION, "Selected types");
	}
	for (int g = 0; g < B::GROUPS; ++g) groupUsable[g] = deck == Deck::Builder && !DeckRows(model, g).empty();
	if (group >= 0 && !groupUsable[group]) group = -1;
	if (deck == Deck::Builder && type != B::SELECTION) {
		for (int g = 0; g < B::GROUPS; ++g) {
			if (!groupUsable[g]) continue;
			const std::string icon = g == B::ECONOMY ? mark("t-res1") + "<span class=\"gsep\">/</span>" + mark("t-res2") : mark(B::GROUP_ICON[g]);
			button(GroupId(g), icon, g == group, B::GROUP_LABEL[g]);
		}
	}
	if (deck == Deck::Factory && type != B::SELECTION) {
		for (int t = B::T1; t <= B::SUPER; ++t) {
			const bool can = usable[B::BUILD][t] > 0;
			if (t == B::SUPER && !can) continue;
			tiers += B::Tab("bt-t" + std::to_string(t + 1), t == tier, can, B::TIER_LABEL[t], can ? nullptr : "Upgrade the factory first");
		}
		if (usable[B::BUILD][B::TEMPLATES] > 0) tiers += B::Tab("bt-t" + std::to_string(B::TEMPLATES + 1), tier == B::TEMPLATES, true, "TPL", "Templates");
	}
	const auto set = [](const char* id, std::optional<std::string>& last, const std::string& rml) {
		auto* e = HudKit::El(id);
		if (e == nullptr || (last == rml && e->GetFirstChild() != nullptr)) return false;
		last = rml;
		e->SetInnerRML(rml);
		return true;
	};
	if (set("build-tabs", lastTabs, types)) {
		for (const int t: {int(B::BUILD), int(B::SELECTION)}) OnClick(TypeTabId(t), [this, t] { OpenType(t); });
		for (int g = 0; g < B::GROUPS; ++g)
			OnClick(GroupId(g), [this, g] {
				if (group == g) { group = -1; dirty = true; }
				else OpenGroup(g);
			});
	}
	if (!set("build-tierbar", lastTiers, tiers)) return;
	for (int t = B::T1; t <= B::TEMPLATES; ++t)
		OnClick("bt-t" + std::to_string(t + 1), [this, t] { OpenTier(t); });
}

void HudBuild::DeckGrid(const Model& model) {
	std::vector<std::pair<std::string, std::vector<Item>>> rows;
	std::string title;
	const bool original = ProfileString("buildkeyscheme") != "ours";
	if (TierKeys() && tier) {                     // the original's keys pick in a whole tier
		title = B::TIER_LABEL[*tier];
		rows.emplace_back(B::TIER_LABEL[*tier], model[B::BUILD][*tier]);
	} else if (group >= 0) {
		title = B::GROUP_LABEL[group];
		rows = DeckRows(model, group);
	}
	firstCell = lastStart = 0;
	Pager();
	Class("build-pager", "hidden", true);
	std::vector<Item> items;
	for (const auto& row: rows) items.insert(items.end(), row.second.begin(), row.second.end());
	const auto letters = TierKeys() ? Letters(items) : std::vector<char>{};
	std::string rml = rows.empty() ? std::string() : "<div class=\"sub-title\">" + Esc(title) + "</div>";
	int i = 0;
	for (const auto& [label, row]: rows) {
		rml += "<div class=\"brow\"><span class=\"btier\">" + Esc(label) + "</span>";
		for (size_t k = 0; k < row.size(); ++k) {
			++i;
			std::string key;
			if (TierKeys()) { if (letters[i - 1] != 0) key = std::string(1, static_cast<char>(letters[i - 1] - 'a' + 'A')); }
			else if (!original && i <= static_cast<int>(B::ITEM_KEYS.size())) key = std::string(1, static_cast<char>(B::ITEM_KEYS[i - 1] - 'a' + 'A'));
			auto cell = CellMarkup(items, i, i, key);
			const auto* def = items[i - 1].def;
			if (items[i - 1].kind == Item::Kind::Option && def != nullptr)
				cell.insert(cell.size() - std::string_view("</div>").size(),
					CostLine(Core::HudKit::AmountText(def->metalCost), Core::HudKit::AmountText(def->energyCost)));
			rml += cell;
		}
		rml += "</div>";
	}
	cells = std::move(items);
	Class("build", "sub-open", !rows.empty());
	if (lastGrid == rml) return;
	HideDetail();
	lastGrid = rml;
	if (auto* e = HudKit::El("build-grid")) e->SetInnerRML(rml);
	CellListeners(1, static_cast<int>(cells.size()));
}

// the first structure in a builder's orders
const HudBuild::Def* HudBuild::FirstOrder(int unit) const {
	for (const auto& o: U::Orders(L, unit)) if (o.id < 0) if (const auto* def = U::Find(-o.id)) return def;
	return nullptr;
}

// the structures a lone builder has waiting, behind the one it works on or is on its way to
std::string HudBuild::DeckOrders(int unit) {
	const auto now = U::Building(L, unit);
	const auto* current = now ? U::Of(L, *now) : Paused(unit) ? nullptr : FirstOrder(unit);
	std::string rml;
	int shownCells = 0, more = 0;
	bool skipped = false;
	for (const auto& o: U::Orders(L, unit)) {
		if (o.id >= 0) continue;
		if (!skipped && current != nullptr && -o.id == current->id) { skipped = true; continue; }
		const auto* def = U::Find(-o.id);
		if (def == nullptr) continue;
		if (shownCells < WAITING) { rml += "<div class=\"bcell ghost\">" + Image(def, ICON, true) + "</div>"; ++shownCells; }
		else ++more;
	}
	if (more > 0) rml += Fmt("<div class=\"qnote\">+%d</div>", more);
	return rml;
}

// The item in progress: picture, name, time left and progress. The time left comes from how fast the progress moves; until
// two samples are in, from the lone builder's own rate.
void HudBuild::DeckNow() {
	auto* e = HudKit::El("build-now");
	if (e == nullptr) return;
	const auto sel = M::Selection();
	const auto producers = Producers();
	int unit = !producers.empty() ? producers.front() : sel.size() == 1 ? sel.front() : 0;
	if (unit == 0)                                // several builders: the first that is at work
		for (size_t i = 0; i < std::min(sel.size(), LOOK) && unit == 0; ++i) if (U::Building(L, sel[i])) unit = sel[i];
	const auto now = unit != 0 ? U::Building(L, unit) : std::nullopt;
	const auto* def = now ? U::Of(L, *now) : nullptr;
	std::string rml;
	float share = 0.0f;
	const bool paused = unit != 0 && Paused(unit);
	const auto* next = def == nullptr && producers.empty() && unit != 0 && !paused ? FirstOrder(unit) : nullptr;
	if (next != nullptr) {                        // on its way to the site
		job = {};
		rml = "<div class=\"npic\">" + Image(next, ICON, true) + "</div><div class=\"nname\"><div>" + Esc(HudData::UnitName(next->name, next->title)) + "</div></div><span class=\"ntime\">--:--</span>";
	} else if (def == nullptr) {
		job = {};
		const auto orders = producers.empty() && unit != 0 ? U::Orders(L, unit, 1) : std::vector<U::Order>{};
		// an empty factory: the queue beside this says "Queue empty", the card says "Idle"
		const char* word = paused ? "Paused" : unit != 0 && ReadHudUpgrade(unit) ? "Upgrading" : !producers.empty() && Runs(producers.front()).empty() ? "" : orders.empty() ? "Idle" : orders.front().id == GUARD ? "Assisting" : "Not building";
		rml = std::string("<div class=\"nidle\">") + word + "</div>";
	} else {
		share = M::Unit(L, *now).build;
		const float at = HudKit::Now();
		if (job.unit != *now) job = {*now, share, at, 0.0f};
		else if (at - job.at >= SAMPLE) {
			job.rate = (share - job.share) / (at - job.at);
			job.share = share;
			job.at = at;
		}
		const float own = def->buildTime > 0.0f ? BuilderRate(unit) / def->buildTime : 0.0f;
		const float rate = job.rate > 0.0f ? job.rate : own;
		std::string left = "--:--";
		if (rate > 0.0f && !Paused(unit)) {
			const int s = static_cast<int>(std::ceil((1.0f - share) / rate));
			left = Fmt("%d:%02d", s / 60, s % 60);
		}
		rml = "<div class=\"npic\">" + Image(def, ICON, true) + "</div><div class=\"nname\"><div>" + Esc(HudData::UnitName(def->name, def->title)) + "</div></div><span class=\"ntime\">" + left
			+ "</span><div class=\"progress\"><div class=\"progress-fill\" id=\"bn-prog\"></div></div>";
	}
	if (lastNow != rml || e->GetFirstChild() == nullptr) {
		lastNow = rml;
		e->SetInnerRML(rml);
	}
	if (auto* bar = HudKit::El("bn-prog")) HudKit::Style(*bar, "width", Fmt("%d%%", static_cast<int>(std::floor(100.0f * share))));   // DESIGN: percent
}

} // namespace KT1
