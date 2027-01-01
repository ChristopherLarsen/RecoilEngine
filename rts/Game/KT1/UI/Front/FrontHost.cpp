/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontHost.h"
#include "FrontLaunch.h"
#include "FrontLoading.h"

#include "Game/KT1/Core/Front/Script.h"
#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Rml/Backends/RmlUi_Backend.h"

#include <algorithm>
#include <ctime>

namespace KT1::Front {
namespace {

class Listener final: public Rml::EventListener {
public:
	explicit Listener(std::function<void(Rml::Event&)> f): fn(std::make_shared<std::function<void(Rml::Event&)>>(std::move(f))) {}
	void ProcessEvent(Rml::Event& event) override {
		const auto run = fn;            // the handler may replace the markup and this listener with it
		(*run)(event);
	}
	void OnDetach(Rml::Element*) override { delete this; }

private:
	std::shared_ptr<std::function<void(Rml::Event&)>> fn;
};

std::string Div(const char* base, const std::string& cls, const std::string& id, const std::string& text) {
	return std::string("<div class=\"") + base + (cls.empty() ? "" : " " + cls) + "\" id=\"" + id + "\">" + Esc(text) + "</div>";
}

// The in-game document normally sits behind the HUD. While the game
// menu is open its last buttons and scrollbar must also take the mouse.
void LayoutMenu(const Host& host, bool show) {
	if (!host.overlay) return;
	auto* box = host.El(host.ids.dialog);
	if (box == nullptr) return;
	box->SetScrollTop(0);
	if (show) {
		box->SetProperty("max-height", "88%");   // fe.rcss puts #ig-dialog.menu at 12%
		box->SetProperty("overflow-y", "auto");
		box->SetProperty("overflow-x", "hidden");
		host.Document()->PullToFront();
	} else {
		box->RemoveProperty("max-height");
		box->RemoveProperty("overflow-y");
		box->RemoveProperty("overflow-x");
		host.Document()->PushToBack();
	}
}

} // namespace

std::string T(const std::string& key, const Args& args) { return HudData::T(key, args); }
std::string TE(const std::string& key, const Args& args) { return Esc(T(key, args)); }
std::string Esc(const std::string& text) { return Core::HudKit::Esc(text); }
std::string Button(const std::string& id, const std::string& text, const std::string& cls) { return Div("dbtn", cls, id, text); }
std::string MenuButton(const std::string& id, const std::string& text, const std::string& cls) { return Div("fe-mbtn", cls, id, text); }
std::string TabButton(const std::string& id, const std::string& text, bool current) { return Div("tab", current ? "current" : "", id, text); }
std::string Head(const std::string& text) { return "<div class=\"fe-head\">" + Esc(text) + "</div>"; }
std::string Stepper(const std::string& id, const std::string& label, const std::string& value) {
	return "<div class=\"fe-row narrow\"><div class=\"fe-label\">" + Esc(label) + "</div><div class=\"obtn-s\" id=\"" + id + "-dn\">&lt;</div><div class=\"fe-value\">"
		+ Esc(value) + "</div><div class=\"obtn-s\" id=\"" + id + "-up\">&gt;</div></div>";
}

void Listen(Rml::Element* element, const char* event, std::function<void(Rml::Event&)> fn) {
	if (element != nullptr) element->AddEventListener(event, new Listener(std::move(fn)), false);
}
void OnClick(Rml::Element* element, Fn fn) {
	Listen(element, "click", [run = std::move(fn)](Rml::Event&) { run(); });
}

void Pane::Step(const std::string& element, const std::function<void(int)>& fn) {
	On(element + "-dn", [fn] { fn(-1); });
	On(element + "-up", [fn] { fn(1); });
}
void Pane::Html(const std::string& markup) {
	auto handlers = std::exchange(pending, {});
	auto* element = host.El(id);
	if (element == nullptr) return;
	const float keep = element->GetScrollTop();
	element->SetInnerRML(markup);
	for (auto& [target, fn]: handlers) OnClick(host.El(target), std::move(fn));
	element->SetScrollTop(keep);
}
void Pane::Clear() {
	pending.clear();
	if (auto* element = host.El(id)) element->SetInnerRML("");
}

bool Host::Attach() {
	auto* context = RmlGui::GetContext("hud");
	auto* found = context == nullptr ? nullptr : context->GetDocument(ids.body);
	if (found == nullptr) return false;
	document = found->GetObserverPtr();
	profile = Value::Table();
	lobbyBadge = T("lobby.badge_direct");
	lobbyText = T("lobby.status_direct");
	data.Load();
	Listen(El(ids.modal), "click", [this](Rml::Event& e) {
		const auto* at = e.GetTargetElement();
		if (open && dialog.outside && at != nullptr && at->GetId() == ids.modal) Close();
	});
	return true;
}
void Host::Detach() {
	document.reset();
	asks.clear();
	dialog = {};
	open = false;
	toast = 0.0f;
	focused.clear();
}
Rml::ElementDocument* Host::Document() const {
	// the document is closed by whoever opened it
	return document ? static_cast<Rml::ElementDocument*>(document.get()) : nullptr;
}
Rml::Element* Host::El(const std::string& id) const {
	auto* d = Document();
	return d == nullptr ? nullptr : d->GetElementById(id);
}
void Host::Class(const std::string& id, const char* name, bool on) const {
	if (auto* e = El(id)) e->SetClass(name, on);
}

void Host::Open(Dialog d) {
	std::string markup = "<div class=\"dlg-title\">" + Esc(d.title) + "</div>";
	if (!d.text.empty()) markup += "<div class=\"fe-dlg-text\">" + Esc(d.text) + "</div>";
	markup += d.html;
	if (!d.menu) markup += "<div class=\"dlg-buttons\">";
	constexpr size_t ROOM = 14;            // DESIGN: the rows of full height a 1080 dp screen has room for
	const char* small = d.buttons.size() > ROOM ? " small" : "";
	for (size_t i = 0; i < d.buttons.size(); ++i) {
		const auto& b = d.buttons[i];
		const auto id = std::string(ids.dialog) + "-b" + std::to_string(i + 1);
		const std::string cls = b.primary ? "primary" : "";
		markup += d.menu ? MenuButton(id, b.label, cls + small + (b.disabled ? " disabled" : "")) : Button(id, b.label, cls);
		if (!b.disabled) box.On(id, [this, b] { Press(b); });
	}
	if (!d.menu) markup += "</div>";
	box.Html(markup);
	Class(ids.dialog, "wide", d.wide);
	Class(ids.dialog, "menu", d.menu);
	if (dialog.menu || d.menu) LayoutMenu(*this, d.menu);   // a new dialog can replace the menu directly
	Class(ids.modal, "hidden", false);
	dialog = std::move(d);
	open = true;
}
void Host::Close() {
	if (!open) return;
	open = false;
	const auto closed = std::exchange(dialog, {});
	Class(ids.modal, "hidden", true);
	if (closed.menu) LayoutMenu(*this, false);
	box.Clear();
	if (closed.onClose) closed.onClose();
}
bool Host::DialogCancels() const {
	return open && std::any_of(dialog.buttons.begin(), dialog.buttons.end(), [](const DialogButton& b) { return b.cancel && !b.disabled; });
}
void Host::Press(const DialogButton& b) {
	if (b.before && !b.before()) return;
	Close();
	if (b.fn) b.fn();
}
// Enter runs the primary button, Esc the cancel button; an open dialog takes every key
bool Host::DialogKey(int key) {
	if (!open) return false;
	const DialogButton* primary = nullptr;
	const DialogButton* cancel = nullptr;
	for (const auto& b: dialog.buttons) {
		if (b.disabled) continue;
		if (b.primary) primary = &b;
		if (b.cancel) cancel = &b;
	}
	if (key == Key::ENTER && primary != nullptr) Press(DialogButton(*primary));
	else if (key == Key::ESC) {
		const Fn fn = cancel == nullptr ? Fn() : cancel->fn;
		Close();
		if (fn) fn();
	}
	return true;
}
void Host::Confirm(const std::string& title, const std::string& text, const std::string& yes, Fn fn) {
	Dialog d;
	d.title = title;
	d.text = text;
	d.buttons.push_back({.label = yes, .primary = true, .fn = std::move(fn)});
	d.buttons.push_back({.label = T("dlg.cancel"), .cancel = true});
	Open(std::move(d));
}

void Host::Toast(const std::string& text, float seconds) {
	auto* e = El(ids.toast);
	if (e == nullptr) return;
	e->SetInnerRML(Esc(text));
	e->SetClass("hidden", false);
	toast = seconds;
}
void Host::Tick(float dt) {
	if (toast <= 0.0f) return;
	toast -= dt;
	if (toast <= 0.0f) Class(ids.toast, "hidden", true);
}

void Host::TextField(const std::string& id, std::function<void(const std::string&)> change) {
	auto* input = El(id);
	if (input == nullptr) return;
	Listen(input, "focus", [this, id](Rml::Event& e) {
		focused = id;
		Ask("focus", {Value(true)});
		if (auto* row = e.GetCurrentElement()->GetParentNode()) row->SetClass("focus", true);
	});
	Listen(input, "blur", [this](Rml::Event& e) {
		focused.clear();
		Ask("focus", {Value(false)});
		if (auto* row = e.GetCurrentElement()->GetParentNode()) row->SetClass("focus", false);
	});
	Listen(input, "change", [run = std::move(change)](Rml::Event& e) { run(e.GetCurrentElement()->GetAttribute<Rml::String>("value", "")); });
}
void Host::TextInput(const std::string& id, const std::string& value, std::function<void(const std::string&)> change) {
	if (auto* input = El(id)) input->SetAttribute("value", value);
	TextField(id, std::move(change));
}
void Host::BlurText() {
	if (auto* e = focused.empty() ? nullptr : El(focused)) e->Blur();
}

void Host::Remember(const std::string& key, const Value& value) {
	profile.Set(Value(key), value);
	Ask("remember", {Value(key), value});
}
std::string Host::Folder(const char* option, const char* key) const {
	const auto given = HudMatch::ModOption(option);
	return given.empty() ? Recall(key).Str() : given;
}
void Host::RememberFolders() {
	const auto folder = Folder("setup_writedir", "writedir");
	if (folder.empty()) return;
	Remember("writedir", Value(folder));
	Remember("config", Value(Folder("setup_config", "config")));
}
void Host::Restart(const std::string& kind, const std::string& textKey, const std::string& script) {
	if (Launch::Restart(kind, T(textKey), script)) return;
	std::string args = "--isolation";
	auto folder = Folder("setup_writedir", "writedir"), config = Folder("setup_config", "config");
	if (kind == "replay" && folder.empty()) {      // started outside the front end: the folders the replay named
		folder = HudMatch::Config("KardashevReplayWriteDir");
		if (const auto f = HudMatch::Config("KardashevReplayConfig"); !f.empty()) config = f;
	}
	if (!folder.empty()) args += " --write-dir \"" + folder + "\"";
	if (!config.empty()) args += " --config \"" + config + "\"";
	Ask("restart", {Value(kind), Value(T(textKey)), Value(args), Value(script)});
}
void Host::Quit() { if (!Launch::Quit()) Ask("quit"); }
void Host::Join(const Value& join) {
	RememberFolders();
	Value entry = join;
	entry.Set("at", Value::Float(static_cast<float>(std::time(nullptr))));
	Remember("lastJoin", entry);
	const auto& catalog = data.Catalog();
	if (!catalog.maps.empty() && !Folder().empty()) {
		const auto side = catalog.sides.empty() ? std::string() : catalog.sides.front();
		FrontLoading::JoinReturn(Core::Front::MenuScript(catalog.maps.front().name, side, Folder(), ConfigFile(), Facts::MenuScript()));
	}
	Restart("join", "app.joining", Core::Front::JoinScript(join.At("hostIP").Str(), join.At("port").Text(), join.At("name").Str(), join.At("password").Str()));
}

} // namespace KT1::Front
