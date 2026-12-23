/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: ParticleRoom - what an effect may still put out when the particles near their limit (MaxParticles).
// PARITY: the original has one pool for all effects. What lives is never removed; nothing is refused while there is room; when it runs out
//   only the new particles that do not fit are dropped, and an emitter goes on, so its later ones come in as soon as room is made
//   (faf-re particles/ParticleRenderBuckets.cpp:560-585, 593-633). The limit itself is ours, by preset (Codex ruling 538).
// No engine include, no allocation.

#ifndef KT1_CORE_PROJECTILES_PARTICLE_ROOM_H
#define KT1_CORE_PROJECTILES_PARTICLE_ROOM_H

#include <algorithm>
#include <cstdint>

namespace KT1::Core::Projectiles {

constexpr int32_t ParticleRoom(int32_t limit, int32_t living) { return std::max<int32_t>(limit - living, 0); }

// of the particles a layer wants, those that come out
constexpr int32_t ParticlesLetIn(int32_t wanted, int32_t room) { return std::clamp<int32_t>(wanted, 0, std::max<int32_t>(room, 0)); }

// a layer that only starts others later (an emitter) is no particle: it is made without room too, and those others are judged when they start.
// A limit of 0 turns particles off, and the emitters with them.
constexpr bool LayerLetIn(bool startsOthers, int32_t limit, int32_t room) { return room > 0 || (startsOthers && limit > 0); }

// PARITY (faf-re CEfxEmitter.cpp:561-567, 610-650, 1139): an emitter lets nothing out while no camera sees the 5 map units round it, so hits
// elsewhere take no room from those in view. A layer that starts others is made all the same: each of those is asked for when it starts.
constexpr float SEEN_RADIUS_MU = 5.0f;
// PARITY (faf-re CEfxEmitter.cpp:571-601): in view, the point must also be in the watching army's sight now, whoever fired. `inSight` is asked
// only for what is in view.
template<class Sight> bool HitSeen(bool inView, const Sight& inSight) { return inView && inSight(); }
// The army's sight of a hit now. The engine drops a dead unit's sight 1.5 s after the kill; PARITY: the original's goes when the unit is removed, so
// the late blasts of a long death are seen: `recon` 2 (the coverage rule's current vision, DS-000035) counts too, for a point not under water.
constexpr bool HitSighted(bool engineSight, bool underWater, int32_t recon) { return engineSight || (!underWater && recon == 2); }
constexpr bool LayerAsked(bool seen, bool startsOthers, bool alwaysMade) { return seen || startsOthers || alwaysMade; }

// PARITY (faf-re CEfxEmitter.cpp:544-602, 610-645): sight is asked when a particle comes out, not when it is drawn. A layer whose sight was asked
// then (`asked`), or that never asks (`alwaysMade`), is drawn to its end; any other goes by the sight of its place now.
constexpr bool DrawnToItsEnd(bool asked, bool alwaysMade) { return asked || alwaysMade; }
template<class Sight> bool EffectDrawn(bool toItsEnd, const Sight& seenNow) { return toItsEnd || seenNow(); }

} // namespace KT1::Core::Projectiles

#endif // KT1_CORE_PROJECTILES_PARTICLE_ROOM_H
