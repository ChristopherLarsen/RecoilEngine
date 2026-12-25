/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: the base of the native HUD panels (LUA-FREE U02 to U08; game-build docs/engine/rules/hudpanels.md).
//
// A native panel writes the same document (LuaUI/hud/hud.rml in the RmlUi context "hud") the Lua panel wrote. Its widget's
// call-ins reach it, at the widget's layer, as one call each (HudDriver.cpp):
//   Spring.KT1.<Name>.Step(hud, dt, ...)      -> true; nothing when the panel is off
//   Spring.KT1.<Name>.Event(hud, name, ...)   -> true, results...; nothing when the panel is off
//   Spring.KT1.<Name>.Release()               the panel is off again
// hud is WG.hud: the panel reads hud.hidden and hud.profile from it, and writes profile values, inside these calls only.
// A native panel never calls Lua: what it needs from HUD parts that are still Lua is an effect, "WG.hud.show" and its arguments,
// which the driver runs in order right after the call.
//   Spring.KT1.<Name>.Doors()                 -> { layer = n, file = the widget's, { kind, name, event, pass... }, ... }: what
// reaches the panel from outside the document. The driver stands in for the widget at its layer:
//   api        WG.<name>(...) is the event, its results returned      action   the action <name> raises the event
//   callin     the widget call-in <name>, the first result returned   on       the HUD's own event <name> (WG.hud.on)
//   intercept  the input layer asks the event first                   start    once, when the widgets start
//   step       pass is the Step's arguments                    lua      a function of LuaUI/lib/hud_native_data.lua, at the start
//   take       the still-Lua data of LuaUI/lib/hud_native_data.lua, when the panel takes over
//   global     LuaUI's global <name>(...) is the event            flag       the widget's field <name> is true
//   shutdown   <name> is a command sent when LuaUI ends; without a name the event is raised then
// pass: WG paths read for the event's first arguments (a function is called, a table is true; "#path" counts a list, "=text" is the text itself); list tables among the caller's
// arguments are spread.
// Clicks and other document events are queued and handled at the start of the next Step (the same frame: input comes
// before the widgets' Update); they are dropped while the panel is off.

#ifndef KT1_HOST_HUD_KIT_H
#define KT1_HOST_HUD_KIT_H

#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/KT1Rule.h"

#include <RmlUi/Core.h>

#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

struct lua_State;

namespace KT1::HudKit {

struct Table;
using Value = std::variant<std::monostate, bool, float, std::string, std::shared_ptr<Table>>;
struct Table { std::map<std::string, Value> fields; };

struct Rect { float x, y, width, height; };   // GL pixels, origin bottom-left (hud.Rect)

// what outlives the panel: the listeners in the document hold it
struct Bus {
	bool live = false;
	std::vector<std::function<void()>> queue;
};

Rml::ElementDocument* Document();
Rml::Element* El(const std::string& id);
void Text(const std::string& id, const std::string& rml);              // hud.text: set when it differs
void Text(Rml::Element& element, const std::string& rml);
// The document lays itself out (or rebuilds the element's picture) again on every set, also of an equal value: these set a
// property or attribute only when it differs from the one the element was given.
void Style(Rml::Element& element, const char* property, const std::string& value);
void Attribute(Rml::Element& element, const char* name, const std::string& value);
void Class(const std::string& id, const char* name, bool on);          // hud.class: a missing element is skipped
// UI24: a folding bar's items stand `px` sideways (0: in place) and the bar clips them; its arrow stays and draws over them
void Slide(const std::string& bar, const std::string& arrow, float px);
std::optional<Rect> PanelRect(const std::string& id);                  // hud.Rect without the hidden test
struct Size { float width, height; };
Size ViewSize();                                                       // Spring.GetViewGeometry
bool OverHud();                                                        // RmlUi.IsMouseInteracting
bool HudAtPointer();                                                   // the same, read at the pointer: true while a button is held
Rml::Element* Hover();                                                 // hud.ctx.hover_element
float DpRatio();                                                       // hud.ctx.dp_ratio, 1 without a context
float Now();                                                           // seconds of wall time (Spring.GetTimer)
std::string Number(float value, const char* format);                   // Lua's own string.format of one number

struct Door {
	const char* kind;
	const char* name;
	const char* event = "";
	std::vector<const char*> pass = {};
};
struct Entry { int layer = 0; std::vector<Door> doors = {}; };   // layer: the widget's

using Effect = std::pair<std::string, std::vector<Value>>;   // "WG.hud.show", its arguments

class Panel: public Rule {
public:
	explicit Panel(const RuleInfo& info): Rule(info), bus(std::make_shared<Bus>()) {}
	~Panel() override { bus->live = false; }
	void PushLua(lua_State* L) final;

