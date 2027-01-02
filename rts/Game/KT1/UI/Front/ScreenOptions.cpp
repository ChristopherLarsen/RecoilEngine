/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The Options screen (code/LuaUI/frontend/screens/options.lua). It edits a copy: Confirm applies and closes, Apply applies and
// stays, Cancel drops the copy, Reset restores the defaults. A display change asks to be kept and reverts after a time.

#include "FrontScreens.h"
#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "FrontVideo.h"
#include "OptionRows.h"

#include "Game/KT1/Host/HudMatchReads.h"

#include <cmath>
#include <cstdio>

namespace KT1::Front {
namespace {

constexpr const char* TABS[] = {"Gameplay", "Interface", "Accessibility", "Camera", "Video", "Sound", "Controls", "Diagnostics"};
constexpr float REVERT_SECONDS = 15.0f;       // DESIGN (2026-10-25): placeholder
constexpr float TOAST = 2.5f;                 // DESIGN: dialogs.lua's

std::string BigButton(Theme& th, const char* id, const char* text, const char* cls = "cta") { return th.Btn(id, T(text), cls); }

class Options final: public Screen {
public:
	explicit Options(Host& h): host(h), th(h) {}

	void Enter() override {
		th.rerender = [this] { Render(); };
		th.Reset();
		Prepare();
		Render();
	}
	void Leave() override {
		// Direct navigation can leave the page without a button press or another timer tick.
		if (pending) {
			pending = leave = false;
			countdown = 0.0f;
			host.Close();
			Video::Write(before);
		}
		rows.clear();
	}
	void Update(float dt) override {
		th.Update();
		if (countdown <= 0.0f) return;
		countdown -= dt;
		if (countdown <= 0.0f) {
			host.Close();
			Revert();
			return;
		}
		if (auto* e = host.El("fe-countdown")) e->SetInnerRML(CountdownText());
	}
	bool Key(int key, bool shift) override {
		if (th.Key(key, shift)) return true;
		if (key != Key::ENTER) return false;
		Confirm();
		return true;
	}
	std::vector<Value> Call(const std::string& name, const std::vector<Value>& args) override {
		const std::string id = args.empty() ? std::string() : args[0].Str();
		const auto row = Index(id);
		if (name == "Prepare") Prepare();
		else if (name == "Render") Render();
		else if (name == "Tab") tab = id;
		else if (name == "Confirm") Confirm();
		else if (name == "Cancel") host.Back();
		else if (name == "Set" && row && args.size() > 1) {
			rows[*row].set(args[1]);
			if (id == "layout") LayoutScales(args[1], true);
		}
		else if (name == "Get" && row) return {rows[*row].get()};
		else if (name == "PendingValue" && row) return {copy[id]};
		else if (name == "Pending") return {Value(pending)};
		else if (name == "RowIndex" && row) return {Value(static_cast<int>(*row) + 1)};
		else if (name == "Focused" && !th.focus.empty()) return {Value(th.focus)};
		else if (name == "VideoRows") return {Rows("Video")};
		return {};
	}

private:
	void Prepare() {
		rows.clear();
		OutsideRows(host, "hud", rows);
		for (auto& r: VideoRows(host)) rows.push_back(std::move(r));
		OutsideRows(host, "sound", rows);
		Snapshot();
		changedRestart = false;
	}
	void Snapshot() {
		copy.clear();
		basePreset.clear();
		for (const auto& r: rows) copy[r.id] = r.get();
		DisplayChoices();
	}
	void DisplayChoices(const std::string& changed = {}) {
		const auto refresh = Index("v_refresh");
		const auto resolution = Index("v_res");
		if (!resolution || (!refresh && !Index("v_monitor"))) return;
		const auto displays = Video::Displays();
		const int monitor = copy["v_monitor"].Int(0);
		const std::string size = copy["v_res"].Str();
		if (changed != "v_res" && Index("v_monitor")) {
			int w = 0, h = 0;
			if (std::sscanf(size.c_str(), "%dx%d", &w, &h) != 2) return;
			if (changed == "v_monitor" && copy["v_display"].Str() == "Fullscreen") {
				const auto fit = displays.Plan("fullscreen", monitor, w, h);
				w = fit.box.w;
				h = fit.box.h;
				copy["v_res"] = Value(std::to_string(w) + "x" + std::to_string(h));
			}
			auto& values = rows[*resolution].values;
			values.clear();
			for (const auto& s: displays.Sizes(monitor, {w, h})) values.emplace_back(s);
		}
		if (!refresh) return;
		auto& values = rows[*refresh].values;
		values.clear();
		for (int hz: displays.Rates(monitor, copy["v_res"].Str())) values.emplace_back(hz);
		if (!changed.empty() && std::find(values.begin(), values.end(), copy["v_refresh"]) == values.end()) copy["v_refresh"] = Value(0);
	}
	std::optional<size_t> Index(const std::string& id) const {
		for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id == id) return i;
		return std::nullopt;
	}
	Value Rows(const std::string& of) const {
		Value out = Value::Table();
		int n = 0;
		for (const auto& r: rows) {
			if (r.tab != of) continue;
			Value row = Value::Table(), values = Value::Table();
			int k = 0;
			for (const auto& v: r.values) values.Set(Value(++k), v);
			row.Set(Value("id"), Value(r.id));
			row.Set(Value("label"), Value(r.label));
			row.Set(Value("values"), values);
			row.Set(Value("default"), r.def);
			out.Set(Value(++n), row);
		}
		return out;
	}

