/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The help screen: controls, concepts, units, with a search (code/LuaUI/Widgets/hud_help.lua). Ready while the native input
// layer has the key map. The widget hands over the unit texts' game values.

#include "Game/KT1/Core/HudHelp/Help.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"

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
			if (!ArgNil(0)) section = ArgString(0);
			query = ArgString(1);
			Render();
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
		const auto rows = Rows();
		std::string rml;
		for (size_t i = 0; i < std::min(rows.size(), MAX_ROWS); ++i)
			rml += "<div class=\"hrow\"><span class=\"hterm\">" + Esc(rows[i].term) + "</span> <span class=\"hkeys\">" + Esc(rows[i].text) + "</span></div>";
		if (rows.empty()) rml = "<div class=\"hrow\">Nothing found.</div>";
		if (rows.size() > MAX_ROWS) rml += "<div class=\"hrow\">" + std::to_string(rows.size() - MAX_ROWS) + " more; refine the search.</div>";
		if (auto* list = HudKit::El("help-list")) list->SetInnerRML(rml);
		for (const char* tab: TABS) HudKit::Class(std::string("help-tab-") + tab, "on", section == tab);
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
	Core::HudKit::UnitValues values;
};

} // namespace

KT1_REGISTER_SYSTEM(HudHelp, 8080, HudHelp)

} // namespace KT1
