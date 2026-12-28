/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/PlantFall/RootDust.h"
#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {

// DESIGN: one brief non-additive puff at the torn root, drifting with the stem.
// Drop old contacts after a stall instead of replaying a trail through the forest.
inline bool EmitRootDust(UnitFxState& s, const Frame& f, const Env& e, const Core::PlantFall::RootDust& root) {
	constexpr float MAX_AGE_S = 0.2f;
	if (root.step > f.time.step || f.time.step - root.step > Core::Rate::Every(MAX_AGE_S)) return false;
	if (!e.gates.Open(Gate::Ambient) || !Made(s, Pool::SpriteDust) || root.pos.y < 0.0f) return false;
	if (DetailOf(f.config, Distance(root.pos, e.camera), false, e.fullOpen, e.anyOpen) != DetailBand::Full) return false;
	if (!Core::Fx::Sees(root.seen, e.allyTeam, f.fullView) || !SeenAt(f, e, root.pos)) return false;
	if (!AdmitOrSkip(e, Core::Fx::Priority::Ambient)) return false;

	const auto biome = e.world.biomeAt ? e.world.biomeAt(e.world.ctx, root.pos) : e.biome;
	const Rgb tint = DustColour(f, biome);
	ParticleAdd p;
	p.pos = Up(root.pos, 1.5f);
	p.vel = {root.dx * 5.0f, 7.0f, root.dz * 5.0f};
	p.birth = f.time.now;
	p.life = 0.55f;
	p.size0 = 2.5f;
	p.size1 = 9.0f;
	p.color = {tint.r, tint.g, tint.b, 0.48f};
	return KT1::FxDraw::AddParticle(PoolIn(s, Pool::SpriteDust), p) >= 0;
}

} // namespace KT1::UnitFx
