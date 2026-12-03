/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The options' rows (data/tables/gamedata/hud_options, the sound's, the camera's) and the diagnostics switches, with the WG functions
// still-Lua code calls of them; the order lines' queue key, command colours and mark values.

#include "Glue.h"

#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"

#include <cstdio>

namespace KT1::HudGlue {
namespace {

namespace M = HudMatch;

void Command(lua_State* L, const std::string& line) {
	Push(L, line);
	CallSpring(L, "SendCommands", 1, 0);
}
const char* CommandColours() {                     // the range ring scheme (docs/ui/RANGE-RING-COLOURS.md)
	return M::Config("HudRingScheme") != "0" ? "LuaUI/config/cmdcolors_hud_proposed.txt" : "LuaUI/config/cmdcolors_hud.txt";
}

// ---- the rows ----
void Append(lua_State* L, int list) {              // the value on the top, taken
	lua_rawseti(L, list, static_cast<int>(lua_objlen(L, list)) + 1);
}
void Texts(lua_State* L, int row, const std::vector<std::string>& texts) {
	lua_newtable(L);
	for (const auto& t: texts) {
		Push(L, t);
		Append(L, lua_gettop(L) - 1);
	}
	lua_setfield(L, row, "texts");
}
int SoundRow(lua_State* L, const char* id, const std::string& label) {
	lua_newtable(L);
	const int row = lua_gettop(L);
	SetText(L, "id", id);
	SetText(L, "tab", "Sound");
	SetText(L, "label", label);
	return row;
}
void SoundRows(lua_State* L, int schema) {         // the volumes, the battle sound density, the debug overlay
	constexpr int FULL = 100, STEP = 10;           // REQ UI-648: 0 to 100; DESIGN: the steps
	const auto* sounds = HudData::Table("gamedata/sound_events");
	if (sounds == nullptr) return;
	for (const char* id: {"master", "effects", "music", "voice"}) {
		const auto* sliders = sounds->Find("sliders");
		const auto* s = sliders == nullptr ? nullptr : sliders->Find(id);
		if (s == nullptr) continue;
		const int row = SoundRow(L, (std::string("snd_") + id).c_str(), s->Find("label") == nullptr ? id : s->Find("label")->text);
		std::vector<std::string> texts;
		lua_newtable(L);
		for (int v = 0; v <= FULL; v += STEP) {
			lua_pushinteger(L, v);
			Append(L, row + 1);
			texts.push_back(std::to_string(v) + "%");
		}
		lua_setfield(L, row, "values");
		if (const auto* def = s->Find("default")) Push(L, *def);
		else lua_pushinteger(L, FULL);
		lua_setfield(L, row, "default");
		Texts(L, row, texts);
		Append(L, schema);
	}
	const int row = SoundRow(L, "snd_density", "Battle sound density");
	lua_newtable(L);
	for (const char* v: {"low", "normal", "high"}) {
		lua_pushstring(L, v);
		Append(L, row + 1);
	}
	lua_setfield(L, row, "values");
	const auto* density = sounds->Find("density");
	const auto* def = density == nullptr ? nullptr : density->Find("default");
	SetText(L, "default", def == nullptr ? "normal" : def->text);
	Texts(L, row, {"Low", "Normal", "High"});
	Append(L, schema);
	SoundRow(L, "snd_debug", "Sound debug overlay");
	lua_newtable(L);
	for (const bool v: {false, true}) {
		lua_pushboolean(L, v);
		Append(L, row + 1);
	}
	lua_setfield(L, row, "values");
	lua_pushboolean(L, false);
	lua_setfield(L, row, "default");
	Append(L, schema);
}
void Tabs(lua_State* L, const Data::Node* data, bool camera) {   // the camera's is the third; an engine without our camera has none
	constexpr int THIRD = 2;                       // DESIGN: tabs before the camera's
	lua_newtable(L);
	const int tabs = lua_gettop(L);
	int place = 0;
	if (data == nullptr) return;
	for (const auto& t: data->items) {
		if (camera && place++ == THIRD) {
			lua_pushstring(L, "Camera");
			Append(L, tabs);
		}
		Push(L, t.text);
		Append(L, tabs);
	}
}

// ---- the diagnostics switches (upvalue 1: WG.hudOptions) ----
bool Now(lua_State* L, int options, int row) {     // a session row's value on the top; false and nothing: not such a row
	lua_getfield(L, row, "session");
	const bool session = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!session) return false;
	lua_getfield(L, options, "Now");
	lua_getfield(L, row, "id");
	lua_gettable(L, -2);
	lua_remove(L, -2);                             // DESIGN: Now under the value
	if (!lua_isnil(L, -1)) return true;
	lua_pop(L, 1);
	lua_getfield(L, row, "default");
	return true;
}
std::string Shown(lua_State* L, int value) {       // Lua's tostring
	if (lua_isboolean(L, value)) return lua_toboolean(L, value) ? "true" : "false";
	lua_pushvalue(L, value);
	const char* text = lua_tostring(L, -1);
	const std::string out = text == nullptr ? "nil" : text;
	lua_pop(L, 1);
	return out;
}
int LDiagState(lua_State* L) {                     // "hud=true,icons=lod": "diag_" is left out
	static constexpr const char* PREFIX = "diag_";
	lua_settop(L, 0);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_getfield(L, 1, "Schema");
	const int schema = lua_gettop(L);
	std::string out;
	for (int i = 1; i <= static_cast<int>(lua_objlen(L, schema)); ++i) {
		lua_rawgeti(L, schema, i);
		if (Now(L, 1, schema + 1)) {
			auto id = Text(L, schema + 1, "id");
			if (id.starts_with(PREFIX)) id.erase(0, std::string(PREFIX).size());
			out += (out.empty() ? "" : ",") + id + "=" + Shown(L, lua_gettop(L));
		}
		lua_settop(L, schema);
	}
	Push(L, out);
	return 1;
}
void SetNow(lua_State* L, const std::string& id, int value) {   // kept, and shown in the dialog
	Wg(L, "hudOptions.Now");
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, value);
		lua_setfield(L, -2, id.c_str());
	}
	lua_pop(L, 1);
	Push(L, id);
	lua_pushvalue(L, value);
	Send(L, "HudOptions", "session", 2);           // DESIGN: the row and its value
}
int LDiagSet(lua_State* L) {                       // id, value
	constexpr int NEAR = 200, FAR_OFF = 100000;    // DESIGN: the icon distance with and without icons
	lua_settop(L, 2);                              // DESIGN: the arguments
	const std::string id = luaL_checkstring(L, 1);
	const bool on = lua_toboolean(L, 2) != 0;
	const std::string word = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	SetNow(L, id, 2);                              // DESIGN: the value
	if (id == "diag_hud") {                        // the panels hide (L5); dialogs stay; F11 also restores
		lua_pushboolean(L, !on);
		CallWg(L, "hud.SetHidden", 1, 0);
	} else if (id == "diag_icons") {
		Command(L, std::string("iconsasui ") + (word == "ui" ? "1" : "0"));
		Command(L, "disticon " + std::to_string(word == "ui" || word == "lod" ? NEAR : FAR_OFF));
	} else if (id == "diag_cursor") {
		lua_pushboolean(L, true);
		CallWg(L, on ? "hudCursor.Apply" : "hudCursor.Restore", 1, 0);
	} else if (id == "diag_minimap") {
		Command(L, std::string("minimap minimize ") + (on ? "0" : "1"));
	} else if (id == "diag_capture") {
		if (word == "start") CallWg(L, "hudCapture.Start", 0, 0);
		lua_pushstring(L, "ready");
		SetNow(L, id, lua_gettop(L));
	} else if (id == "diag_queue") {
		Command(L, std::string("cmdcolors ") + (on ? CommandColours() : "LuaUI/config/cmdcolors_off.txt"));
		Wg(L, "hudOrderLines");
		if (lua_istable(L, -1)) {
			lua_pushboolean(L, !on);
			lua_setfield(L, -2, "off");
		}
	}
	return 0;
}

