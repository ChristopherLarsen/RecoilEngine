/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: the actual widget drives the native panel at its original LuaUI layer.

#include "Game/KT1/Core/HudRangeFilters/Panel.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace Panel = Core::HudRangeFilters;
constexpr char NAME[] = "HudRangeFilters";
const auto CONTROLS = Panel::Controls();

bool Active(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return false;
	auto* ui = RmlGui::GetLuaState();
	if (ui == nullptr || CLuaHandle::GetHandle(L) != CLuaHandle::GetHandle(ui)) return false;
	const auto* rule = Registry::Get().Find(NAME);
	return rule != nullptr && rule->Enabled() && rule->SwitchMode() == Rule::Mode::On;
}

int LReady(lua_State* L) {
	lua_pushboolean(L, Active(L));
	return 1;
}

template<class Rows, class Values, class Key>
void ReadFields(lua_State* L, const char* part, const Rows& rows, Values& values, Key key, bool saved) {
	lua_getfield(L, 1, part);
	if (!saved || lua_toboolean(L, -1)) {
		for (std::size_t i = 0; i < values.size(); ++i) {
			lua_getfield(L, -1, key(rows[i]));
			if (!saved) values[i] = lua_toboolean(L, -1);
			else if (!lua_isnil(L, -1)) values[i] = lua_isboolean(L, -1) && lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
}

constexpr auto RowKey = [](const Panel::Row& row) { return row.key; };
constexpr auto SectionKey = [](const Panel::Section& section) { return section.row.key; };

Panel::State Read(lua_State* L, bool saved) {
	auto state = Panel::Defaults();
	if (saved && !lua_istable(L, 1)) return state;
	ReadFields(L, "on", Panel::FILTERS, state.on, RowKey, saved);
	ReadFields(L, "combine", Panel::SECTIONS, state.combine, SectionKey, saved);
	ReadFields(L, "cond", Panel::CONDITIONS, state.cond, RowKey, saved);
	return state;
}

template<class Rows, class Values, class Key>
void PushFields(lua_State* L, const char* part, const Rows& rows, const Values& values, Key key) {
	lua_createtable(L, 0, values.size());
	for (std::size_t i = 0; i < values.size(); ++i) {
		lua_pushboolean(L, values[i]);
		lua_setfield(L, -2, key(rows[i]));
	}
	lua_setfield(L, -2, part);
}

int LRestore(lua_State* L) {
	if (!Active(L)) return 0;
	const auto state = Read(L, true);
	lua_createtable(L, 0, 3);
	PushFields(L, "on", Panel::FILTERS, state.on, RowKey);
	PushFields(L, "combine", Panel::SECTIONS, state.combine, SectionKey);
	PushFields(L, "cond", Panel::CONDITIONS, state.cond, RowKey);
	return 1;
}

void Set(lua_State* L, const char* part, const char* key, bool value) {
	lua_getfield(L, 1, part);
	lua_pushboolean(L, value);
	lua_setfield(L, -2, key);
	lua_pop(L, 1);
}

int LToggle(lua_State* L) {
	if (!Active(L)) return 0;
	std::size_t length;
	const char* name = luaL_checklstring(L, 2, &length);
	const std::string_view id(name, length);
	const auto control = std::find_if(CONTROLS.begin(), CONTROLS.end(), [&](const auto& input) { return input.id == id; });
	if (control == CONTROLS.end()) return 0;
	const auto state = Read(L, false);
	Panel::Toggle(state, *control, [&](Panel::Part part, std::size_t i, bool value) {
		switch (part) {
			case Panel::Part::On: Set(L, "on", Panel::FILTERS[i].key, value); break;
			case Panel::Part::Combine: Set(L, "combine", Panel::SECTIONS[i].row.key, value); break;
			case Panel::Part::Condition: Set(L, "cond", Panel::CONDITIONS[i].key, value); break;
			case Panel::Part::Section: break; // The Core emits changes for the section's filters.
		}
	});
	return 0;
}

Panel::Look ReadLook(lua_State* L, const char* role) {
	// ring_palette.lua StyleOf reads STYLE[role] or STYLE.direct on every call.
	lua_getfield(L, 2, "STYLE");
	luaL_checktype(L, -1, LUA_TTABLE);
	lua_getfield(L, -1, role);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, -1, "direct");
	}
	luaL_checktype(L, -1, LUA_TTABLE);
	Panel::Look look{};
	lua_rawgeti(L, -1, 1);
	look.width = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	lua_rawgeti(L, -1, 2);
	look.solid = lua_isstring(L, -1) && luaL_checkstring(L, -1) == std::string_view("solid");
	if (!look.solid) {
		luaL_checktype(L, -1, LUA_TTABLE);
		lua_rawgeti(L, -1, 1);
		look.on = luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, -1, 2);
		look.period = luaL_checkinteger(L, -1);
		lua_pop(L, 1);
		if (look.on <= 0 || look.period <= 0 || look.on > look.period || look.period > 36) // DESIGN: the shipped sample length in dp.
			luaL_error(L, "invalid HUD range-filter palette dash");
	}
	lua_pop(L, 3);

	lua_getfield(L, 2, "ROLE");
	luaL_checktype(L, -1, LUA_TTABLE);
	lua_getfield(L, -1, role);
	luaL_checktype(L, -1, LUA_TTABLE);
	lua_rawgeti(L, -1, 1);
	luaL_checktype(L, -1, LUA_TTABLE);
	for (int i = 0; i < 3; ++i) { // DESIGN: the sample stores RGB without alpha.
		lua_rawgeti(L, -1, 1 + i);
		const float channel = luaL_checknumber(L, -1);
		if (!(channel >= 0.0f && channel <= 1.0f)) luaL_error(L, "invalid HUD range-filter palette colour");
		look.colour[i] = channel;
		lua_pop(L, 1);
	}
	lua_pop(L, 3);
	if (!(look.width >= 0.0f && look.width <= 36.0f)) // DESIGN: sample-size bound for the released line factors.
		luaL_error(L, "invalid HUD range-filter palette width");
	return look;
}

