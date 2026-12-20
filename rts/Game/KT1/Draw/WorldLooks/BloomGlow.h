/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 bloom from the glow mask (audit-team-color-emissive-bloom TCB-05, audit-sky-fog-lighting SFL-13).
// PARITY: the original's mesh pass writes glow into the frame alpha (the emissive channel plus a 0.01 floor), and its
// glow copy keeps saturate((alpha - 0.02) * 2.0); only that blooms. Ours: the opaque model pass writes the emissive
// channel into the frame alpha (ModelFragProgGL4.glsl), the bloom clears the alpha before the models and takes the mask
// right after them (KT1Bloom.cpp), and its bright pass weights the colour by Mask(alpha). The shaders compute the same.
// Hooks: GlowClear and GlowSnapshot, called from CWorldDrawer::DrawOpaqueObjects around the opaque models.

#ifndef KT1_BLOOM_GLOW_H
#define KT1_BLOOM_GLOW_H

#include <algorithm>

namespace KT1::BloomGlow {

constexpr float FLOOR = 0.01f;    // PARITY: glowMinimum, added to a model's glow
constexpr float CUT = 0.02f;      // PARITY: the glow copy's threshold
constexpr float SCALE = 2.0f;     // PARITY: GlowCopyScale

// what an opaque model writes into the frame alpha for an emissive texel value
inline float ModelGlow(float emissive) { return std::clamp(emissive, 0.0f, 1.0f - FLOOR) + FLOOR; }

// the bloom weight of a frame alpha: 0 for anything drawn without glow (cleared to 0, or the bare floor)
inline float Mask(float alpha) { return std::clamp((alpha - CUT) * SCALE, 0.0f, 1.0f); }

void GlowClear();      // KT1Bloom.cpp: before the opaque models; nothing when the bloom is off
void GlowSnapshot();   // KT1Bloom.cpp: after the opaque models

} // namespace KT1::BloomGlow

#endif
