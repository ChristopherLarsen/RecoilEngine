/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/PlantFall/RootDust.h"
#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {

// DESIGN: at most one replay of the freshest contact step. Discard on first view, rewind or stall.
inline bool FreshRoots(int32_t sample, int32_t previous, int32_t now) {
	constexpr float MAX_AGE_S = 0.2f;
	return previous >= 0 && sample > previous && sample <= now && now - sample <= Core::Rate::Steps(MAX_AGE_S);
}

// DESIGN: one brief non-additive puff at the torn root, drifting with the stem.
inline bool EmitRootDust(UnitFxState& s, const Frame& f, const Env& e, const Core::PlantFall::RootDust& root) {
	if (!e.gates.Open(Gate::Ambient) || f.scale <= 0.0f || !Made(s, Pool::SpriteDust)) return false;
	if (DetailOf(f.config, Distance(root.pos, e.camera), false, e.fullOpen, e.anyOpen) != DetailBand::Full) return false;
	if (!Core::Fx::Sees(root.seen, e.allyTeam, f.fullView) || !SeenAt(f, e, root.pos)) return false;
	auto& pool = PoolIn(s, Pool::SpriteDust);
	if (pool.full && f.time.now < pool.fullUntil) return false;
	if (!AdmitOrSkip(e, Core::Fx::Priority::Ambient)) return false;

	const auto biome = e.world.biomeAt ? e.world.biomeAt(e.world.ctx, root.pos) : e.biome;
	const Rgb tint = DustColour(f, biome);
	ParticleAdd p;
	// DESIGN: lift the early curl clear of the tracks while its edge still touches the root.
	p.pos = Up(root.pos, 3.0f);
	p.vel = {root.dx * 8.0f, 10.0f, root.dz * 8.0f};
	p.birth = f.time.now;
	p.life = 0.55f;
	p.size0 = 3.5f;
	p.size1 = 9.0f;
	p.color = {tint.r, tint.g, tint.b, 0.60f};
	return KT1::FxDraw::AddParticle(pool, p) >= 0;
}

} // namespace KT1::UnitFx
