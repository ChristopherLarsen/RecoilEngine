/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The options dialog (code/LuaUI/Widgets/hud_options.lua). The widget hands over the tabs and the rows of the option table with
// their values' texts; the dialog edits a copy until Apply or Confirm. The Video tab holds the front end's video rows (Front/OptionRows),
// less the display rows, which the game menu's Options page keeps or reverts.

#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/Front/FrontVideo.h"
#include "Game/KT1/UI/Front/OptionRows.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <memory>

namespace KT1 {
namespace {

using Core::HudKit::Esc;
using HudKit::Value;
constexpr char NAME[] = "HudOptions";
constexpr char VIDEO[] = "Video";

Value ToKit(const Front::Value& v) {
	switch (v.kind) {
		case Front::Value::Kind::Bool: return v.b;
		case Front::Value::Kind::Number: return v.n;
		case Front::Value::Kind::String: return v.s;
		default: return std::monostate{};
	}
}
Front::Value FromKit(const Value& v) {
	if (const auto* b = std::get_if<bool>(&v)) return Front::Value(*b);
	if (const auto* f = std::get_if<float>(&v)) return Front::Value::Float(*f);
	if (const auto* s = std::get_if<std::string>(&v)) return Front::Value(*s);
	return {};
}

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
		for (const char* id: {"opt-info-back", "opt-info-close"}) OnClick(id, [this] { Explain({}); });
	}
	void Taken() override {
		rows.clear();
		tabs.clear();
		video.clear();
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		enum Place { ID, TAB, LABEL, SESSION, DEFAULT, VALUES };                     // DESIGN: argument places
		if (name == "tabs") {
			for (int i = 0; !ArgNil(i); ++i) tabs.push_back(ArgString(i));
			tabs = Core::Front::TabsWithVideo(std::move(tabs));
		}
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
		else if (name == "close") {
			if (explaining) Explain({});   // Esc closes the explanation first
			else Close();
		}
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
		int video = -1;                   // the front end's video row
	};

