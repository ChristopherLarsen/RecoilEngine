/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: what others ask of the build and criteria effects (replaces GG.CriteriaFx and GG.CombatBuildFx and the
// call Script.LuaUI.CriteriaShake, which stays inside this system; EFFECTS 4, step D15). Draw side. While the system is
// not on every call does nothing.
//
// Lua (unsynced, dev scenes), Spring.KT1.FxBuild:
//   Stats()          -> { beams, bands, welds, sparks, orbs, cost }
//   State()          -> { effects, on, limiting, guard }
//   CriteriaStats()  -> { hits, deaths, chains, debris, plumes, scorches, shakes, chunks }
//   ReclaimStats()   -> { parts, emitters, spawned }

#ifndef KT1_FX_BUILD_API_H
#define KT1_FX_BUILD_API_H

#include <cstdint>

struct lua_State;

namespace KT1::FxBuild {

bool Active();
// the criteria flash is on: unit effects leave a death's mark and char to it
bool CriteriaOn();
// a weapon hit's flash (Draw/FxFields' blast pass; the Lua's GG.CriteriaFx.Hit)
// underWater: its shake alone, no flash and no fire puffs
void Hit(float x, float y, float z, int32_t weaponDef, bool underWater = false);
// a footfall's camera shake (reach in map units, strength, time in seconds; the Lua's ShakeCamera on a step)
void FootShake(float x, float y, float z, float reach, float strength, float time, float floor = 0.0f);

// the chunks deaths throw; CProjectileDrawer calls it in its opaque and shadow passes, with the S3O render state set
void DrawThrownChunks();

void PushFxBuildBridge(lua_State* L);   // fills Spring.KT1.FxBuild (Rule::PushLua)

} // namespace KT1::FxBuild

#endif
