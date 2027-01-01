/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the document the screens draw in, their panes, dialogs and toast (code/LuaUI/frontend/lib/ui.lua, dialogs.lua),
// the profile values they keep, and what they ask of the router ("asks", taken by Host::Take).
// A click runs at once, as it did in Lua; nothing here calls Lua.

#ifndef KT1_UI_FRONT_HOST_H
#define KT1_UI_FRONT_HOST_H

#include "FrontData.h"

#include <RmlUi/Core.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Front {

using Core::Front::Value;
using Fn = std::function<void()>;
using Args = Core::HudKit::TextArgs;

// SDL 1 and SDL 2 key codes
struct Key {
	static constexpr int TAB = 9, ENTER = 13, ESC = 27, SPACE = 32;
	static bool Up(int k) { return k == 0x40000052 || k == 273; }
	static bool Down(int k) { return k == 0x40000051 || k == 274; }
	static bool Left(int k) { return k == 0x40000050 || k == 276; }
	static bool Right(int k) { return k == 0x4000004F || k == 275; }
};
// where a front end's KeyPress door gives its values: a HUD dialog on top, a text field, Shift, then the call-in's own. The
// modifiers' table takes no place: HudDriver's Arguments spreads a table, and this one has no list part
struct Place {
	static constexpr int TOP = 0, FIELD = 1, SHIFT = 2, KEY = 3, REPEAT = 4, SCAN = 7;   // DESIGN: 5 the key's label, 6 unused
};

std::string T(const std::string& key, const Args& args = {});
std::string TE(const std::string& key, const Args& args = {});   // escaped for markup
std::string Esc(const std::string& text);
inline Args One(const std::string& a) { return {{"1", a}}; }
inline Args Two(const std::string& a, const std::string& b) { return {{"1", a}, {"2", b}}; }
std::string Button(const std::string& id, const std::string& text, const std::string& cls = {});
std::string MenuButton(const std::string& id, const std::string& text, const std::string& cls = {});
std::string TabButton(const std::string& id, const std::string& text, bool current);
std::string Head(const std::string& text);
std::string Stepper(const std::string& id, const std::string& label, const std::string& value);

void Listen(Rml::Element* element, const char* event, std::function<void(Rml::Event&)> fn);
void OnClick(Rml::Element* element, Fn fn);

class Host;

// one element whose markup a screen replaces; On queues a handler for an element of the markup about to be set
class Pane {
public:
	Pane(Host& h, std::string element): host(h), id(std::move(element)) {}
	void On(const std::string& element, Fn fn) { pending.emplace_back(element, std::move(fn)); }
	void Step(const std::string& element, const std::function<void(int)>& fn);   // a stepper's arrows: -1, 1
	void Html(const std::string& markup);
	void Clear();

private:
	Host& host;
	std::string id;
	std::vector<std::pair<std::string, Fn>> pending;
};

struct DialogButton {
	std::string label;
	bool primary = false, cancel = false, disabled = false;
	Fn fn;
	std::function<bool()> before;       // false: the dialog stays
};
struct Dialog {
	std::string title, text, html;
	bool wide = false, menu = false;
	bool outside = false;               // a click beside it closes it
	std::vector<DialogButton> buttons;
	Fn onClose;
};

struct Ask {
	std::string what;                   // go, back, restart, quit, remember, echo, focus
	std::vector<Value> args;
};

class Screen {
public:
	virtual ~Screen() = default;
	virtual void Enter() = 0;
	virtual void Leave() {}
	virtual void Update(float) {}
	virtual void Background(float) {}    // another screen is up
	virtual bool Key(int, bool) { return false; }
	// named access for the Lua screens and the test drivers
	virtual std::vector<Value> Call(const std::string&, const std::vector<Value>&) { return {}; }
};

struct HostIds {
	const char* body = "fe-body";
	const char* screen = "fe-screen";
	const char* dialog = "fe-dialog";
	const char* modal = "fe-modal";
	const char* toast = "fe-toast";
};

class Host {
public:
	explicit Host(const HostIds& i = {}): ids(i), screen(*this, i.screen), box(*this, i.dialog) {}

	const HostIds ids;
	bool Attach();                      // the open document of the context "hud"
	void Detach();
	Rml::ElementDocument* Document() const;
	Rml::Element* El(const std::string& id) const;
	void Class(const std::string& id, const char* name, bool on) const;

	Pane screen, box;
	Facts data;

	void TextInput(const std::string& id, const std::string& value, std::function<void(const std::string&)> change);

	void Open(Dialog d);
	void Close();
	void CloseMenu() { if (open && dialog.menu) Close(); }
	bool DialogOpen() const { return open; }
	bool DialogCancels() const;         // the open dialog has a cancel button
	float ToastLeft() const { return toast; }
	bool DialogKey(int key);
	void Confirm(const std::string& title, const std::string& text, const std::string& yes, Fn fn);
	void Toast(const std::string& text, float seconds);
	void Tick(float dt);
	void TextField(const std::string& id, std::function<void(const std::string&)> change);
	void BlurText();
	bool TextFocused() const { return !focused.empty(); }   // before the queued focus notice reaches WG

	void Ask(std::string what, std::vector<Value> args = {}) { asks.push_back({std::move(what), std::move(args)}); }
	std::vector<Front::Ask> Take() { return std::exchange(asks, {}); }
	void Go(const std::string& name) { Ask("go", {Value(name)}); }
	void Back() { Ask("back"); }
	void Echo(const std::string& line) { Ask("echo", {Value(line)}); }
	void Restart(const std::string& kind, const std::string& textKey, const std::string& script);
	void Quit();
	void Join(const Value& join);

	Value profile = Value::Table();     // the front end's part of the HUD profile
	const Value& Recall(const std::string& key) const { return profile.At(Value(key)); }
	void Remember(const std::string& key, const Value& value);
	void RememberFolders();
	std::string Folder() const { return Folder("setup_writedir", "writedir"); }        // the write folder, empty: not known
	std::string ConfigFile() const { return Folder("setup_config", "config"); }
	std::string InFolder(const std::string& file) const { return Folder().empty() ? file : Folder() + "/" + file; }

	Value outside = Value::Table();     // the HUD's and the sound's option rows, the HUD's scale
	bool overlay = false;               // over a running match
	int firstRunPage = 0;               // the page the first run opens at; 0: its own choice
	bool roomHost = false;              // we host a lobby room that is waiting
	std::string togetherFile, togetherPath;   // a replay that room is to watch together (25-013)

	std::string lobbyClass = "warn", lobbyBadge, lobbyText;   // the lobby's state on the menu

private:
	std::string Folder(const char* option, const char* key) const;
	void Press(const DialogButton& b);

	Rml::ObserverPtr<Rml::Element> document;
	std::vector<Front::Ask> asks;
	Dialog dialog;
	bool open = false;
	float toast = 0.0f;
	std::string focused;                // the text field with the keyboard
};

} // namespace KT1::Front

#endif
