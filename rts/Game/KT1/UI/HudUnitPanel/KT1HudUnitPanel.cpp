/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05: the unit card, its bands, the order bar's placing and the hover label (code/LuaUI/Widgets/hud_unitpanel.lua). Step
// argument: the bands' segments. The widget answers "key" (an
// action's first key).

#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudIcons.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitPanelReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <iterator>

namespace KT1 {
namespace {

namespace P = Core::HudUnitPanel;
namespace K = Core::HudKit;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Esc;
using HudKit::Class;
using HudKit::Text;

constexpr char NAME[] = "HudUnitPanel";
constexpr char OWNER[] = "data-kt1-hud-unit-panel";
constexpr char DOT[] = " \xC2\xB7 ";
constexpr std::array<const char*, 3> BAND_NAMES{"hp", "sh", "job"};
constexpr std::array<const char*, 2> SECTORS{"sec-unit", "sec-state"};
constexpr float REFRESH = 0.25f;          // DESIGN: seconds, as the Lua
constexpr size_t PREFIX = 4;              // DESIGN: the length of "key:"

std::string Short(float value) {
	if (value >= 10000.0f) return HudKit::Number(value / 1000.0f, "%.1f") + "K";   // DESIGN: five digits shorten
	return K::Whole(value);
}

class HudUnitPanel final: public HudKit::Panel {
public:
	HudUnitPanel(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_unitpanel.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-40, {   // DESIGN: the widget's layer
			{"lua", "unitpanel", ""},
			{"take", "unitpanelbands", ""},
			{"on", "selection", "selection"},
			{"on", "layout", "layout"},
			{"on", "hidden", "hidden"},
			{"on", "ring2", "ring2"},
			{"api", "hudUnitPanel.Hint", "hint"},
			{"api", "hudUnitPanel.Lead", "lead"},
			{"api", "hudUnitPanel.RefreshEpoch", "epoch"},
			{"api", "hudUnitPanel.Band", "band"},
		}};
	}
	void Attach() override {
		// events bubble from the tile's icon to the grid; RmlUi fires mouseout before the next mouseover
		On("orders-grid", "mouseover", [this](const Rml::Dictionary&) { Hint(); });
		On("orders-grid", "mouseout", [this](const Rml::Dictionary&) { SetHint(std::nullopt); });
	}
	void Taken() override {
		shownSig.reset();
		lastVeteran.reset();
		hint.reset();
		alt.reset();
		keys.clear();
		since = REFRESH;
		segments = 0;                     // the bands are built again
		lastTiles.reset();
		if (auto* card = HudKit::El("ucard")) card->SetAttribute(OWNER, true);
	}
	void Released() override {
		if (auto* card = HudKit::El("ucard")) card->RemoveAttribute(OWNER);
	}

	void Update(float dt) override {
		const int now = ArgNil(0) ? wanted : static_cast<int>(ArgNumber(0));
		if (now != segments) {
			segments = now;
			BuildBands();
		}
		const bool held = U::Keys().alt;
		if (held != alt) {
			alt = held;
			Class("hud", "alt-keys", held);
		}
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		const auto selection = M::Selection();
		const auto sig = Signature(selection);
		if (sig != shownSig) {
			shownSig = sig;
			Card(selection);
		}
		// something else may have shown the card since
		if (const auto* card = HudKit::El("ucard"); card != nullptr && sig.empty() && !card->IsClassSet("hidden")) Show("ucard", false);
		PlaceTiles(false);
		Condition(selection);
		++epoch;
	}

