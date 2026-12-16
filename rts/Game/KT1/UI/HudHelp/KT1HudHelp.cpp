/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The help screen: controls, concepts, units, with a search (code/LuaUI/Widgets/hud_help.lua). Ready while the native input
// layer has the key map. The widget hands over the unit texts' game values.

#include "Game/KT1/Core/HudHelp/Help.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace H = Core::HudHelp;
namespace U = HudUnits;
using Core::HudKit::Esc;

constexpr char NAME[] = "HudHelp";
constexpr size_t MAX_ROWS = 200;          // PLACEHOLDER
constexpr const char* TABS[] = {"controls", "concepts", "units"};

class HudHelp final: public HudKit::Panel {
public:
	HudHelp(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_help.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-21, {   // DESIGN: the widget's layer
			{"take", "help", ""},
			{"action", "help", "toggle", {"hudModal.Top"}},
			{"api", "hudHelp.Open", "open"},
			{"api", "hudHelp.Close", "close"},
			{"api", "hudHelp.Show", "show"},
		}};
	}
	bool Ready() const override { return HudActions::Live(); }
	void Attach() override {
		for (const char* tab: TABS) {
			OnClick(std::string("help-tab-") + tab, [this, tab] {
				section = tab;
				Render();
			});
		}
		OnClick("help-close", [this] { Close(); });
		On("help-search", "change", [this](const Rml::Dictionary& d) {
			query = Rml::Get(d, "value", Rml::String());
			Render();
		});
		On("help-search", "focus", [this](const Rml::Dictionary&) { Call("WG.hudNative.TextFocus", {std::string("help-search")}); });
		On("help-search", "blur", [this](const Rml::Dictionary&) { Call("WG.hudNative.TextFocus"); });
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "values") values = {ArgNumber(0), ArgBool(1)};
		else if (name == "toggle") {
			if (ArgString(0) == "help") Close();
			else Open();
		} else if (name == "open") Open();
		else if (name == "close") Close();
		else if (name == "show") {
			if (!ArgNil(0)) {
				const auto requested = ArgString(0);
				for (const auto* tab: TABS) if (requested == tab) section = tab;
			}
			query = ArgString(1);
			if (auto* search = HudKit::El("help-search")) search->SetAttribute("value", query);
			Render();
			// WG.hudHelp.Show returns all matches, even when the list is capped.
			lua_createtable(L, static_cast<int>(rows.size()), 0);
			int index = 0;
			for (const auto& row: rows) {
				lua_createtable(L, 0, 2);
				lua_pushlstring(L, row.term.data(), row.term.size());
				lua_setfield(L, -2, "term");
				lua_pushlstring(L, row.text.data(), row.text.size());
				lua_setfield(L, -2, "text");
				lua_rawseti(L, -2, ++index);
			}
			return 1;
		}
		return 0;
	}

private:
	std::vector<H::Row> Rows() const {
		std::vector<H::Row> out;
		const auto add = [&](H::Row row) { if (H::Matches(query, row.search)) out.push_back(std::move(row)); };
		if (section == TABS[0]) {
			const auto& map = HudActions::Map();
			for (const auto& a: map.actions) add(H::Control(a, map.KeysOf(a), HudMatch::Config("HudRingScheme") != "0"));
		} else if (section == TABS[1]) {
			for (const auto& g: H::GLOSSARY) add({g.term, g.text, std::string(g.term) + " " + g.text});
		} else {
			for (int id = 1; id <= U::Count(); ++id) {
				const auto* d = U::Find(id);
				if (auto row = d == nullptr ? std::nullopt : H::Unit(*d, values)) add(std::move(*row));
			}
			std::stable_sort(out.begin(), out.end(), [](const H::Row& a, const H::Row& b) { return a.term < b.term; });
		}
		return out;
	}
	void Render() {
		rows = Rows();
		Results(0.0f);
		for (const char* tab: TABS) HudKit::Class(std::string("help-tab-") + tab, "on", section == tab);
	}
	void Results(float scroll) {
		auto* list = HudKit::El("help-list");
		if (!list) return;
		const auto count = std::min(rows.size(), MAX_ROWS);
		std::string rml;
		for (size_t i = 0; i < count; ++i)
			rml += "<div id=\"help-row-" + std::to_string(i) + "\" class=\"hrow\" tip=\"Double-click for details\"><span class=\"hterm\">"
				+ Esc(rows[i].term) + "</span> <span class=\"hkeys\">" + Esc(rows[i].text) + "</span></div>";
		if (rows.empty()) rml = "<div class=\"hrow\">Nothing found.</div>";
		if (rows.size() > MAX_ROWS) rml += "<div class=\"hrow\">" + std::to_string(rows.size() - MAX_ROWS) + " more; refine the search.</div>";
		list->SetInnerRML(rml);
		list->SetScrollTop(scroll);
		for (size_t i = 0; i < count; ++i)
			On("help-row-" + std::to_string(i), "dblclick", [this, i](const Rml::Dictionary&) { Details(i); });
	}
	void Details(size_t index) {
		auto* list = HudKit::El("help-list");
		if (!list || index >= rows.size()) return;
		const auto& row = rows[index];
		const float scroll = list->GetScrollTop();
		std::string rml = "<div id=\"help-back\" class=\"dbtn\">Back to list</div>"
			"<div class=\"hrow hterm\" style=\"font-size: 18dp;\">" + Esc(row.term) + "</div>";
		if (!row.detail.empty()) rml += "<div class=\"hrow\">" + Esc(row.detail) + "</div>";
		rml += "<div class=\"hrow hkeys\" style=\"clear: both;\">" + Esc(row.text) + "</div>";
		list->SetInnerRML(rml);
		list->SetScrollTop(0.0f);
		OnClick("help-back", [this, scroll] { Results(scroll); });
	}
	void Open() {
		if (hidden) return;
		Render();
		Call("WG.hudNative.OpenModal", {std::string(NAME), std::string("help"), std::string("close")});
	}
	void Close() {
		Call("WG.hudNative.TextFocus");
		Call("WG.hudModal.Closed", {std::string("help")});
	}

	std::string section = TABS[0], query;
	std::vector<H::Row> rows;
	Core::HudKit::UnitValues values;
};

} // namespace

KT1_REGISTER_SYSTEM(HudHelp, 8080, HudHelp)

} // namespace KT1
