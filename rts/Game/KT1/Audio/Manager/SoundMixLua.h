// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

struct lua_State;

namespace KT1::Audio {

int DuckMultiplier(lua_State* L);
int StepDuck(lua_State* L);
int HoldDuck(lua_State* L);
int StepAmbience(lua_State* L);
int AmbienceBiome(lua_State* L);
int AmbienceWaterNear(lua_State* L);

} // namespace KT1::Audio