	int Event(const std::string& name) override {
		if (name == "selection" || name == "layout") {
			shownSig.reset();
			since = REFRESH;
			SetHint(std::nullopt);
		} else if (name == "hidden") SetHint(std::nullopt);
		else if (name == "ring2") PlaceTiles(true);
		else if (name == "segments") wanted = static_cast<int>(ArgNumber(0));
		else if (name == "answer") Answer();
		else if (name == "lead") {
			if (lead) lua_pushnumber(L, *lead); else lua_pushnil(L);
			return 1;
		} else if (name == "hint") {
			if (hint) lua_pushlstring(L, hint->data(), hint->size()); else lua_pushnil(L);
			return 1;
		} else if (name == "epoch") {
			lua_pushnumber(L, epoch);
			return 1;
		} else if (name == "band") {
			const auto id = ArgString(0);
			for (size_t i = 0; i < BAND_NAMES.size(); ++i) {
				if (id != BAND_NAMES[i] || lit[i] < 0) continue;
				lua_pushnumber(L, lit[i]);
				return 1;
			}
		}
		return 0;
	}

private:
	// the card's markup depends on the lead and on one, one kind or mixed
	std::string Signature(const std::vector<int>& selection) const {
		if (selection.empty()) return {};
		const auto* first = U::Of(L, selection.front());
		const bool mixed = std::any_of(selection.begin() + 1, selection.end(), [&](int u) { return U::Of(L, u) != first; });
		return std::to_string(selection.front()) + (mixed ? ":mix" : selection.size() > 1 ? ":many" : ":one");
	}

	void Card(const std::vector<int>& selection) {
		const auto* def = selection.empty() ? nullptr : U::Of(L, selection.front());
		Show("ucard", def != nullptr);
		Class("bands", "hidden", def == nullptr);
		lead.reset();
		lastVeteran.reset();
		if (def == nullptr) {
			if (auto* card = HudKit::El("ucard")) card->SetInnerRML("");
			return;
		}
		lead = selection.front();
		const auto picture = "unitpics/" + def->name + ".png";
		if (U::FileExists(picture)) Draw("<img class=\"face pic\" src=\"../../" + picture + "\"/>");
		else {
			constexpr int ICON = 72;      // DESIGN: dp, the card's icon
			const auto lex = HudIcons::OfUnit(*lead, ICON);
			Draw(lex.empty() ? HudIcons::Image(def->id, "class=\"face\"") : lex);
		}
	}
	void Answer() {
		const auto key = ArgString(0);
		const auto kind = key.substr(0, PREFIX), what = key.substr(std::min(PREFIX, key.size()));
		if (kind == "key:") {
			const auto bound = ArgString(1);
			keys[what] = bound;
			if (hintAction == what) SetHint(bound.empty() ? hintName : hintName + "  " + bound);
		}
	}
	void Draw(const std::string& face) {
		auto* card = HudKit::El("ucard");
		const auto selection = M::Selection();
		const auto* def = lead ? U::Of(L, *lead) : nullptr;
		if (card == nullptr || def == nullptr) return;
		auto name = HudData::UnitText(def->name, "name");
		if (name.empty()) name = def->title;
		if (const auto given = U::GivenName(*lead); !given.empty() && selection.size() == 1) name = given;
		auto kind = HudData::UnitText(def->name, "class");
		std::vector<const U::Def*> kinds;
		for (const int u: selection) if (const auto* d = U::Of(L, u); d != nullptr && std::find(kinds.begin(), kinds.end(), d) == kinds.end()) kinds.push_back(d);
		if (kinds.size() > 1) kind = "Lead: " + std::exchange(name, "Mixed selection");
		card->SetInnerRML("<div class=\"uc-port\">" + face + "</div><div class=\"uc-cut\"></div>"
			+ (selection.size() > 1 ? "<div class=\"uc-cnt\" id=\"uc-cnt\"></div>" : "") + "<div class=\"uc-name\">" + Esc(name)
			+ "</div><div class=\"uc-st\"><span class=\"uc-cls\" id=\"uc-cls\">" + (kind.empty() ? std::string() : Esc(kind) + DOT)
			+ "</span><span id=\"uc-state\"></span><span class=\"an\" id=\"uc-nums\"></span></div><div class=\"uc-rate\" id=\"uc-rate\"></div>"
			"<div class=\"uc-ord\" id=\"uc-ord\"></div>" + (selection.size() == 1 ? "<div id=\"uc-vet\"></div>" : ""));
		lastVeteran.reset();
		Condition(selection);
	}