	void Apply() {
		bool any = false;
		DisplayChange change;
		bool display = false;
		// Applying a preset writes AA and texture detail before the loop reaches those rows.
		for (const auto& r: rows) if (r.restart && !(copy[r.id] == r.get())) changedRestart = true;
		// the display's rows are one change, made last
		for (auto& r: rows) {
			// Tuning a visible row after selecting a preset must retain its other settings (grass, lights, etc.).
			const Value v = r.id == "v_preset" && !basePreset.empty() ? Value(basePreset) : copy[r.id];
			if (r.id == "v_refresh" && copy["v_display"].Str() != "Fullscreen") continue;
			if (v.IsNil() || v == r.get()) continue;
			any = true;
			if (r.display) display = true;
			else r.set(v);
		}
		if (display) {
			before = Video::Capture();
			previousDisplay.clear();
			for (const auto& r: rows) if (r.display) previousDisplay[r.id] = r.get();
			change = {.mode = copy["v_display"].Str(), .size = copy["v_res"].Str(), .monitor = copy["v_monitor"].Int(0)};
			if (change.mode == "Fullscreen" && Index("v_refresh")) change.refresh = copy["v_refresh"].Int(0);
			ChangeDisplay(host, change);
		}
		if (any) Video::Presets().Chosen(Video::Hardware());
		if (display) AskKeep();
		host.Ask("optionsdone");
		host.Echo(std::string("options applied") + (any ? "" : " (no change)"));
	}
	std::string CountdownText() const { return TE("options.keep.countdown", One(std::to_string(static_cast<int>(std::ceil(countdown))))); }
	void AskKeep() {
		const auto given = HudMatch::ModOption("fe_revert_s");
		pending = true;
		countdown = given.empty() ? REVERT_SECONDS : static_cast<float>(std::atof(given.c_str()));
		if (!(countdown > 0.0f) || !std::isfinite(countdown)) countdown = REVERT_SECONDS;
		Dialog d;
		d.title = T("options.keep.title");
		d.html = "<div class=\"fe-dlg-text\" id=\"fe-countdown\">" + CountdownText() + "</div>";
		d.buttons.push_back({.label = T("options.keep.keep"), .primary = true, .fn = [this] {
			pending = false;
			countdown = 0.0f;
			host.Echo("display settings kept");
			if (!leave) { Snapshot(); Render(); }
			Done();
		}});
		d.buttons.push_back({.label = T("options.keep.revert"), .cancel = true, .fn = [this] { Revert(); }});
		host.Open(std::move(d));
	}
	void Revert() {
		Video::Write(before);
		if (!leave) {
			for (const auto& [key, value]: previousDisplay) copy[key] = value;
			DisplayChoices();
			Render();
		}
		host.Echo("display settings reverted");
		pending = false;
		countdown = 0.0f;
		Done();
	}
	void Done() {
		if (std::exchange(leave, false)) host.Back();
	}
	void Confirm() {
		Apply();
		if (pending) leave = true;
		else host.Back();
	}

