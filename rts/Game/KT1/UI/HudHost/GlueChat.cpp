/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The chat's, the info card's and the templates' Lua side.

#include "Glue.h"

#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/HudTemplates/Templates.h"
#include "Game/KT1/Host/HudKit.h"

namespace KT1::HudGlue {
namespace {

// ---- the chat: the text focus, the camera, the name dialog's answer; Message with a link as the checks give it ----

constexpr const char* ANSWER = "kt1_hudchat_answer";   // the name dialog's function: in the registry of the running LuaUI, so it ends with it

int LCancel(lua_State* L) {
	Send(L, "HudChat", "cancel", 0);
	return 0;
}
int LFocus(lua_State* L) {
	if (lua_toboolean(L, 1)) NewTable(L, {{"cancel", LCancel}});
	else lua_pushnil(L);
	SetWg(L, "textFocus");
	return 0;
}
int LAnswer(lua_State* L) {
	lua_settop(L, 1);
	lua_getfield(L, LUA_REGISTRYINDEX, ANSWER);
	if (!lua_isfunction(L, -1)) return 0;
	lua_pushnil(L);
	lua_setfield(L, LUA_REGISTRYINDEX, ANSWER);
	lua_insert(L, 1);
	lua_call(L, 1, 0);
	return 0;
}
int LPrompt(lua_State* L) {                        // label, function
	lua_settop(L, 2);                              // DESIGN: the arguments
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	lua_setfield(L, LUA_REGISTRYINDEX, ANSWER);
	Send(L, "HudChat", "prompt", 1);
	return 0;
}
template<int COUNT> int LCamera(lua_State* L) {    // COUNT values and the seconds
	lua_settop(L, COUNT + 1);
	CallWg(L, "hud.Glide", 1, 1);
	CallSpring(L, COUNT == 1 ? "SetCameraState" : "SetCameraTarget", COUNT + 1, 0);
	return 0;
}
int LClick(lua_State* L) {                         // line, copy
	const bool copy = lua_toboolean(L, 2) != 0;    // DESIGN: argument place
	lua_settop(L, 1);
	if (lua_istable(L, 1)) lua_getfield(L, 1, "id");
	lua_pushnumber(L, lua_tonumber(L, -1));
	lua_replace(L, 1);
	lua_settop(L, 1);
	lua_pushboolean(L, copy);
	return std::max(0, Send(L, "HudChat", "click", 2));   // DESIGN: the line and copy
}
// the link's kind and its values (eight, nil where there is none)
void PushLink(lua_State* L, int link) {
	constexpr int VALUES = 8;                      // DESIGN: the panel's
	const char* kind = nullptr;
	for (const char* k: {"area", "point", "view"}) {
		if (kind != nullptr || !lua_istable(L, link)) break;
		lua_getfield(L, link, k);
		if (lua_istable(L, -1)) kind = k;
		else lua_pop(L, 1);
	}
	if (kind == nullptr) {
		for (int i = 0; i <= VALUES; ++i) lua_pushnil(L);
		return;
	}
	const int t = lua_gettop(L);
	lua_pushstring(L, kind);
	if (*kind == 'v') for (const char* f: {"name", "px", "py", "pz", "dist", "height", "rx", "ry"}) lua_getfield(L, t, f);
	else for (int i = 1; i <= VALUES; ++i) lua_rawgeti(L, t, i);
	lua_remove(L, t);
}
int LMessage(lua_State* L) {                       // text, kind, link, team, sender, observer
	enum { TEXT = 1, KIND, LINK, TEAM, SENDER, OBSERVER };   // DESIGN: argument places
	lua_settop(L, OBSERVER);
	for (const int place: {TEXT, KIND, TEAM, SENDER}) lua_pushvalue(L, place);
	lua_pushboolean(L, lua_toboolean(L, OBSERVER));
	PushLink(L, LINK);
	Send(L, "HudChat", "add", lua_gettop(L) - OBSERVER);
	return 0;
}

// ---- the info card: the hovered thing; else a clicked enemy being inspected; else, with OPT-SELINFO on (default off), the one
// selected unit; else nothing (UI-158 v2). WG.hudInfo.forced: the test hook (false: nothing) ----

bool detail = false;

int LDetailOn(lua_State* L) {
	detail = lua_toboolean(L, 1) != 0;
	return 0;
}
bool Forced(lua_State* L) {                        // on the top
	Wg(L, "hudInfo.forced");
	return !lua_isnil(L, -1);
}
bool Hover(lua_State* L) {                         // kind and id on the top
	if (!CallWg(L, "hudCursor.Hover", 0, 2)) return false;   // DESIGN: kind and id
	if (lua_toboolean(L, -2) && lua_toboolean(L, -1)) {   // DESIGN: kind and id
		const std::string kind = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
		Wg(L, "hud.profile.wreckcard");
		const bool wreckCard = lua_isboolean(L, -1) && lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (Core::HudHost::HoverDescribes(kind, wreckCard)) return true;   // UI28: else as over the ground
	}
	lua_pop(L, 2);                                 // DESIGN: kind and id
	return false;
}
int LSingle(lua_State* L) {
	const auto selected = Selection(L);
	if (selected.size() != 1) return 0;
	lua_pushinteger(L, selected.front());
	return 1;
}
// what the card describes: kind, id on the top; false: nothing is pushed
bool Pick(lua_State* L) {
	if (Forced(L)) {
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushnil(L);                            // the test hook names no kind
		lua_insert(L, -2);                         // DESIGN: under the id
		return true;
	}
	lua_pop(L, 1);
	if (Hover(L)) return true;
	std::vector<int> found;
	if (CallWg(L, "hudSelect.Inspected", 0, 1)) {
		found = Ids(L, lua_gettop(L));
		lua_pop(L, 1);
	}
	Wg(L, "hud.profile.selinfo");
	const bool single = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (found.empty() && single) found = Selection(L).size() == 1 ? Selection(L) : found;
	if (found.empty()) return false;
	lua_pushliteral(L, "unit");
	lua_pushinteger(L, found.front());
	return true;
}
int LId(lua_State* L) { return Pick(L) ? 1 : 0; }
int LKind(lua_State* L) {
	if (!Pick(L)) return 0;
	lua_pop(L, 1);
	return 1;
}
int LDetail(lua_State* L) {
	lua_pushboolean(L, detail);
	return 1;
}
int LHovering(lua_State* L) {
	const bool forced = Forced(L);
	lua_pushboolean(L, !forced);
	return 1;
}
int LOver(lua_State* L) {
	if (!Hover(L) || lua_type(L, -2) != LUA_TSTRING || std::string(lua_tostring(L, -2)) != "unit") return 0;   // DESIGN: kind and id
	return 1;
}

// ---- the structure and factory templates of the HUD profile, kept in the saved form the widget had ----

const char* ListName(bool prod) { return prod ? "prodTemplates" : "templates"; }
void PushEntry(lua_State* L, bool prod, const Core::HudTemplates::Part& part) {
	lua_newtable(L);
	SetText(L, "name", part.name);
	const auto number = [&](const char* field, int value) {
		lua_pushinteger(L, value);
		lua_setfield(L, -2, field);
	};
	if (prod) return number("n", part.n);
	number("dx", part.dx);
	number("dz", part.dz);
	number("facing", part.facing);
}
int LKeep(lua_State* L) {                          // prod, the native's list of one kind, after a change
	const bool prod = lua_toboolean(L, 1) != 0;
	const std::string text = luaL_checkstring(L, 2);   // DESIGN: argument place
	lua_settop(L, 0);
	lua_newtable(L);
	int at = 0;
	for (const auto& row: Core::HudTemplates::StoredTemplates(text, prod)) {
		lua_newtable(L);
		Push(L, row.name);
		lua_setfield(L, -2, "name");
		SetText(L, "faction", row.faction);
		SetText(L, "icon", row.icon);
		SetText(L, "key", row.key);
		SetText(L, "from", row.from);
		if (prod) {
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "prod");
		}
		lua_newtable(L);
		int n = 0;
		for (const auto& part: row.parts) {
			PushEntry(L, prod, part);
			lua_rawseti(L, -2, ++n);
		}
		lua_setfield(L, -2, "entries");
		lua_rawseti(L, 1, ++at);
	}
	Wg(L, "hud.profile");
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, ListName(prod));
	CallWg(L, "hud.SaveProfile", 0, 0);
	return 0;
}
int LQueue(lua_State* L) {                         // the factories, then the kinds: one array order (no Shift: x5)
	const int all = lua_gettop(L), factories = static_cast<int>(lua_tonumber(L, 1));
	std::vector<int> units;
	for (int i = 2; i <= std::min(all, factories + 1); ++i) units.push_back(static_cast<int>(lua_tonumber(L, i)));   // DESIGN: after the count
	if (all <= factories + 1) return 0;
	PushIds(L, units);
	lua_newtable(L);
	int n = 0;
	for (int i = factories + 2; i <= all; ++i) {   // DESIGN: after the factories
		lua_newtable(L);
		lua_pushnumber(L, -lua_tonumber(L, i));
		lua_rawseti(L, -2, 1);
		for (int k = 2; k <= 3; ++k) {             // DESIGN: parameters and options
			lua_newtable(L);
			lua_rawseti(L, -2, k);
		}
		lua_rawseti(L, -2, ++n);
	}
	CallSpring(L, "GiveOrderArrayToUnitArray", 2, 0);   // DESIGN: the units and the orders
	return 0;
}
std::string Whole(lua_State* L, int table, const char* field, int def) {
	lua_getfield(L, table, field);
	const int v = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : def;
	lua_pop(L, 1);
	return std::to_string(v);
}
std::string Parts(lua_State* L, int entries, bool prod) {
	std::string out;
	for (int i = 1; lua_istable(L, entries); ++i) {
		lua_rawgeti(L, entries, i);
		const int e = lua_gettop(L);
		if (!lua_istable(L, e)) {
			lua_pop(L, 1);
			break;
		}
		out += (out.empty() ? "" : ";") + Text(L, e, "name") + ",";
		if (prod) out += Whole(L, e, "n", 1);
		else out += Whole(L, e, "dx", 0) + "," + Whole(L, e, "dz", 0) + "," + Whole(L, e, "facing", 0);
		lua_pop(L, 1);
	}
	return out;
}

} // namespace

