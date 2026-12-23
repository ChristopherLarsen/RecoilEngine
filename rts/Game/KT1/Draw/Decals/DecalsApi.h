/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: what others ask of the decal system (replaces GG.Scorch, GG.Tracks and GG.TerrainDecals; EFFECTS 4, step
// D16). Draw side. While the system is not on, requests do nothing and ScorchDeath answers false.
//
// Lua (dev scenes only, unsynced), Spring.KT1.FxDecals (Spring.KT1.Decals is Draw/Rnd005's):
//   ScorchStats()   -> { created, merged, dropped, alive, scale, biome }
//   ScorchDeath(x, z, size, life s [, alpha]) -> placed (gfx_criteria_fx.lua's death marks; alpha left out: the mark's own)
//   TrackStats()    -> { created, dropped, capped, prints, scuffs, washes, luaMs, frames, tracksOn, alive, scale, walkers,
//                        hovers, rotors, treaders, cap, perFrame, fade, fadeFar }       luaMs: the engine pass's ms
//   Steps(unitID)   -> { contacts per leg } | nil
//   TerrainStats()  -> { created, dropped, byType, biome, done }
//   Info(handle) | Info(x, z) -> { handle, kind, x, z, size, cutoff, cutoffMu, life } | nil (x, z: the nearest decal); kind
//                      "scorch", "death", "weapon", "print", "scuff", "wash", "dressing" or "crater"; size, cutoff elmos;
//                      cutoffMu map units of camera zoom; life seconds (0: until removed). The engine's own tread tracks
//                      and structure plates are not listed (their cut-offs: SupComDecalCut.h)
//   Near(x, z, r)   -> { info, ... } nearest first, every decal of this system whose middle lies within r elmos

#ifndef KT1_DECALS_API_H
#define KT1_DECALS_API_H

#include <cstdint>
#include <span>
#include <string_view>

struct lua_State;

namespace KT1::Core::Fx { struct Scorch; }     // Core/FxEvents/FxEvent.h

namespace KT1::FxDecals {

struct DecalRequest;                  // DecalRequest.h

bool Active();
// Live atlas and all requested decal names ready for Submit.
bool CanSubmitTextures(std::span<const std::string_view> textures);
// another effect's own mark (a crater, a stain, a charged hit's burn): its handle, 0 when not placed
uint32_t Submit(const DecalRequest& request);
// a death mark of a diameter (elmos), life (s) and alpha (Draw/FxBuild's criteria); false: water, or marks are off
bool ScorchDeath(float x, float z, float size, float lifeS, float alpha);
// a mark with its own size, life and cut-off, as an effect's Scorch event brings it; false: the system is off
bool Lay(const Core::Fx::Scorch& mark);

void PushFxDecalsBridge(lua_State* L);   // fills Spring.KT1.FxDecals (Rule::PushLua)

} // namespace KT1::FxDecals

#endif