	Value Current(const Row& r) const {
		if (r.video >= 0) return ToKit(video[r.video].get());
		const auto v = r.session ? r.now : Profile(Core::HudHost::OptionKey(r.id.c_str()));
		if (r.id == "uiscale" && std::holds_alternative<std::monostate>(v)) return Scale() * 100.0f;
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
	void Apply() {
		bool videoChanged = false;
		for (auto& r: rows) {
			if (std::holds_alternative<std::monostate>(r.copy) || r.copy == Current(r)) continue;
			const auto* number = std::get_if<float>(&r.copy);
			if (r.video >= 0) {
				video[r.video].set(FromKit(r.copy));
				videoChanged = true;
			} else if (r.id == "uiscale") Call("WG.hud.SetScale", {r.copy});
			else if (r.session) {
				r.now = r.copy;
				Call("WG.hudDiag.Set", {r.id, r.copy});
			} else {
				SetProfile(Core::HudHost::OptionKey(r.id.c_str()), r.copy);
				if (r.id == "iconscale" && number != nullptr) Command("iconscaleui " + HudKit::Number(*number, "%.2f"));
				if (r.id == "iconswitch" && number != nullptr) Command("disticon " + HudKit::Number(*number, "%g"));
			}
		}
		if (videoChanged) Front::Video::Presets().Chosen(Front::Video::Hardware());
		VideoAsks();
		Call("WG.hud.SaveProfile");
		Call("WG.hud.emit", {std::string("options")});
	}
	// the video rows, built again at each opening (the settings may have changed on the game menu's page)
	void VideoRows() {
		rows.erase(std::remove_if(rows.begin(), rows.end(), [](const Row& r) { return r.video >= 0; }), rows.end());
		video.clear();
		if (!front) front = std::make_unique<Front::Host>();
		for (auto& v: Front::VideoRows(*front)) if (Core::Front::HudVideoRow(v.id)) video.push_back(std::move(v));
		for (size_t i = 0; i < video.size(); ++i) {
			const auto& v = video[i];
			Row r;
			r.id = v.id;
			r.tab = VIDEO;
			r.label = v.restart ? v.label + " *" : v.label;   // DESIGN: takes effect at the next start
			r.def = ToKit(v.def);
			for (const auto& value: v.values) {
				r.values.push_back(ToKit(value));
				r.texts.push_back(v.Text(value));
			}
			r.video = static_cast<int>(i);
			rows.push_back(std::move(r));
		}
		VideoAsks();
	}
	void VideoAsks() {                    // what the video rows asked of the match
		if (!front) return;
		for (const auto& ask: front->Take()) {
			const auto arg = ask.args.empty() ? Value() : ToKit(ask.args[0]);
			if (ask.what == "groundshade") Call("WG.groundShade.SetLevel", {arg});
			else if (ask.what == "shadowdistance") Call("Spring.KT1.Zoom.SetShadowDistance", {arg});
			else if (ask.what == "echo" && !ask.args.empty()) LOG("[HudOptions] %s", ask.args[0].Str().c_str());
		}
	}
	void Step(size_t i, int d) {
		if (i >= rows.size() || rows[i].values.empty()) return;
		auto& r = rows[i];
		const int last = static_cast<int>(r.values.size()) - 1;
		const auto previous = r.copy;
		r.copy = r.values[std::max(0, std::min(last, static_cast<int>(Index(r)) + d))];
		if (r.id == "layout" && previous != r.copy) {
			const auto* name = std::get_if<std::string>(&r.copy);
			if (const auto preset = Core::HudHost::LayoutPreset(name == nullptr ? "" : *name)) {
				for (auto& row: rows) {
					if (row.id == "uiscale") row.copy = preset->ui;
					if (row.id == "iconscale") row.copy = preset->icon;
				}
			}
		}
		if (r.video >= 0 && previous != r.copy)
			for (const auto& [id, v]: Front::FollowingRows(r.id, FromKit(r.copy)))
				for (auto& row: rows) if (row.video >= 0 && row.id == id) row.copy = ToKit(v);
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
			const bool info = !Front::OptionInfo(rows[i].id).empty();
			list += "<div class=\"orow\"><div class=\"olabel" + std::string(info ? " info" : "") + "\" id=\"oi-" + n + "\"" + Core::HudHost::RowColour(rows[i].id) + ">" + (info ? Front::InfoMark() : "") + Esc(rows[i].label) + "</div><div class=\"obtn-s\" id=\"op-" + n + "-dn\">&lt;</div><div class=\"ovalue\">"
				+ Esc(Show(rows[i])) + "</div><div class=\"obtn-s\" id=\"op-" + n + "-up\">&gt;</div></div>";
		}
		if (list.empty()) list = "<div class=\"ohead\">These settings come in a later build.</div>";
		if (auto* e = HudKit::El("opt-list")) e->SetInnerRML(list);
		for (size_t i = 0; i < rows.size(); ++i) {
			if (rows[i].tab != tab) continue;
			const auto id = "op-" + std::to_string(i + 1);
			OnClick(id + "-dn", [this, i] { Step(i, -1); });
			OnClick(id + "-up", [this, i] { Step(i, 1); });
			if (!Front::OptionInfo(rows[i].id).empty()) OnClick("oi-" + std::to_string(i + 1), [this, i] { if (i < rows.size()) Explain(rows[i].label, Front::OptionInfo(rows[i].id)); });
		}
	}
	void Explain(const std::string& name, const std::string& info = {}) {   // no name: closed
		explaining = !name.empty();
		if (explaining) {
			HudKit::Text("opt-info-name", Esc(name));
			HudKit::Text("opt-info-text", Esc(info));
			HudKit::Text("opt-info-close", Front::TE("options.info.close"));
		}
		for (const char* id: {"opt-info-back", "opt-info"}) HudKit::Class(id, "hidden", !explaining);
	}
	void Open() {
		VideoRows();
		for (auto& r: rows) r.copy = Current(r);
		tab = "Gameplay";
		Render();
		Call("WG.hudNative.OpenModal", {std::string(NAME), std::string("options"), std::string("close")});
	}
	void Close() {
		Explain({});
		Call("WG.hudModal.Closed", {std::string("options")});
	}

	std::vector<Row> rows;
	std::vector<std::string> tabs;
	std::string tab = "Gameplay";
	bool explaining = false;
	std::unique_ptr<Front::Host> front;   // the video rows' host: no document, only their asks
	std::vector<Front::OptionRow> video;
};

} // namespace

KT1_REGISTER_SYSTEM(HudOptions, 8082, HudOptions)

} // namespace KT1
