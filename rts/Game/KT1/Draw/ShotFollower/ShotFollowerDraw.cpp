/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ShotFollower: its renderers and the order the pools are drawn in (LUA-FREE D05; Initialize and DrawWorld of
// LuaRules/Gadgets/gfx_shots.lua).

#include "Game/KT1/Draw/ShotFollower/ShotSystem.h"

#include <string>

#include "System/Misc/SpringTime.h"

namespace KT1::ShotFollower {
namespace {
using KT1::FxDraw::BodyLook;

constexpr const char* BODY_NAMES[] = {"capsule", "glow", "bomb"};     // DESIGN: in the order of BodyLook
constexpr const char* GLOW_RECIPE = "plasma.";                         // DESIGN: whose body pulse the glow pool takes

std::string PoolName(const std::string& part) { return "ShotFollower." + part; }
} // namespace

bool System::MakeRenderers() {
	for (const NamedRibbons& n : state.ribbons) {
		const RibbonPair& pair = ribbonRenderers.emplace_back(RibbonPair{
			std::make_unique<KT1::FxDraw::RibbonRenderer>(), std::make_unique<KT1::FxDraw::RibbonRenderer>()});
		if (!pair.core->Init(PoolName(n.look).c_str(), n.core.config, true)
			|| !pair.head->Init(PoolName(n.look + ".head").c_str(), n.head.config, true))
			return false;
	}
	for (size_t i = 0; i < bodyRenderers.size(); ++i)
		if (!bodyRenderers[i].Init(PoolName(BODY_NAMES[i]).c_str(), static_cast<BodyLook>(i), "", config.track.bodies_max, true))
			return false;
	if (state.prims.max > 0 && !primRenderer.Init(state.prims.max)) return false;
	for (size_t i = 0; i < puffRenderers.size(); ++i)
		if (!puffRenderers[i].Init(PoolName("puffs." + std::to_string(i)).c_str(), state.puffs[i].config, true)) return false;
	for (const LayerPool& p : state.layers) {
		if (p.pool.config.texture.empty()) return false;
		auto& renderer = layerRenderers.emplace_back(std::make_unique<KT1::FxDraw::ParticleRenderer>());
		if (!renderer->Init(PoolName("layer." + p.code).c_str(), p.pool.config, true)) return false;
	}
	glowPulse = 0.0f;
	for (const ShotRecipe& r : config.recipes)
		if (r.name.rfind(GLOW_RECIPE, 0) == 0 && r.body.on) {
			glowPulse = r.body.pulse;
			break;
		}
	return true;
}

void System::KillRenderers() {
	for (RibbonPair& pair : ribbonRenderers) {
		pair.core->Kill();
		pair.head->Kill();
	}
	ribbonRenderers.clear();
	for (auto& r : bodyRenderers) r.Kill();
	primRenderer.Kill();
	for (auto& r : puffRenderers) r.Kill();
	for (auto& r : layerRenderers) r->Kill();
	layerRenderers.clear();
}

// the ribbon pools of one blend: the plain look of that name first, then the looks of their own on its base
void System::DrawRibbons(const DrawContext& ctx, bool smoke) {
	const char* plain = smoke ? "smoke" : "hot";
	for (const bool base : {true, false}) {
		for (size_t i = 0; i < ribbonRenderers.size(); ++i) {
			NamedRibbons& n = state.ribbons[i];
			if ((n.look == plain) != base || (n.core.config.look == "smoke") != smoke) continue;
			ribbonRenderers[i].core->Draw(n.core, ctx.facts, clock.now, clock.simNow);
			ribbonRenderers[i].head->Draw(n.head, ctx.facts, clock.now, clock.simNow);
		}
	}
}

void System::DrawPrims(const DrawContext& ctx) {
	RebuildPrims(state, config, ctx.facts.StepFraction());
	state.stats.primsDrawn = static_cast<uint32_t>(primRenderer.Draw(state.prims.items, ctx.facts));
	state.stats.prims += state.stats.primsDrawn;
}

// alpha smoke first, bodies and bubbles, then everything additive
void System::DrawAll(const DrawContext& ctx) {
	const spring_time from = spring_gettime();
	if (primProofOnly) {
		DrawPrims(ctx);
		costs.drawMs += (spring_gettime() - from).toMilliSecsf();
		++costs.draws;
		return;
	}
	RebuildRibbonHeads(state, config, ctx.facts.StepFraction(), clock.now);
	const float since = clock.now > bodiesAt ? clock.now - bodiesAt : 0.0f;
	const auto bodies = [&](BodyLook look, float pulse) {
		const size_t i = static_cast<size_t>(look);
		bodyRenderers[i].Draw(state.bodies[i], ctx.facts, clock.now, pulse, since);
	};
	DrawRibbons(ctx, true);
	puffRenderers[0].Draw(state.puffs[0], ctx.facts, clock.now);     // DESIGN: smoke
	bodies(BodyLook::Capsule, 0.0f);
	bodies(BodyLook::Bomb, 0.0f);
	puffRenderers[2].Draw(state.puffs[2], ctx.facts, clock.now);     // DESIGN: bubble
	DrawRibbons(ctx, false);
	DrawPrims(ctx);
	puffRenderers[1].Draw(state.puffs[1], ctx.facts, clock.now);     // DESIGN: glow
	for (size_t i = 0; i < layerRenderers.size(); ++i)               // darkening pools come first in the list
		layerRenderers[i]->Draw(state.layers[i].pool, ctx.facts, clock.now);
	bodies(BodyLook::Glow, glowPulse);
	costs.drawMs += (spring_gettime() - from).toMilliSecsf();
	++costs.draws;
}

} // namespace KT1::ShotFollower