void Chat(lua_State* L) {
	lua_pushnil(L);                                // a dialog still open has no one to tell
	lua_setfield(L, LUA_REGISTRYINDEX, ANSWER);
	HudKit::Panel::RunCommand("console 0");        // the HUD feed replaces the engine's console lines
	constexpr int STATE = 1, PLACE = 3;            // DESIGN: the camera state, or a place's x, y, z
	NewTable(L, {{"Focus", LFocus}, {"Answer", LAnswer}, {"SetCamera", LCamera<STATE>}, {"SetTarget", LCamera<PLACE>}});
	SetWg(L, "hudChatData");
	Own(L, "hudChat");
	for (const auto& [field, fn]: {std::pair<const char*, lua_CFunction>{"Prompt", LPrompt}, {"Click", LClick}, {"Message", LMessage}}) {
		lua_pushcfunction(L, fn);
		lua_setfield(L, -2, field);
	}
}

void InfoCard(lua_State* L) {
	detail = false;
	lua_pushliteral(L, "detail");
	lua_pushcfunction(L, LDetailOn);
	CallWg(L, "hud.on", 2, 0);                     // DESIGN: the event and the function
	lua_newtable(L);
	SetWg(L, "hudInfo");
	NewTable(L, {{"Single", LSingle}, {"Id", LId}, {"Kind", LKind}, {"Detail", LDetail}, {"Hovering", LHovering}, {"Over", LOver}});
	SetWg(L, "hudInfoData");
}

void Templates(lua_State* L) {
	NewTable(L, {{"Keep", LKeep}, {"Queue", LQueue}});
	SetWg(L, "hudTemplateData");
}

void TemplateLists(lua_State* L) {
	Send(L, "HudTemplates", "clear", 0);
	for (const bool prod: {false, true}) {
		lua_settop(L, SPRING);
		Wg(L, "hud.profile");
		const int profile = lua_gettop(L);
		if (!lua_istable(L, profile)) continue;
		lua_getfield(L, profile, ListName(prod));
		const int list = lua_gettop(L);
		for (int i = 1; lua_istable(L, list); ++i) {
			lua_settop(L, list);
			lua_rawgeti(L, list, i);
			const int t = lua_gettop(L);
			if (!lua_istable(L, t)) break;
			lua_getfield(L, t, "entries");
			const auto parts = Parts(L, lua_gettop(L), prod);
			lua_settop(L, t);
			lua_pushboolean(L, prod);
			for (const char* field: {"name", "faction", "icon", "key", "from"}) lua_getfield(L, t, field);
			Push(L, parts);
			Send(L, "HudTemplates", "add", lua_gettop(L) - t);
		}
	}
}

} // namespace KT1::HudGlue