int LPaint(lua_State* L) {
	if (!Active(L)) return 0;
	const auto state = Read(L, false);
	Panel::Palette palette{};
	for (std::size_t i = 0; i < std::size(Panel::SECTIONS); ++i) {
		if (state.combine[i]) continue;
		const auto& section = Panel::SECTIONS[i];
		for (std::size_t f = section.first; f < section.last; ++f) {
			if (state.on[f]) palette[f] = ReadLook(L, Panel::Role(f));
		}
	}
	lua_pushsstring(L, Panel::Paint(state, palette));
	lua_createtable(L, CONTROLS.size(), 0);
	for (std::size_t i = 0; i < CONTROLS.size(); ++i) {
		lua_pushsstring(L, CONTROLS[i].id);
		lua_rawseti(L, -2, i + 1);
	}
	return 2;
}

int LTick(lua_State* L) {
	if (!Active(L)) return 0;
	const auto [elapsed, due] = Panel::Tick(luaL_checknumber(L, 1), luaL_checknumber(L, 2));
	lua_pushnumber(L, elapsed);
	lua_pushboolean(L, due);
	return 2;
}

class HudRangeFilters final : public Rule {
public:
	HudRangeFilters() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_range_filters.lua", false};
		info.persist = Core::Registry::Persist::Stateless;
		return info;
	}

	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Ready", LReady);
		LuaPushNamedCFunc(L, "Restore", LRestore);
		LuaPushNamedCFunc(L, "Paint", LPaint);
		LuaPushNamedCFunc(L, "Toggle", LToggle);
		LuaPushNamedCFunc(L, "Tick", LTick);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudRangeFilters, 8021, HudRangeFilters)
} // namespace KT1