	// every panel is unsynced, off by default and stateless
	static RuleInfo PanelInfo(const char* name, const char* replaces);

	// called by the bridge (HudKit.cpp)
	int DoStep(lua_State* L);
	int DoEvent(lua_State* L);
	int DoDoors(lua_State* L) const;
	void DoRelease();

	// for the driver (HudDriver.cpp)
	std::vector<Effect> TakeEffects() { return std::exchange(effects, {}); }   // what the last call asks of other HUD parts
	Entry ItsDoors() const { return Doors(); }
	std::string WidgetFile() const;         // the replaced widget's file name without .lua
	static void RunCommand(const std::string& command) { Command(command); }

protected:
	virtual bool Ready() const { return true; }   // false: as if off
	virtual void Attach() {}                // a new document: add the fixed listeners, set what Initialize set
	virtual void Taken() {}                 // the panel came back on: draw everything again
	virtual void Released() {}              // the Lua has the panel back
	virtual void Update(float dt) = 0;      // arguments: Arg*
	virtual int Event(const std::string& name) { return 0; }   // arguments: Arg*; returns how many results it pushed

	virtual Entry Doors() const { return {}; }   // no doors: the widget stays

	// only inside Update and Event
	lua_State* L = nullptr;
	bool hidden = false;
	static constexpr int FIRST = 3;         // the first argument after (hud, dt) or (hud, name)
	bool ArgBool(int i) const;
	float ArgNumber(int i, float def = 0.0f) const;
	std::string ArgString(int i) const;
	bool ArgNil(int i) const;
	Value Arg(int i) const;
	Value Profile(const char* key) const;
	bool Truthy(const char* key) const {  // of the profile, as Lua reads it
		const auto v = Profile(key);
		const auto* b = std::get_if<bool>(&v);
		return b != nullptr ? *b : !std::holds_alternative<std::monostate>(v);
	}
	float ProfileNumber(const char* key, float def) const;
	bool ProfileIs(const char* key, bool value) const;    // hud.profile[key] == value
	std::string ProfileString(const char* key) const;
	std::string ProfileChoice(const char* key) const;     // a bool, number or text value as text ("true", "2", "On")
	float Scale() const;                                  // hud.Scale: the interface scale the player chose
	void SetProfile(const char* key, const Value& value);
	Value ProfileField(const char* key, const char* field) const;      // hud.profile[key][field]
	void SetProfileField(const char* key, const char* field, const Value& value);   // makes the table

	// anywhere
	void Call(const char* path, std::initializer_list<Value> args = {});
	void Call(const char* path, const std::vector<Value>& args);
	void Show(const std::string& id, bool on) { Call("WG.hud.show", {id, on}); }
	void On(const std::string& id, const char* event, std::function<void(const Rml::Dictionary&)> fn);
	void OnClick(const std::string& id, std::function<void()> fn);
	void OnDocument(const char* event, std::function<void(const std::vector<std::string>&)> fn);   // the class lists of the target and what holds it
	static void Command(const std::string& command);       // Spring.SendCommands
	static void RulesMsg(const std::string& message);      // Spring.SendLuaRulesMsg
	static void UiMsg(const std::string& message);         // Spring.SendLuaUIMsg

private:
	bool Enter(lua_State* state);

	std::shared_ptr<Bus> bus;
	Rml::ObserverPtr<Rml::Element> document;
	bool owned = false;
	std::vector<Effect> effects;
};

void PushValue(lua_State* L, const Value& value);

} // namespace KT1::HudKit

#endif
