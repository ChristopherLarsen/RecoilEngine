// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

struct lua_State;

namespace KT1::Audio {

// Creates a picker bound to an archive catalog for this LuaUI state.
int NewMappedCuePicker(lua_State* L, bool design);
int NewCompleteCuePicker(lua_State* L, bool design);

} // namespace KT1::Audio
