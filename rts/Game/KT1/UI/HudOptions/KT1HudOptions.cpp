/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The options dialog (code/LuaUI/Widgets/hud_options.lua). The widget hands over the tabs and the rows of the option table with
// their values' texts; the dialog edits a copy until Apply or Confirm.

#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"

#include <algorithm>

namespace KT1 {
namespace {

using Core::HudKit::Esc;
using HudKit::Value;
constexpr char NAME[] = "HudOptions";

class HudOptions final: public HudKit::Panel {
public:
	HudOptions(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_options.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-20, {   // DESIGN: the widget's layer
			{"lua", "options", ""},
			{"take", "optionrows", ""},
			{"action", "options", "toggle", {"hudModal.Top"}},
			{"api", "hudOptions.Open", "open"},
			{"api", "hudOptions.Close", "close"},
			{"api", "hudOptions.Apply", "apply"},
		}};
	}
	void Attach() override {
		OnClick("opt-confirm", [this] {
			Apply();
			Close();
		});
		OnClick("opt-apply", [this] {
			Apply();
			Render();
		});
		OnClick("opt-cancel", [this] { Close(); });
		OnClick("opt-reset", [this] {
			for (auto& r: rows) r.copy = r.def;
			Apply();
			Close();
		});
		OnClick("backdrop", [this] { Call("WG.hudModal.CloseTop"); });
	}
	void Taken() override {
		rows.clear();
		tabs.clear();
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		enum Place { ID, TAB, LABEL, SESSION, DEFAULT, VALUES };                     // DESIGN: argument places
		if (name == "tabs") for (int i = 0; !ArgNil(i); ++i) tabs.push_back(ArgString(i));
		else if (name == "row") {
			Row r;
			r.id = ArgString(ID);
			r.tab = ArgString(TAB);
			r.label = ArgString(LABEL);
			r.session = ArgBool(SESSION);
			r.def = Arg(DEFAULT);
			for (int i = VALUES; !ArgNil(i + 1); i += 2) {                             // DESIGN: a value, its text
				r.values.push_back(Arg(i));
				r.texts.push_back(ArgString(i + 1));
			}
			rows.push_back(std::move(r));
		} else if (name == "session") {
			for (auto& r: rows) if (r.id == ArgString(0)) r.now = Arg(1);
		} else if (name == "toggle") {
			if (ArgString(0) == "options") Close();
			else Open();
		} else if (name == "open") Open();
		else if (name == "close") Close();
		else if (name == "apply") Apply();
		else if (name == "tab") {
			tab = ArgString(0);
			Render();
		}
		return 0;
	}

private:
	struct Row {
		std::string id, tab, label;
		bool session = false;
		Value def;
		std::vector<Value> values;
		std::vector<std::string> texts;
		Value copy, now;                  // now: a session row's value
	};

