/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: the base of the native HUD panels (LUA-FREE U02 to U08; game-build docs/engine/rules/hudpanels.md).
//
// A native panel writes the same document (LuaUI/hud/hud.rml in the RmlUi context "hud") the Lua panel wrote. The Lua
// widget keeps its call-ins, at its layer, as one call each (LuaUI/lib/hud_native.lua):
//   Spring.KT1.<Name>.Step(hud, dt, ...)      -> true, effects|nil; nothing when the panel is off: the Lua then draws
//   Spring.KT1.<Name>.Event(hud, name, ...)   -> true, effects|nil, results...; nothing when the panel is off
//   Spring.KT1.<Name>.Release()               the Lua takes the panel back
// hud is WG.hud: the panel reads hud.hidden and hud.profile from it, and writes profile values, inside these calls only.
// A native panel never calls Lua: what it needs from HUD parts that are still Lua comes back as effects, an array of
// { "WG.hud.show", arguments... }, which hud_native.lua runs in order right after the call.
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
void Class(const std::string& id, const char* name, bool on);          // hud.class: a missing element is skipped
std::optional<Rect> PanelRect(const std::string& id);                  // hud.Rect without the hidden test
struct Size { float width, height; };
Size ViewSize();                                                       // Spring.GetViewGeometry
Rml::Element* Hover();                                                 // hud.ctx.hover_element
float DpRatio();                                                       // hud.ctx.dp_ratio, 1 without a context
float Now();                                                           // seconds of wall time (Spring.GetTimer)
std::string Number(float value, const char* format);                   // Lua's own string.format of one number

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
	void DoRelease();

protected:
	virtual bool Ready() const { return true; }   // false: as if off
	virtual void Attach() {}                // a new document: add the fixed listeners, set what Initialize set
	virtual void Taken() {}                 // the panel came back on: draw everything again
	virtual void Released() {}              // the Lua has the panel back
	virtual void Update(float dt) = 0;      // arguments: Arg*
	virtual int Event(const std::string& name) { return 0; }   // arguments: Arg*; returns how many results it pushed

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
	float ProfileNumber(const char* key, float def) const;
	bool ProfileIs(const char* key, bool value) const;    // hud.profile[key] == value
	std::string ProfileString(const char* key) const;
	void SetProfile(const char* key, const Value& value);

	// anywhere
	void Call(const char* path, std::initializer_list<Value> args = {});
	void Call(const char* path, const std::vector<Value>& args);
	void Show(const std::string& id, bool on) { Call("WG.hud.show", {id, on}); }
	void On(const std::string& id, const char* event, std::function<void(const Rml::Dictionary&)> fn);
	void OnClick(const std::string& id, std::function<void()> fn);
	static void Command(const std::string& command);       // Spring.SendCommands
	static void RulesMsg(const std::string& message);      // Spring.SendLuaRulesMsg
	static void UiMsg(const std::string& message);         // Spring.SendLuaUIMsg

private:
	bool Enter(lua_State* state);
	void PushEffects(lua_State* state);

	std::shared_ptr<Bus> bus;
	Rml::ObserverPtr<Rml::Element> document;
	bool owned = false;
	std::vector<std::pair<std::string, std::vector<Value>>> effects;
};

void PushValue(lua_State* L, const Value& value);

} // namespace KT1::HudKit

#endif
