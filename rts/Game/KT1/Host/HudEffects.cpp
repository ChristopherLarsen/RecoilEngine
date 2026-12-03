/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudActions.h"
#include "HudData.h"
#include "HudDriverLink.h"

#include <algorithm>

namespace KT1::HudDriver {
namespace {

using HudKit::Value;

// ---- what a panel asks of other HUD parts (WG.hudNative before) ----
int LSend(lua_State* L) {                        // upvalues: the link's name, the event, an argument or nil
	auto* l = Find(lua_tostring(L, lua_upvalueindex(1)));
	if (l == nullptr) return 0;
	const bool own = lua_type(L, lua_upvalueindex(3)) != LUA_TNIL;   // DESIGN: the third upvalue
	if (own) {
		lua_settop(L, 0);
		lua_pushvalue(L, lua_upvalueindex(3));   // DESIGN: the third upvalue
	}
	Event(L, *l, lua_tostring(L, lua_upvalueindex(2)), lua_gettop(L));
	return 0;
}
int LBlur(lua_State* L) {
	if (auto* e = HudKit::El(lua_tostring(L, lua_upvalueindex(1)))) e->Blur();
	return 0;
}
void PushSend(lua_State* L, const std::string& panel, const std::string& event, const Value& arg = std::monostate{}) {
	lua_pushstring(L, panel.c_str());
	lua_pushstring(L, event.c_str());
	HudKit::PushValue(L, arg);
	lua_pushcclosure(L, LSend, 3);   // DESIGN: upvalues
}
std::string Text(const std::vector<Value>& args, size_t i) {
	const auto* s = i < args.size() ? std::get_if<std::string>(&args[i]) : nullptr;
	return s == nullptr ? std::string() : *s;
}
void Ask(lua_State* L, const std::vector<Value>& args) {   // the panel, the answer's key, the kind, arguments
	enum Place { PANEL, KEY, KIND, FIRST };                // DESIGN: argument places
	auto* l = Find(Text(args, PANEL));
	if (l == nullptr) return;
	const auto kind = Text(args, KIND);
	Ref(L, l->self);
	const int self = lua_gettop(L);
	lua_getfield(L, self, "asks");
	lua_getfield(L, -1, kind.c_str());
	lua_remove(L, -2);   // DESIGN: the asks table
	const bool own = lua_isfunction(L, -1) != 0;
	if (!own) lua_pop(L, 1);
	lua_pushboolean(L, true);
	lua_setfield(L, self, "asked");
	const int base = lua_gettop(L) - (own ? 1 : 0);
	lua_pushstring(L, Text(args, KEY).c_str());
	if (own) lua_insert(L, -2);   // DESIGN: the key under the function
	if (own) {
		for (size_t i = FIRST; i < args.size(); ++i) HudKit::PushValue(L, args[i]);
		lua_call(L, static_cast<int>(args.size()) - FIRST, LUA_MULTRET);
	} else if (kind == "key") lua_pushstring(L, HudActions::KeyName(Text(args, FIRST)).c_str());
	else if (kind == "panel") {                            // another panel's event: the panel, the event, its arguments
		if (auto* to = Find(Text(args, FIRST))) {
			constexpr size_t HEAD = FIRST + 2;             // DESIGN: after the panel and the event
			for (size_t i = HEAD; i < args.size(); ++i) HudKit::PushValue(L, args[i]);
			const int results = Event(L, *to, Text(args, FIRST + 1).c_str(), static_cast<int>(std::max(args.size(), HEAD) - HEAD));
			lua_remove(L, -results);                       // the handled flag
		}
	} else if (kind == "text") lua_pushstring(L, HudData::T(Text(args, FIRST)).c_str());
	Event(L, *l, "answer", lua_gettop(L) - base);
	lua_settop(L, self - 1);
}
} // namespace

bool Shared(lua_State* L, const Link& l, const std::string& path, const std::vector<Value>& args) {
	constexpr std::string_view PREFIX = "WG.hudNative.";
	if (!path.starts_with(PREFIX)) return false;
	const auto what = path.substr(PREFIX.size());
	const int top = lua_gettop(L);
	lua_checkstack(L, SPARE);
	if (what == "Ask") Ask(L, args);
	else if (what == "Send") {                   // panel, event, arguments
		if (auto* to = Find(Text(args, 0))) {
			for (size_t i = 2; i < args.size(); ++i) HudKit::PushValue(L, args[i]);   // DESIGN: after the event
			Event(L, *to, Text(args, 1).c_str(), static_cast<int>(args.size()) - 2);  // DESIGN: after the event
		}
	} else if (what == "TextFocus") {            // a text field has the keyboard (none: nil); Esc leaves it
		Ref(L, l.wg);
		if (args.empty()) lua_pushnil(L);
		else {
			lua_createtable(L, 0, 1);
			lua_pushstring(L, Text(args, 0).c_str());
			lua_pushcclosure(L, LBlur, 1);
			lua_setfield(L, -2, "cancel");
		}
		lua_setfield(L, -2, "textFocus");
	} else {
		const bool confirm = what == "Confirm", prompt = what == "Prompt", modal = what == "OpenModal", keys = what == "SetKeys";
		PushPath(L, l, confirm ? "WG.hudConfirm.Ask" : prompt ? "WG.hudChat.Prompt" : modal ? "WG.hudModal.Open" : keys ? "WG.actions.SetKeys" : "WG.actions.Capture");
		if (lua_isfunction(L, -1)) {
			int count = 2;                       // DESIGN: an argument and the answer
			const auto place = [&](size_t i) { return Text(args, i); };
			if (prompt) {                        // label, panel, event (the text is its argument)
				lua_pushstring(L, place(0).c_str());
				PushSend(L, place(1), place(2)); // DESIGN: argument places
			} else if (confirm) {                // text, panel, event, argument
				lua_pushstring(L, place(0).c_str());
				PushSend(L, place(1), place(2), args.size() > 3 ? args[3] : Value{});   // DESIGN: argument places
			} else if (modal) {                  // panel, document id, event
				lua_pushstring(L, place(1).c_str());
				PushSend(L, place(0), place(2)); // DESIGN: argument places
			} else if (keys) {                   // action, keys
				lua_pushstring(L, place(0).c_str());
				lua_newtable(L);
				for (size_t i = 1; i < args.size(); ++i) {
					HudKit::PushValue(L, args[i]);
					lua_rawseti(L, -2, static_cast<int>(i));
				}
			} else {                             // panel, event
				PushSend(L, place(0), place(1));
				count = 1;
			}
			lua_call(L, count, 0);
		}
	}
	lua_settop(L, top);
	return true;
}

} // namespace KT1::HudDriver