	void BuildBands() {
		auto* bands = HudKit::El("bands");
		if (bands == nullptr || segments <= 0) return;
		lit.fill(-1);
		std::string rml;
		for (const char* name: BAND_NAMES) {
			rml += std::string("<div class=\"band hidden\" id=\"band-") + name + "\">";
			for (int k = 1; k <= segments; ++k) rml += "<div class=\"bs" + std::to_string(k) + "\"></div>";
			rml += "</div>";
		}
		bands->SetInnerRML(rml);
	}
	void Band(size_t i, int on) {
		auto* band = HudKit::El(std::string("band-") + BAND_NAMES[i]);
		if (band == nullptr || band->GetNumChildren() != segments) return;
		lit[i] = on;
		band->SetClass("hidden", on < 0);
		for (int k = 0; on >= 0 && k < segments; ++k) band->GetChild(k)->SetClass("f", k < on);
	}

	void Condition(const std::vector<int>& selection) {
		if (!lead || selection.empty() || HudKit::El("uc-nums") == nullptr) return;
		const auto facts = ReadHudUnitPanel(L, *lead);
		if (!facts) return;
		const auto c = P::Read(facts->selection, facts->activity, segments);
		std::string numbers = std::string(DOT) + "HP " + Short(facts->selection.hp) + "/" + Short(facts->selection.maxHp);
		if (c.lit[1] >= 0) numbers += std::string(DOT) + "SH " + Short(facts->selection.shield);
		if (const auto* d = U::Of(L, *lead); d != nullptr && selection.size() == 1) {   // leaf 18-158: the tank
			if (const float tank = d->Number("spc_fuel_capacity").value_or(0.0f); tank > 0.0f)
				numbers += std::string(DOT) + "FUEL " + std::to_string(static_cast<int>(100.0f * std::clamp(U::Rule(*lead, "spc_fuel").value_or(tank) / tank, 0.0f, 1.0f))) + "%";
		}
		if (c.jobPercent) numbers += std::string(DOT) + "JOB " + std::to_string(*c.jobPercent) + "%";
		Text("uc-nums", numbers);
		Text("uc-state", Esc(c.state));
		if (selection.size() > 1) Text("uc-cnt", "x" + std::to_string(selection.size()));
		for (size_t i = 0; i < BAND_NAMES.size(); ++i) Band(i, c.lit[i]);
		Class("band-hp", "bad", c.critical);
		if (auto* shield = HudKit::El("band-sh"); shield != nullptr && c.lit[1] >= 0)
			shield->SetProperty("opacity", c.dimShield ? "0.4" : "1");   // DESIGN (2026-10-30 shields review)
		const auto* def = U::Of(L, *lead);
		if (selection.size() != 1 || def == nullptr) {
			Text("uc-rate", "");
			Text("uc-ord", "");
			return;
		}
		Text("uc-rate", K::RateLine(*def));
		OrderLine();
		auto section = K::VeteranSection({U::Rule(*lead, "vet_level").value_or(0.0f), U::Rule(*lead, "vet_xp").value_or(0.0f),
			U::Rule(*lead, "vet_prev").value_or(0.0f), U::Rule(*lead, "vet_next")});
		auto* e = HudKit::El("uc-vet");
		if (e == nullptr || section == lastVeteran) return;
		e->SetInnerRML(section);
		lastVeteran = std::move(section);
	}
	void OrderLine() const {                  // the current order with its icon
		const auto orders = U::ShownOrders(L, *lead, 1);
		if (orders.empty()) {
			Text("uc-ord", "Idle");
			return;
		}
		const auto& o = orders.front();
		bool assist = false;
		if (o.id == U::CMD_GUARD_ID && !o.params.empty()) {
			const auto* target = U::Of(L, static_cast<int>(o.params.front()));
			assist = target != nullptr && target->buildSpeed > 0.0f;
		}
		if (const auto* named = K::NamedOrder(o.id, assist)) Text("uc-ord", K::OrderIcon(*named) + named->label);
		else if (o.id < 0) {
			const auto* built = U::Find(-o.id);
			Text("uc-ord", "Build " + Esc(built == nullptr ? "#" + std::to_string(-o.id) : built->title));
		} else {
			const auto name = U::CommandName(o.id);
			Text("uc-ord", Esc(name.empty() ? "Order " + std::to_string(o.id) : name));
		}
	}