	Value Current(const Row& r) const {
		const auto v = r.session ? r.now : Profile(r.id.c_str());
		return std::holds_alternative<std::monostate>(v) ? r.def : v;
	}
	static size_t Index(const Row& r) {   // the last match; the first value without one
		size_t at = 0;
		for (size_t i = 0; i < r.values.size(); ++i) if (r.values[i] == r.copy) at = i;
		return at;
	}
	static std::string Show(const Row& r) {
		const size_t at = Index(r);
		if (at < r.values.size() && r.values[at] == r.copy) return r.texts[at];
		if (const auto* s = std::get_if<std::string>(&r.copy)) return *s;
		if (const auto* f = std::get_if<float>(&r.copy)) return HudKit::Number(*f, "%g");
		const auto* b = std::get_if<bool>(&r.copy);
		return b == nullptr ? "nil" : *b ? "On" : "Off";
	}
	// UI-T19: a layout preset sets the scales it stands for; the panels stay where they are (owner 2026-12-11)
	void ApplyLayout() {
		struct Preset { const char* name; float ui, icon; };
		constexpr Preset PRESETS[] = {{"classic", 100.0f, 1.0f}, {"compact", 75.0f, 1.0f}, {"large", 150.0f, 1.5f}};   // DESIGN: UI-T19
		for (const auto& l: rows) {
			const auto* name = std::get_if<std::string>(&l.copy);
			if (l.id != "layout" || name == nullptr || l.copy == Current(l)) continue;
			for (const auto& p: PRESETS) {
				if (*name != p.name) continue;
				for (auto& r: rows) {
					if (r.id == "uiscale") r.copy = p.ui;
					if (r.id == "iconscale") r.copy = p.icon;
				}
			}
		}
	}
	void Apply() {
		ApplyLayout();
		for (auto& r: rows) {
			if (std::holds_alternative<std::monostate>(r.copy) || r.copy == Current(r)) continue;
			const auto* number = std::get_if<float>(&r.copy);
			if (r.id == "uiscale") Call("WG.hud.SetScale", {r.copy});
			else if (r.session) {
				r.now = r.copy;
				Call("WG.hudDiag.Set", {r.id, r.copy});
			} else {
				SetProfile(r.id.c_str(), r.copy);
				if (r.id == "iconscale" && number != nullptr) Command("iconscaleui " + HudKit::Number(*number, "%.2f"));
				if (r.id == "iconswitch" && number != nullptr) Command("disticon " + HudKit::Number(*number, "%g"));
			}
		}
		Call("WG.hud.SaveProfile");
		Call("WG.hud.emit", {std::string("options")});
	}
	void Step(size_t i, int d) {
		auto& r = rows[i];
		const int last = static_cast<int>(r.values.size()) - 1;
		r.copy = r.values[std::max(0, std::min(last, static_cast<int>(Index(r)) + d))];
		Render();
	}
	void Render() {
		std::string t;
		for (const auto& name: tabs) t += "<div class=\"tab" + std::string(name == tab ? " current" : "") + "\" id=\"ot-" + name + "\">" + name + "</div>";
		if (auto* e = HudKit::El("opt-tabs")) e->SetInnerRML(t);
		for (const auto& name: tabs) {
			OnClick("ot-" + name, [this, name] {
				if (tab == name) return;
				tab = name;
				Render();
			});
		}
		std::string list;
		for (size_t i = 0; i < rows.size(); ++i) {
			if (rows[i].tab != tab) continue;
			const auto n = std::to_string(i + 1);
			list += "<div class=\"orow\"><div class=\"olabel\">" + Esc(rows[i].label) + "</div><div class=\"obtn-s\" id=\"op-" + n + "-dn\">&lt;</div><div class=\"ovalue\">"
				+ Esc(Show(rows[i])) + "</div><div class=\"obtn-s\" id=\"op-" + n + "-up\">&gt;</div></div>";
		}
		if (list.empty()) list = "<div class=\"ohead\">These settings come in a later build.</div>";
		if (auto* e = HudKit::El("opt-list")) e->SetInnerRML(list);
		for (size_t i = 0; i < rows.size(); ++i) {
			if (rows[i].tab != tab) continue;
			const auto id = "op-" + std::to_string(i + 1);
			OnClick(id + "-dn", [this, i] { Step(i, -1); });
			OnClick(id + "-up", [this, i] { Step(i, 1); });
		}
	}
	void Open() {
		for (auto& r: rows) r.copy = Current(r);
		tab = "Gameplay";
		Render();
		Call("WG.hudNative.OpenModal", {std::string(NAME), std::string("options"), std::string("close")});
	}
	void Close() { Call("WG.hudModal.Closed", {std::string("options")}); }

	std::vector<Row> rows;
	std::vector<std::string> tabs;
	std::string tab = "Gameplay";
};

} // namespace

KT1_REGISTER_SYSTEM(HudOptions, 8082, HudOptions)

} // namespace KT1