// ---- the order lines ----
int LCommandColours(lua_State* L) {
	lua_pushstring(L, CommandColours());
	return 1;
}
int LQueueKey(lua_State* L) {                      // Shift, or the checks' queueKey
	lua_settop(L, 0);
	Wg(L, "hudOrderLines.queueKey");
	if (!lua_isnil(L, 1)) return 1;
	lua_pushboolean(L, HudUnits::Keys().shift);
	return 1;
}
int LLaunch(lua_State* L) {                        // a launch, carried out at once (fx_strategic.lua)
	return CallWg(L, "hudOrderLines.Order", lua_gettop(L), LUA_MULTRET) ? lua_gettop(L) : 0;
}
int LLinesEnd(lua_State* L) {
	lua_settop(L, 0);
	lua_pushnil(L);
	lua_setglobal(L, "OrderAck");
	CallWg(L, "hudOrderRibbons.ClearPreview", 0, 0);
	return 0;
}

} // namespace

void Options(lua_State* L) {
	const auto* data = HudData::Table("gamedata/hud_options");
	lua_newtable(L);
	const int options = lua_gettop(L);
	if (const auto* rows = data == nullptr ? nullptr : data->Find("rows")) Push(L, *rows);
	else lua_newtable(L);
	const int schema = lua_gettop(L);
	SoundRows(L, schema);
	Wg(L, "cameraOptions.schema");
	const int camera = lua_gettop(L);
	const int count = lua_istable(L, camera) ? static_cast<int>(lua_objlen(L, camera)) : 0;
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, camera, i);
		Append(L, schema);
	}
	lua_settop(L, schema);
	lua_setfield(L, options, "Schema");
	Tabs(L, data == nullptr ? nullptr : data->Find("tabs"), count > 0);
	lua_setfield(L, options, "Tabs");
	lua_newtable(L);
	lua_setfield(L, options, "Now");
	lua_pushvalue(L, options);
	SetWg(L, "hudOptions");
	lua_pushcclosure(L, LDiagState, 1);            // the options table is on the top
	SetWg(L, "hudDiagState");
	NewTable(L, {{"Set", LDiagSet}});
	SetWg(L, "hudDiag");

	constexpr size_t LINE = 64;                    // DESIGN: a command's length
	Wg(L, "hud.profile.iconscale");
	if (lua_isnumber(L, -1)) {
		char line[LINE];
		std::snprintf(line, sizeof(line), "iconscaleui %.2f", static_cast<float>(lua_tonumber(L, -1)));
		Command(L, line);
	}
	Wg(L, "hud.profile.iconswitch");
	if (lua_isnumber(L, -1)) Command(L, "disticon " + Shown(L, lua_gettop(L)));
}