	// the tiles the selection adds, after the basic set (Unit, then State); force: the controllers rewrote their tiles
	void PlaceTiles(bool force) {
		auto* panel = HudKit::El("orders");
		auto* grid = HudKit::El("orders-grid");
		std::vector<Rml::Element*> tiles;
		std::string sig;
		if (panel != nullptr && grid != nullptr && !panel->IsClassSet("hidden") && !panel->IsClassSet("ghost")) {
			for (const char* sector: SECTORS) for (int i = 0; i < grid->GetNumChildren(); ++i) {
				auto* e = grid->GetChild(i);
				if (!e->IsClassSet("r2t") || !e->IsClassSet(sector)) continue;
				tiles.push_back(e);
				sig += e->GetId() + ",";
			}
		}
		if (!force && sig == lastTiles) return;
		lastTiles = sig;
		int at = 0;
		for (auto* e: tiles) {
			e->SetProperty("left", std::to_string(P::TileLeft(at++)) + "dp");
			e->SetClass("pl", true);
		}
		if (panel == nullptr) return;
		const auto box = P::Box(at);
		panel->SetProperty("width", std::to_string(box.width) + "dp");
		panel->SetProperty("margin-left", std::to_string(box.marginLeft) + "dp");
	}

	// the hovered tile's name and its first key
	void Hint() {
		if (ProfileIs("tooltips", false)) return SetHint(std::nullopt);
		for (auto* e = HudKit::Hover(); e != nullptr && e->GetId() != "orders-grid"; e = e->GetParentNode()) {
			const auto name = e->GetAttribute<Rml::String>("data-name", "");
			if (name.empty()) continue;
			if (e->IsClassSet("r2t") && !e->IsClassSet("pl")) break;   // a tile that did not fit
			const auto action = e->GetAttribute<Rml::String>("data-action", "");
			hintName = name;
			const auto known = keys.find(action);
			SetHint(known != keys.end() && !known->second.empty() ? name + "  " + known->second : name);
			hintAction = action;
			if (!action.empty()) Call("WG.hudNative.Ask", {std::string(NAME), "key:" + action, std::string("key"), std::string(action)});
			return;
		}
		SetHint(std::nullopt);
	}
	void SetHint(const std::optional<std::string>& text) {
		if (!text) hintAction.clear();
		if (text == hint) return;
		hint = text;
		auto* e = HudKit::El("arc-hint");
		if (e == nullptr) return;
		e->SetInnerRML(text ? Esc(*text) : std::string());
		e->SetClass("hidden", !text);
	}

	std::array<int, 3> lit{-1, -1, -1};   // lit segments a band; -1: hidden
	std::map<std::string, std::string> keys;
	std::optional<std::string> shownSig, lastVeteran, lastTiles, hint;
	std::string hintName, hintAction;
	std::optional<int> lead;
	std::optional<bool> alt;
	int segments = 0, wanted = 0, epoch = 0;
	float since = REFRESH;
};

} // namespace

KT1_REGISTER_SYSTEM(HudUnitPanel, 8010, HudUnitPanel)

} // namespace KT1
