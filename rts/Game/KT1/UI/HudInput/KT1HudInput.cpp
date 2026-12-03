/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The input layer: the key map in force and what a key press does (code/LuaUI/Widgets/ui_input.lua). The widget hands over the
// action table, then "ready"; it forwards key presses, asks the dialogs' Lua intercepts first, and says which actions have a Lua handler; those run as effects.

#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <set>

namespace KT1 {
namespace {

namespace A = Core::HudActions;
constexpr char NAME[] = "HudInput";

class HudInput final: public HudKit::Panel {
public:
	HudInput(): Panel(PanelInfo(NAME, "LuaUI/Widgets/ui_input.lua")) {}

protected:
	void Taken() override {
		lua.clear();
		capture = false;
		HudActions::Map() = {};
	}
	void Ready() {
		HudActions::SetLive(true);
		const auto state = HudActions::Load();
		if (state == A::FileState::NEWER) Echo("[Input] Your settings were saved by a newer version of the game. They were left as they are, and defaults are used for this session.");
		if (state == A::FileState::INVALID) Echo("[Input] Your settings file could not be read. It was left as it is, and defaults are used for this session.");
		if (state == A::FileState::MIGRATED) Echo("[Input] Your settings from an earlier version were brought up to date.");
		Build();
		const auto twice = HudActions::Map().Duplicates();
		std::string list;
		for (const auto& d: twice) {
			list += (list.empty() ? "" : "; ") + d.spec + " (";
			for (size_t i = 0; i < d.ids.size(); ++i) list += (i == 0 ? "" : ", ") + d.ids[i];
			list += ")";
		}
		if (!list.empty()) Echo("[keys] combinations bound to more than one action: " + list);   // UI-GAP-018 R4
	}
	void Released() override { HudActions::SetLive(false); }
	void Update(float) override {}
	int Event(const std::string& name) override {
		auto& map = HudActions::Map();
		const auto id = ArgString(0);
		if (name == "press") {
			lua_pushboolean(L, Press());
			lua_pushstring(L, taken.c_str());
			return 2;                                                                            // DESIGN: results
		}
		if (name == "action") {
			enum Place { ID, CAT, ENGINE, DESC, KEYS };                                          // DESIGN: argument places
			map.actions.push_back({id, ArgString(CAT), ArgString(ENGINE), ArgString(DESC), Listed(KEYS)});
		} else if (name == "ready") Ready();
		else if (name == "handler") lua.insert(id);
		else if (name == "keys") return Push(map.Keys(id));
		else if (name == "owner") {
			const auto* owner = map.Owner(id, ArgString(1));
			if (owner == nullptr) return 0;
			lua_pushstring(L, owner->id.c_str());
			return 1;
		} else if (name == "setkeys") {
			map.SetKeys(id, Listed(1));
			Changed();
		} else if (name == "swap") {
			map.Swap(id, ArgString(1));
			Changed();
		} else if (name == "reset") {
			if (ArgNil(0)) map.overrides.clear();
			else map.overrides.erase(id);
			Changed();
		} else if (name == "testbind") {
			if (ArgNil(1)) map.overrides.erase(id);
			else map.overrides[id] = Listed(1);
			Build();
		} else if (name == "capture") capture = ArgBool(0);
		else if (name == "duplicates") {
			A::Specs flat;                                                                       // spec, ids joined by a space
			for (const auto& d: map.Duplicates()) {
				flat.push_back(d.spec);
				std::string ids;
				for (const auto& i: d.ids) ids += (ids.empty() ? "" : " ") + i;
				flat.push_back(ids);
			}
			return Push(flat);
		} else if (name == "twins") {
			A::Specs flat;
			for (const auto& t: map.TwinConflicts()) flat.insert(flat.end(), {t.spec, t.twinOf, t.owner});
			return Push(flat);
		} else if (name == "bound") {
			lua_pushnumber(L, map.BoundAt(static_cast<int>(ArgNumber(0))));
			return 1;
		}
		return 0;
	}

private:
	void Echo(const std::string& text) { Call("Spring.Echo", {text}); }
	A::Specs Listed(int from) const {
		A::Specs out;
		for (int i = from; !ArgNil(i); ++i) out.push_back(ArgString(i));
		return out;
	}
	int Push(const A::Specs& list) const {
		lua_createtable(L, static_cast<int>(list.size()), 0);
		int n = 0;
		for (const auto& s: list) {
			lua_pushstring(L, s.c_str());
			lua_rawseti(L, -2, ++n);                                                             // DESIGN: the table under the value
		}
		return 1;
	}
	void Build() {
		auto& map = HudActions::Map();
		for (const auto& command: map.Build()) Command(command);
		for (const auto& t: map.TwinConflicts()) {
			if (!reported.insert(t.spec + "/" + t.twinOf + "/" + t.owner).second) continue;
			const auto desc = [&](const std::string& id) {
				const auto* a = map.Find(id);
				return a == nullptr || a->desc.empty() ? id : a->desc;
			};
			Echo("[keys] " + t.spec + " stays with " + desc(t.owner) + "; the queued " + desc(t.twinOf) + " has no key");
		}
		Call("WG.hud.emit", {std::string("keys")});
	}
	void Changed() {
		HudActions::Save();
		Build();
	}

	// arguments: key, ctrl, shift, alt, repeat, scancode, a text field has the focus, a dialog is open
	bool Press() {
		enum Place { KEY, CTRL, SHIFT, ALT, REPEAT, SCAN, FOCUS, MODAL };                        // DESIGN: argument places
		const int key = static_cast<int>(ArgNumber(KEY)), scan = static_cast<int>(ArgNumber(SCAN));
		const A::Mods mods{ArgBool(CTRL), ArgBool(SHIFT), ArgBool(ALT)};
		taken.clear();
		if (capture) {
			taken = "capture";
			if (A::ModKey(key)) return true;
			capture = false;
			const auto spec = key == A::ESCAPE ? std::string() : A::Spec(key, mods, scan);
			if (spec.empty()) Call("WG.actions.Captured");
			else Call("WG.actions.Captured", {spec});
			return true;
		}
		if (ArgBool(FOCUS)) {                                                                    // UIA-090: no key reaches an action
			taken = "text focus";
			if (key == A::ESCAPE) Call("WG.textFocus.cancel");
			return true;
		}
		if (key == A::ESCAPE && ArgBool(MODAL)) {                                                // INT-90
			Call("WG.hudModal.CloseTop");
			return true;
		}
		for (const auto& id: HudActions::Map().Pressed(key, mods, scan)) {
			if (!lua.contains(id)) continue;
			if (!ArgBool(REPEAT) && !HudActions::Run(id)) Call("WG.actions.Run", {id});
			taken = "action " + id;
			return true;
		}
		return false;
	}

	std::set<std::string> lua, reported;   // lua: actions with a handler in the widgets
	std::string taken;                     // what took the last press
	bool capture = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudInput, 8009, HudInput)

} // namespace KT1
