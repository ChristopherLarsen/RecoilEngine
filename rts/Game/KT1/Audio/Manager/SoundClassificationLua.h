// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

struct lua_State;

namespace KT1::Audio {

int ClassifySoundUnit(lua_State* L);
int ClassifySoundWeapon(lua_State* L);

} // namespace KT1::Audio