	void LayoutScales(const Value& selection, bool applyNow) {
		const auto preset = Core::HudHost::LayoutPreset(selection.Str());
		if (!preset) return;
		const auto set = [&](const char* key, float scale) {
			if (const auto row = Index(key)) {
				copy[key] = Value::Float(scale);
				if (applyNow) rows[*row].set(copy[key]);
			}
		};
		set("uiscale", preset->ui);
		set("iconscale", preset->icon);
	}
	void Choose(size_t i, const Value& value) {
		const auto& r = rows[i];
		const bool changed = copy[r.id] != value;
		copy[r.id] = value;
		if (r.id == "layout" && changed) LayoutScales(value, false);
		if (r.id == "v_monitor" || r.id == "v_res" || r.id == "v_display") DisplayChoices(r.id);
		static constexpr const char* OF_PRESET[] = {"v_shadows", "v_aa", "v_tracks", "v_fx", "v_decals", "v_groundshade", "v_lod", "v_texture", "v_water", "v_shots", "v_fidelity"};
		for (const char* id: OF_PRESET) if (r.id == id) copy["v_preset"] = Value("Custom");
		if (!r.key.empty()) copy["v_preset"] = Value("Custom");
		// the rows a preset also sets follow it: a row left at its old value would undo the preset
		if (r.id == "v_preset") {
			basePreset = copy[r.id].Str() == "Custom" ? "" : copy[r.id].Str();
			if (!basePreset.empty()) for (const auto& [id, v]: FollowingRows(r.id, copy[r.id])) copy[id] = v;
		} else for (const auto& [id, v]: FollowingRows(r.id, value)) copy[id] = v;
		Render();
	}
	std::string Picker(size_t i) {
		const auto& r = rows[i];
		DropSpec d;
		d.values = r.values;
		d.cur = copy[r.id];
		d.wrap = false;
		d.show = [this, i](const Value& v) { return Shown(rows[i], v); };
		d.pick = [this, i](const Value& v) { Choose(i, v); };
		return "<div class=\"th-row op-row\">" + Label(r.id, r.label, r.restart ? T("options.next_start", One(r.label)) : r.label)
			+ "<div class=\"op-ctl\">" + th.Drop(host.screen, "op" + std::to_string(i + 1), std::move(d)) + "</div></div>";
	}
	// the name, with a circled i before it: a click on either says what the option does
	std::string Label(const std::string& id, const std::string& name, const std::string& text) {
		const auto info = OptionInfo(id);
		const auto at = "oi-" + id;
		if (!info.empty()) host.screen.On(at, [this, name, info] { Explain(name, info); });
		return "<div class=\"th-text op-label" + std::string(info.empty() ? "" : " info") + "\" id=\"" + at + "\"" + Core::HudHost::RowColour(id) + ">" + (info.empty() ? "" : InfoMark()) + Esc(text) + "</div>";
	}
	void Explain(const std::string& name, const std::string& info) {
		Dialog d;
		d.title = name;
		d.text = info;
		d.outside = true;
		d.buttons.push_back({.label = T("options.info.close"), .primary = true, .cancel = true});
		host.Open(std::move(d));
	}
	static std::string Shown(const OptionRow& r, const Value& v) {
		if (r.id == "palette") for (const char* k: {"match", "cbsafe", "protan", "deutan", "tritan"}) if (v == Value(k)) return T(std::string("options.access.palette_") + k);
		if (r.id == "textsize" && v == Value("normal")) return T("options.access.text_100");
		if (r.id == "textsize" && v == Value("large")) return T("options.access.text_115");
		if (r.id == "textsize" && v == Value("larger")) return T("options.access.text_130");
		return r.Text(v);
	}
	std::string ButtonRow(const char* label, const char* id, const char* text, Fn fn) {
		host.screen.On(id, std::move(fn));
		return "<div class=\"th-row op-row\">" + Label(id, T(label), T(label)) + "<div class=\"op-ctl op-btnctl\">" + th.Btn(id, T(text)) + "</div></div>";
	}
	static std::string Heading(const std::string& text) { return "<div class=\"op-head\"><span class=\"th-label op-headtext\">" + Esc(text) + "</span></div>"; }
	std::string Controls() {
		const auto run = [this](const char* action) { return [this, action] { host.Ask("action", {Value(action)}); }; };
		std::string t = Heading(T("options.keys.head")) + ButtonRow("options.keys.editor", "oc-keys", "options.keys.open", run("keyeditor"));
		t += ButtonRow("options.keys.preset", "oc-preset", "options.keys.restore", [this] {
			host.Confirm(T("options.keys.confirm_title"), T("options.keys.confirm_text"), T("options.keys.confirm_ok"), [this] {
				host.Ask("resetkeys");
				host.Toast(T("options.keys.restored"), TOAST);
			});
		});
		t += ButtonRow("options.keys.notify", "oc-notify", "options.keys.open", run("notify"));
		t += "<div class=\"th-help op-note\">" + TE("options.keys.note") + "</div>";
		if (host.overlay) return t;           // in a match there is no first-time setup to go to
		return t + Heading(T("options.first.head")) + ButtonRow("options.first.again", "oc-firstrun", "options.first.run", [this] {
			host.firstRunPage = 2;            // DESIGN: past the licences
			host.Go("firstrun");
		});
	}
	std::string List() {
		if (tab == "Controls") return Controls();
		std::string t;
		const auto hint = Video::Hint();
		if (tab == "Video" && !hint.empty()) t += "<div class=\"th-help op-note\" id=\"op-fpshint\">" + TE("options.video.fpshint", One(T("options.preset." + hint))) + "</div>";
		bool any = false;
		for (size_t i = 0; i < rows.size(); ++i) {
			if (rows[i].tab != tab) continue;
			if (rows[i].id == "v_refresh" && copy["v_display"].Str() != "Fullscreen") continue;
			any = true;
			if (!rows[i].head.empty()) t += Heading(rows[i].head);
			t += Picker(i);
		}
		return any ? t : t + Heading(T("options.empty"));
	}
	std::string Tabs() {
		std::string t;
		for (const std::string name: TABS) {
			t += th.Tab("ot-" + name, T("options.tab." + Core::Front::Lower(name)), name == tab);
			host.screen.On("ot-" + name, [this, name] {
				if (tab == name) return;
				tab = name;
				Render();
			});
		}
		return t;
	}
	void Buttons() {
		host.screen.On("op-confirm", [this] { Confirm(); });
		host.screen.On("op-apply", [this] { ApplyAndStay(); });
		host.screen.On("op-cancel", [this] { host.Back(); });
		host.screen.On("op-reset", [this] {
			host.Confirm(T("options.reset_title"), T("options.reset_text"), T("options.reset"), [this] {
				basePreset.clear();
				// the monitor and the size stay: no value suits every screen
				for (const auto& r: rows) if (r.id != "v_monitor" && r.id != "v_res") copy[r.id] = r.def;
				ApplyAndStay();
			});
		});
	}
	void ApplyAndStay() {
		Apply();
		Snapshot();
		Render();
	}
	// in a match the page is a bounded panel over a dimmed view of the game (owner 2026-10-28)
	void Render() {
		th.Begin();
		th.KeepScroll("fe-opt-list", tab);
		std::string t = host.overlay ? "<div class=\"th-scrim th\" id=\"op-root\"><div class=\"th-modal\">" : "<div class=\"th-screen th\" id=\"op-root\">";
		t += "<div class=\"op-headbar\"><span class=\"th-h1\">" + TE("options.title") + "</span><span class=\"th-brand op-brand\">" + TE("options.brand")
			+ "</span></div><div class=\"th-glass op-main\"><div class=\"th-tabs\">" + Tabs() + "</div><div class=\"op-list\" id=\"fe-opt-list\">";
		t += List();
		t += "</div><div class=\"th-warn op-msg\" id=\"op-msg\">" + (changedRestart ? TE("options.restart_note") : "") + "</div></div><div class=\"op-foot\">"
			+ BigButton(th, "op-reset", "options.reset") + "<div class=\"op-right\">";
		t += BigButton(th, "op-cancel", "options.cancel");
		t += BigButton(th, "op-apply", "options.apply");
		t += BigButton(th, "op-confirm", "options.confirm", "cta primary") + "</div></div>" + (host.overlay ? "</div>" : "") + Theme::Layer() + "</div>";
		Buttons();
		host.screen.Html(t);
		th.Apply();
	}

	Host& host;
	Theme th;
	std::string tab = "Gameplay", basePreset;
	std::vector<OptionRow> rows;
	std::map<std::string, Value> copy, previousDisplay;
	bool changedRestart = false, pending = false, leave = false;
	float countdown = 0.0f;
	Video::Keys before;
};

} // namespace

std::unique_ptr<Screen> MakeOptions(Host& host) { return std::make_unique<Options>(host); }

} // namespace KT1::Front
