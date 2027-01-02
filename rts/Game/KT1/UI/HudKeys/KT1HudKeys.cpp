/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The key-binding editor (code/LuaUI/Widgets/hud_options.lua). Ready while the native input layer has the key map; its changes
// go through WG.actions, which forwards them there, and the captured key comes back as an event.

#include "Game/KT1/Core/HudHelp/Help.h"
#include "Game/KT1/Core/Input/CatExpr.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <iterator>
#include <set>

namespace KT1 {
namespace {

namespace H = Core::HudHelp;
using Core::HudKit::Esc;

constexpr char NAME[] = "HudKeys";
constexpr const char* CATS[] = {"Orders", "Production", "Build", "Selection", "Groups", "Interface"};

class HudKeys final: public HudKit::Panel {
public:
	HudKeys(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_options.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-20, {   // DESIGN: the widget's layer
			{"action", "keyeditor", "toggle", {"hudModal.Top"}},
			{"api", "hudOptions.OpenKeys", "open"},
			{"api", "hudOptions.CloseKeys", "close"},
			{"api", "hudOptions.Search", "search"},
			{"api", "hudOptions.ConflictsOnly", "conflicts"},
			{"api", "hudOptions.PromptText", "prompt"},
		}};
	}
	bool Ready() const override { return HudActions::Live(); }
	void Attach() override {
		OnClick("ke-close", [this] { Close(); });
		OnClick("ke-preset", [this] {     // UIA-123: only a confirm replaces the edits
			Prompt("The Standard preset replaces all your key edits. <span class=\"ksmall\" id=\"ke-pyes\">Apply preset</span>"
				"<span class=\"ksmall\" id=\"ke-pno\">Keep my keys</span>");
			OnClick("ke-pyes", [this] {
				Change("WG.actions.ResetKeys");
			});
			OnClick("ke-pno", [this] { Prompt(""); });
		});
		OnClick("ke-hotbuild", [this] {   // port 17-098: the reference's hot-build layout, same confirm
			Prompt("The Hotbuild preset replaces all your key edits. <span class=\"ksmall\" id=\"ke-hyes\">Apply preset</span>"
				"<span class=\"ksmall\" id=\"ke-hno\">Keep my keys</span>");
			OnClick("ke-hyes", [this] {
				Change("WG.actions.ApplyPreset", {std::string("hotbuild")});
			});
			OnClick("ke-hno", [this] { Prompt(""); });
		});
		On("ke-search", "change", [this](const Rml::Dictionary& d) {
			if (Rml::Get(d, "linebreak", false)) {
				if (open) Close();
				return;
			}
			query = Rml::Get(d, "value", Rml::String());
			Render();
		});
		On("ke-search", "focus", [this](const Rml::Dictionary&) { if (open) Call("WG.hudNative.TextFocus", {std::string("ke-search")}); });
		On("ke-search", "blur", [this](const Rml::Dictionary&) { if (open) Call("WG.hudNative.TextFocus"); });
		OnClick("ke-conf", [this] {
			conflicts = !conflicts;
			HudKit::Class("ke-conf", "on", conflicts);
			Render();
		});
		// port 17-098: the reference's alternative layout (input_actions [preset.alternative]), behind the same confirm as the
		// Standard preset; WG.actions.ApplyPreset puts it over Standard as the player's key edits
		OnClick("ke-alternative", [this] {
			Prompt("The Alternative preset replaces all your key edits. <span class=\"ksmall\" id=\"ke-ayes\">Apply preset</span>"
				"<span class=\"ksmall\" id=\"ke-ano\">Keep my keys</span>");
			OnClick("ke-ayes", [this] {
				Change("WG.actions.ApplyPreset", {std::string("alternative")});
			});
			OnClick("ke-ano", [this] { Prompt(""); });
		});
	}
	void Update(float) override {
		if (!open || !assigning.empty() || HudKit::El("ke-category") != nullptr) return;   // the category's own field has the keys
		if (auto* e = HudKit::El("ke-search"); e != nullptr && !e->IsPseudoClassSet("focus")) e->Focus();
	}
	int Event(const std::string& name) override {
		if (name == "toggle") {
			if (ArgString(0) == "keyeditor") Close();
			else Open();
		} else if (name == "open") Open();
		else if (name == "close") Close();
		else if (name == "search") {
			query = ArgString(0);
			Render();
		} else if (name == "conflicts") {
			conflicts = ArgBool(0);
			Render();
		} else if (name == "assign") Assign(ArgString(0));
		else if (name == "captured") Captured(ArgString(0));
		else if (name == "render") Render();
		else if (name == "prompt") {
			const auto* e = HudKit::El("ke-prompt");
			const std::string rml = e == nullptr ? std::string() : e->GetInnerRML();
			lua_pushstring(L, rml.c_str());
			return 1;
		}
		return 0;
	}

private:
	void Prompt(const std::string& rml) {
		if (auto* field = HudKit::El("ke-category")) field->Blur();
		if (!assigning.empty()) {
			assigning.clear();
			Call("WG.actions.Capture");
		}
		if (auto* e = HudKit::El("ke-prompt")) {
			if (rml.empty()) e->RemoveProperty("height");
			else e->SetProperty("height", "auto");   // a reset may name several conflicting actions
			e->SetInnerRML(rml);
		}
	}
	// a change of the key map, then the list again
	void Change(const char* path, const std::vector<HudKit::Value>& args = {}) {
		Prompt("");
		Call(path, args);
		Call("WG.hudNative.Send", {std::string(NAME), std::string("render")});
	}
	void SetKeys(const std::string& id, const std::string& spec = {}) {
		std::vector<HudKit::Value> args{id};
		if (!spec.empty()) args.emplace_back(spec);
		Change("WG.hudNative.SetKeys", args);
	}
	void EditCategory(const std::string& key) {
		Prompt("<input type=\"text\" id=\"ke-category\" maxlength=\"120\" style=\"width: 55%;\" /> "
			"<span class=\"ksmall\" id=\"ke-savecat\">Save</span> <span class=\"ksmall\" id=\"ke-nocat\">Cancel</span>"
			"<div id=\"ke-cathint\">Try ENGINEER +idle +nearest +zoom or AIR +inview -TRANSPORTATION. Clear to disable.</div>");
		auto* field = HudKit::El("ke-category");
		if (!field) return;
		field->SetAttribute("value", ProfileString(key.c_str()));
		const auto save = [this, key] {
			auto* input = HudKit::El("ke-category");
			if (!input) return;
			const auto value = Core::HudKit::Trim(input->GetAttribute<Rml::String>("value", ""));
			if (!value.empty() && !Core::Input::ParseCatExpr(value).valid) {
				HudKit::Text("ke-cathint", "Unknown category or modifier. Try ENGINEER +idle +inview.");
				return;
			}
			input->Blur();
			SetProfile(key.c_str(), value);
			Call("WG.hud.SaveProfile");
			Prompt("");
			Render();
		};
		On("ke-category", "focus", [this](const Rml::Dictionary&) { Call("WG.hudNative.TextFocus", {std::string("ke-category")}); });
		On("ke-category", "blur", [this](const Rml::Dictionary&) { Call("WG.hudNative.TextFocus"); });
		On("ke-category", "change", [save](const Rml::Dictionary& d) { if (Rml::Get(d, "linebreak", false)) save(); });
		OnClick("ke-savecat", save);
		OnClick("ke-nocat", [this] { Prompt(""); });
		field->Focus();
	}
	void Assign(const std::string& id) {
		const auto* a = HudActions::Map().Find(id);
		Prompt("Press the new key for " + Esc(a == nullptr ? id : a->desc) + " (Esc cancels)");
		if (auto* e = HudKit::El("ke-search")) e->Blur();
		assigning = id;
		Call("WG.hudNative.Capture", {std::string(NAME), std::string("captured")});
	}
	void Captured(const std::string& spec) {
		const auto id = assigning;
		assigning.clear();
		if (spec.empty()) Prompt("");
		else if (!id.empty()) Confirm(id, spec);
	}
	// UI-624, UI-GAP-018 R5/R7: reset can reclaim several keys, including keys taken by a preset.
	void Confirm(const std::string& id, const std::string& spec = {}) {
		const auto& map = HudActions::Map();
		const auto* a = map.Find(id);
		if (a == nullptr) return;
		const bool reset = spec.empty();
		const auto clashes = map.Conflicts(id, reset ? a->keys : Core::HudActions::Specs{spec});
		if (reset && clashes.empty()) return Change("WG.actions.ResetKeys", {id});
		const bool swap = !reset && clashes.size() == 1 && map.KeysOf(*clashes.front().owner).size() == 1;
		std::string message;
		if (clashes.empty()) message = "Assign " + Esc(Core::HudKit::PrettyKey(spec)) + " to " + Esc(a->desc) + "?";
		for (const auto& [key, other]: clashes)
			message += Esc(Core::HudKit::PrettyKey(key)) + " is used by " + Esc(other->desc) + " (" + Esc(other->cat.empty() ? "Interface" : other->cat) + "). ";
		Prompt(message + "<span class=\"ksmall\" id=\"ke-yes\">" + (clashes.empty() ? "Assign" : "Replace") + "</span>"
			+ (swap ? "<span class=\"ksmall\" id=\"ke-swap\">Swap</span>" : "") + "<span class=\"ksmall\" id=\"ke-no\">Cancel</span>");
		if (swap) {
			OnClick("ke-swap", [this, id, with = clashes.front().owner->id] {
				Change("WG.actions.Swap", {id, with});
			});
		}
		OnClick("ke-yes", [this, id, spec] {
			if (spec.empty()) Change("WG.actions.ResetKeys", {id});
			else SetKeys(id, spec);
		});
		OnClick("ke-no", [this] { Prompt(""); });
	}
	void Render() {
		const auto& map = HudActions::Map();
		std::set<std::string> shared;
		for (const auto& d: map.Duplicates()) shared.insert(d.ids.begin(), d.ids.end());
		std::string rml;
		// UI-GAP-018 R1: an explicit key has displaced a queued variant. Keep this separate from duplicate rows.
		if (query.empty() && !conflicts) {
			for (const auto& t: map.TwinConflicts()) {
				const auto* owner = map.Find(t.owner);
				const auto* order = map.Find(t.twinOf);
				if (owner == nullptr || order == nullptr) continue;
				rml += "<div>" + Esc(Core::HudKit::PrettyKey(t.spec)) + " stays with " + Esc(owner->desc)
					+ ". Queued " + Esc(order->desc) + " cannot use it.</div>";
			}
		}
		std::vector<std::string> ids;
		std::vector<std::string> cats(std::begin(CATS), std::end(CATS));   // then any other group, e.g. the special orders (17-110)
		for (const auto& a: map.actions)
			if (!a.cat.empty() && std::find(cats.begin(), cats.end(), a.cat) == cats.end()) cats.push_back(a.cat);
		for (const std::string& cat: cats) {
			int bound = 0, total = 0;
			std::string rows;
			for (const auto& a: map.actions) {
				if ((a.cat.empty() ? "Interface" : a.cat) != cat) continue;
				const auto& keys = map.KeysOf(a);
				++total;
				if (!keys.empty()) ++bound;
				const auto category = Core::Input::CategoryKey(a.id);
				const auto expr = category.empty() ? std::string() : ProfileString(category.c_str());
				if (!H::Matches(query, a.id + " " + a.desc + " " + expr + " " + cat + " " + H::Joined(keys, " ")) || (conflicts && !shared.contains(a.id))) continue;
				ids.push_back(a.id);
				const auto n = std::to_string(ids.size());
				rows += "<div class=\"krow" + std::string(shared.contains(a.id) ? " kconf" : "") + "\"><div class=\"kdesc\">" + Esc(a.desc)
					+ (category.empty() ? std::string() : " <span class=\"ksmall\" id=\"kc-" + n + "\">Edit</span> " + Esc(expr.size() > 22 ? expr.substr(0, 19) + "..." : expr))
					+ "</div><div class=\"kkeys\">"
					+ Esc(H::PrettyKeys(keys)) + "</div><div class=\"ksmall\" id=\"ka-" + n + "\">Assign</div><div class=\"ksmall\" id=\"ku-" + n
					+ "\">Unbind</div><div class=\"ksmall\" id=\"kr-" + n + "\">Default</div></div>";
			}
			if (!rows.empty() || (query.empty() && !conflicts))
				rml += "<div class=\"ohead\">" + cat + "  (" + std::to_string(bound) + " / " + std::to_string(total) + " bound)</div>";
			rml += rows;
		}
		auto* list = HudKit::El("ke-list");
		if (list == nullptr) return;
		const float scroll = list->GetScrollTop();
		list->SetInnerRML(rml);
		list->SetScrollTop(scroll);
		for (size_t i = 0; i < ids.size(); ++i) {
			const auto n = std::to_string(i + 1);
			const auto id = ids[i];
			if (const auto key = Core::Input::CategoryKey(id); !key.empty())
				OnClick("kc-" + n, [this, key] { EditCategory(key); });
			OnClick("ka-" + n, [this, id] { Assign(id); });
			OnClick("ku-" + n, [this, id] { SetKeys(id); });
			OnClick("kr-" + n, [this, id] { Confirm(id); });
		}
	}
	void Open() {
		Render();
		open = true;
		Call("WG.hudNative.OpenModal", {std::string(NAME), std::string("keyeditor"), std::string("close")});
	}
	void Close() {
		open = false;
		if (auto* e = HudKit::El("ke-search")) e->Blur();
		Call("WG.hudNative.TextFocus");
		Prompt("");
		Call("WG.hudModal.Closed", {std::string("keyeditor")});
	}

	std::string query, assigning;
	bool conflicts = false, open = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudKeys, 8083, HudKeys)

} // namespace KT1