void OptionRows(lua_State* L) {
	Wg(L, "hudOptions");
	const int options = lua_gettop(L);
	if (!lua_istable(L, options)) return;
	lua_getfield(L, options, "Tabs");
	const int tabs = lua_gettop(L), tabCount = static_cast<int>(lua_objlen(L, tabs));
	lua_checkstack(L, tabCount + LUA_MINSTACK);
	for (int i = 1; i <= tabCount; ++i) lua_rawgeti(L, tabs, i);
	Send(L, "HudOptions", "tabs", tabCount);
	lua_settop(L, options);
	lua_getfield(L, options, "Schema");
	const int schema = lua_gettop(L), row = schema + 1;
	for (int i = 1; i <= static_cast<int>(lua_objlen(L, schema)); ++i) {
		lua_rawgeti(L, schema, i);
		for (const char* list: {"values", "texts", "show"}) lua_getfield(L, row, list);
		const int values = row + 1, texts = values + 1, show = texts + 1;
		const int count = static_cast<int>(lua_objlen(L, values));
		lua_checkstack(L, 2 * count + LUA_MINSTACK);   // DESIGN: a value, its text
		for (const char* field: {"id", "tab", "label", "session", "default"}) {
			lua_getfield(L, row, field);
			if (!lua_isnil(L, -1) || std::string(field) != "session") continue;
			lua_pop(L, 1);
			lua_pushboolean(L, false);
		}
		for (int v = 1; v <= count; ++v) {
			lua_rawgeti(L, values, v);
			const int value = lua_gettop(L);
			if (lua_isfunction(L, show)) {         // the camera's rows
				lua_pushvalue(L, show);
				lua_pushvalue(L, value);
				lua_call(L, 1, 1);
			} else if (lua_istable(L, texts)) lua_rawgeti(L, texts, v);
			else if (lua_isboolean(L, value)) lua_pushstring(L, lua_toboolean(L, value) ? "On" : "Off");
			else Push(L, Shown(L, value));
		}
		Send(L, "HudOptions", "row", lua_gettop(L) - show);
		lua_settop(L, show);
		lua_getfield(L, options, "Now");
		lua_getfield(L, row, "id");
		lua_pushvalue(L, -1);
		lua_gettable(L, -3);                       // DESIGN: Now, the id, the id again
		if (!lua_isnil(L, -1)) Send(L, "HudOptions", "session", 2);   // DESIGN: the row and its value
		lua_settop(L, schema);
	}
}

void OrderLines(lua_State* L) {
	lua_pushcfunction(L, LCommandColours);
	SetWg(L, "HudCmdColours");
	Command(L, std::string("cmdcolors ") + CommandColours());
	const int top = lua_gettop(L);
	if (const auto* marks = HudData::Table("gamedata/ack_marks")) {
		Spring(L, "KT1");
		if (lua_istable(L, -1)) lua_getfield(L, -1, "OrderLines");
		if (lua_istable(L, -1)) lua_getfield(L, -1, "SetMarkValues");
		if (lua_isfunction(L, -1)) {
			Push(L, *marks);
			lua_call(L, 1, 0);
		}
	}
	lua_settop(L, top);
	const int lines = NewTable(L, {{"QueueKey", LQueueKey}, {"End", LLinesEnd}});
	const auto hash = M::ModOption("ui_orderlines_hash");   // the same-seed check's
	for (const auto& [field, word]: {std::pair{"off", "hide"}, {"forceAll", "show"}}) {
		lua_pushboolean(L, hash == word);
		lua_setfield(L, lines, field);
	}
	SetWg(L, "hudOrderLines");
	lua_pushcfunction(L, LLaunch);
	lua_setglobal(L, "OrderAck");
}

} // namespace KT1::HudGlue
