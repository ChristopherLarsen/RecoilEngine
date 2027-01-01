/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// ShotFollower configuration, pool setup and recipe coverage.

#include "Game/KT1/Draw/ShotFollower/ShotTrackParts.h"

#include <algorithm>
#include <iterator>

#include "Game/KT1/Core/ShotFollower/FarShots.h"
#include "Game/KT1/Data/Config.h"

namespace KT1::ShotFollower {

void SetFarTrail(FollowerConfig& config, bool snow) {
	namespace Far = Core::FarShots;
	RibbonPart& p = config.farTrail;
	p = {};
	p.on = true;
	p.look = "smoke";                 // drawn over the ground, not added to it: additive white or grey is lost on snow
	p.smoke = true;
	p.w0 = p.w1 = Far::TRAIL_HALF_WIDTH;
	p.life = 1.0f;                    // DESIGN: for a shot that stands still; else by length
	p.length = Far::TRAIL_ELMOS;
	p.min_px = Far::TRAIL_MIN_PX;
	const float (&rgba)[4] = snow ? Far::SNOW_TRAIL : Far::TRAIL;
	std::copy(std::begin(rgba), std::end(rgba), std::begin(p.rgba));
}

Data::Report ReadFollowerConfig(std::optional<std::string_view> text, Data::Strictness strictness, FollowerConfig& target) {
	if (text) return Data::ParseInto(*text, strictness, target);
	Data::Report report;
	report.strictness = strictness;
	report.Error("", "file not found in the game archive");
	return report;
}

Core::Fx::RosterKey WeaponRecipeKey(const FxDraw::KeyTable& keys, const Core::Fx::WeaponFx& weapon) {
	if (weapon.fxClass[0] == 0) return Core::Fx::NO_KEY;
	constexpr const char* FACTIONS[] = {"hum", "ara", "gry", "had"};  // DESIGN: in the order of Core::Fx::Faction
	constexpr const char* TIERS[] = {"s", "m", "l", "xl"};            // DESIGN: in the order of Core::Fx::Tier
	const size_t faction = std::min(static_cast<size_t>(weapon.faction), std::size(FACTIONS) - 1);
	const size_t tier = std::min(static_cast<size_t>(weapon.tier), std::size(TIERS) - 1);
	const std::string name = std::string(weapon.fxClass) + "." + FACTIONS[faction] + "." + TIERS[tier];
	if (weapon.fxVariant[0] != 0) {
		const Core::Fx::RosterKey variant = FxDraw::KeyOf(keys, name + "." + weapon.fxVariant);
		if (variant != Core::Fx::NO_KEY) return variant;
	}
	return FxDraw::KeyOf(keys, name);
}

int CommanderKind(const Core::Fx::WeaponFx& weapon) {
	if (std::string_view(weapon.fxClass) != "cmdbolt") return -1;
	return std::string_view(weapon.fxVariant) == "charged" ? 1 : 0;
}

namespace {
using KT1::FxDraw::ParticlePoolConfig;

const char* LayerLook(const PoolLayer& spec) {
	return spec.dark != 0.0f ? "smoke" : (spec.stretch ? "spark" : "glow");
}

bool LayerPremultiplied(const PoolLayer& spec) { return spec.dark == 0.0f && !spec.straight; }

// This checks the configured pool. System::PrepareDraw also requires its texture and shader before Ready.
bool LayerPoolMatches(const FollowerState& s, const PoolLayer& spec) {
	if (spec.code.empty() || spec.file.empty() || spec.grid_cols <= 0 || spec.grid_rows <= 0
		|| spec.ramp.size() != KT1::FxDraw::RAMP_KEYS
		|| !std::any_of(spec.ramp.begin(), spec.ramp.end(), [](const RampColour& key) { return key.rgba[3] > 0.0f; })
		|| (spec.dark == 0.0f && spec.gain <= 0.0f))
		return false;
	for (const LayerPool& layer : s.layers) {
		if (layer.code != spec.code) continue;
		const ParticlePoolConfig& c = layer.pool.config;
		return !layer.pool.slots.empty() && c.texture == spec.file && c.look == LayerLook(spec)
			&& c.grid_cols == spec.grid_cols && c.grid_rows == spec.grid_rows
			&& c.premul == LayerPremultiplied(spec) && c.flat == spec.flat && c.spin == spec.spin && c.elong == spec.elong && c.grow == spec.grow
			&& std::equal(spec.ramp.begin(), spec.ramp.end(), c.ramp.begin(), c.ramp.end(),
				[](const RampColour& key, const KT1::FxDraw::RampKey& bound) {
					return std::equal(std::begin(key.rgba), std::end(key.rgba), std::begin(bound.rgba));
				});
	}
	return false;
}

bool LayerBirths(const PoolLayer& spec) {
	return spec.life[0] > 0.0f && spec.life[1] >= spec.life[0]
		&& spec.size0[0] >= 0.0f && spec.size0[1] >= spec.size0[0]
		&& spec.size1[0] >= 0.0f && spec.size1[1] >= spec.size1[0] && (spec.size0[1] > 0.0f || spec.size1[1] > 0.0f)
		&& !spec.births.empty() && std::all_of(spec.births.begin(), spec.births.end(),
			[](const Birth& birth) { return birth.at_s >= 0.0f && birth.count > 0; });
}

void AddLayerPool(FollowerState& s, const FollowerConfig& c, const PoolLayer& spec) {
	if (Parts::LayerPoolOf(s, spec.code) != nullptr) return;     // layers of one code share a pool
	ParticlePoolConfig config;
	config.max = c.track.layer_pool_max;
	config.look = LayerLook(spec);
	config.texture = spec.file;
	config.grid_cols = spec.grid_cols;
	config.grid_rows = spec.grid_rows;
	config.premul = LayerPremultiplied(spec);
	for (const RampColour& key : spec.ramp)
		config.ramp.push_back({{key.rgba[0], key.rgba[1], key.rgba[2], key.rgba[3]}});
	config.ramp_only = true;
	config.flat = spec.flat;
	config.lift = spec.flat ? 1.0f : 0.0f;     // DESIGN (gfx_shots.lua PFX.Pool)
	config.pull = spec.flat ? 0.0f : 0.5f;     // DESIGN (gfx_shots.lua PFX.Pool)
	config.spin = spec.spin;
	config.elong = spec.elong;
	config.grow = spec.grow;
	s.layers.push_back({spec.code, {}});
	KT1::FxDraw::InitPool(s.layers.back().pool, config);
}

// the darkening pools first (they draw before the additive ones)
void InitLayerPools(FollowerState& s, const FollowerConfig& c) {
	s.layers.clear();
	for (const bool dark : {true, false}) {
		const auto add = [&](const std::vector<PoolLayer>& list) {
			for (const PoolLayer& spec : list)
				if ((spec.dark != 0.0f) == dark) AddLayerPool(s, c, spec);
		};
		for (const ShotRecipe& r : c.recipes) {
			add(r.muzzle); add(r.land); add(r.unit_hit); add(r.water); add(r.underwater); add(r.air); add(r.fragments); add(r.puffs.pfx);
			add(r.enter_layers); add(r.exit_layers);
			for (const PuffStream& stream : r.extra_puffs) add(stream.pfx);
		}
	}
}

void AddRibbons(FollowerState& s, const FollowerConfig& c, const std::string& name, KT1::FxDraw::RibbonPoolConfig config) {
	s.ribbons.push_back({name, {}, {}, {}});
	NamedRibbons& n = s.ribbons.back();
	KT1::FxDraw::InitRibbons(n.core, config);
	config.head = true;
	config.max = c.track.bodies_max;
	KT1::FxDraw::InitRibbons(n.head, config);
	n.continuations.assign(n.head.slots.size(), 0);
}
} // namespace

void InitFollower(FollowerState& s, const FollowerConfig& c, int32_t maxProjectiles) {
	ShotTracks& t = s.tracks;
	t.shots.Init(maxProjectiles);
	Parts::ForEachColumn(t, [&t](auto& column) { column.Init(t.shots); });
	s.ribbons.clear();
	for (const RibbonLookRow& row : c.ribbon_looks) AddRibbons(s, c, row.name, row.pool);
	for (const char* name : {"hot", "smoke"}) {     // the two every look may name
		if (Parts::RibbonsOf(s, name) != nullptr) continue;
		KT1::FxDraw::RibbonPoolConfig config;
		config.look = name;
		config.max = c.track.ribbons_max;
		AddRibbons(s, c, name, config);
	}
	for (auto& list : s.bodies) KT1::FxDraw::InitBodies(list, c.track.bodies_max);
	const bool hasPrims = std::any_of(c.recipes.begin(), c.recipes.end(), [](const ShotRecipe& recipe) { return Parts::CanDrawPrim(recipe.prim); });
	s.prims.max = hasPrims ? std::max(0, std::min(c.track.scan_max, maxProjectiles)) : 0;
	s.prims.items.clear();
	s.prims.items.reserve(static_cast<size_t>(s.prims.max));
	const struct { const char* look; int32_t max; } puffs[3] = {{"smoke", c.track.smoke_puffs_max},
		{"glow", c.track.glow_puffs_max}, {"bubble", c.track.bubble_puffs_max}};
	for (int i = 0; i < 3; ++i) {     // DESIGN: the three puff pools
		ParticlePoolConfig config;
		config.look = puffs[i].look;
		config.max = puffs[i].max;
		KT1::FxDraw::InitPool(s.puffs[i], config);
	}
	InitLayerPools(s, c);
	s.stains.clear();
	s.stains.reserve(static_cast<size_t>(std::max(c.track.stains_max, 0)) * 2);     // DESIGN: room for run-out stains
	s.glows.clear();
	s.glows.reserve(static_cast<size_t>(std::max(c.track.scan_max, 0)));
	s.plan.clear();
	s.plan.reserve(static_cast<size_t>(std::max(c.track.scan_max, 0)));
	s.order.assign(static_cast<size_t>(std::max(c.track.scan_max, 0)), 0);
	s.puffBudget.Init(c.plan, 0);
	s.stats = {};
}

RecipeCoverage DescribeRecipeCoverage(const FollowerState& state, const ShotRecipe& r, bool stainsReady) {
	const auto ribbonPool = [&](std::string_view name, bool withHead) {
		return std::any_of(state.ribbons.begin(), state.ribbons.end(), [&](const NamedRibbons& n) {
			return n.look == name && !n.core.slots.empty() && (!withHead || !n.head.slots.empty())
				&& (n.core.config.look == "hot" || n.core.config.look == "smoke");
		});
	};
	const auto puffPool = [&](std::string_view name) {
		const int index = Parts::PuffIndex(name);
		return index != Parts::NO_PUFF && !state.puffs[index].slots.empty();
	};
	const auto dimensions = [](const auto& p, float start, float end) {
		return p.life > 0.0f && start >= 0.0f && end >= 0.0f && (start > 0.0f || end > 0.0f);
	};
	const auto sized = [&](const auto& p, float start, float end) {
		return dimensions(p, start, end) && p.rgba[3] > 0.0f;
	};
	const auto strip = [&](const RibbonPart& p) {
		// Transparent source strips still take their slot in the plan and must retain their configured pool.
		return p.on && dimensions(p, p.w0, p.w1) && p.rgba[3] >= 0.0f && ribbonPool(p.look, true);
	};
	const auto stream = [&](const PuffStream& p, bool extra) {
		const bool hasCadence = p.every_s > 0.0f || (!extra && p.rate > 0.0f);
		if (!hasCadence || !dimensions(p, p.s0, p.s1)) return false;
		if (p.pfx.empty()) return p.rgba[3] >= 0.0f && puffPool(p.pool);
		// Each stream submits to one textured pool, and no colour comes from the analytic puff.
		return p.pfx.size() == 1 && LayerPoolMatches(state, p.pfx.front());
	};
	const auto layers = [&](const std::vector<PoolLayer>& list) {
		return std::count_if(list.begin(), list.end(), [&](const PoolLayer& spec) {
			return LayerBirths(spec) && LayerPoolMatches(state, spec);
		});
	};
	const auto burst = [&](const Burst& p) { return sized(p, p.s0, p.s1); };

	RecipeCoverage out;
	out.ribbon = strip(r.ribbon);
	out.dash = out.ribbon && strip(r.dash);
	out.thread = out.ribbon && strip(r.thread);
	out.wake = r.wake.on && r.wake.max_depth > 0.0f && sized(r.wake, r.wake.w0, r.wake.w1)
		&& ribbonPool(r.wake.look, false);
	out.puffs = stream(r.puffs, false);
	out.pfx.trail = out.puffs && !r.puffs.pfx.empty();
	for (const PuffStream& p : r.extra_puffs) {
		if (!stream(p, true)) continue;
		++out.extraPuffs;
		if (!p.pfx.empty()) ++out.pfx.extraPuffs;
	}
	out.pfx.muzzle = layers(r.muzzle);
	out.pfx.land = layers(r.land);
	out.pfx.unit = layers(r.unit_hit);
	out.pfx.frag = layers(r.fragments);
	out.enterWater = std::count_if(r.enter_water.begin(), r.enter_water.end(), [&](const Burst& p) {
		return p.count > 0 && burst(p) && puffPool(p.pool);
	});

	const BodyPart& body = r.body;
	const bool bodyLook = body.look == "capsule" || body.look == "glow" || body.look == "bomb";
	out.body = body.on && bodyLook && body.length > 0.0f && body.width > 0.0f && body.rgba[3] > 0.0f;
	out.prim = state.prims.max > 0 && Parts::CanDrawPrim(r.prim);
	out.glow = r.glow_radius > 0.0f && r.glow_amount > 0.0f && (out.body || out.ribbon);

	const bool bubble = puffPool("bubble"), glow = puffPool("glow"), smoke = puffPool("smoke");
	out.arc = r.family && r.arc.on && sized(r.arc, r.arc.w0, r.arc.w1) && r.arc.length > 0.0f
		&& r.arc.every_s > 0.0f && r.arc.pieces > 0 && r.arc.pieces <= MAX_ARC_PIECES && ribbonPool("hot", false);
	out.waves = r.family && r.waves.every_s > 0.0f && burst(r.waves) && bubble;
	out.implode = r.family && r.implode.every_s > 0.0f && r.implode.count > 0 && burst(r.implode) && glow;
	out.core = r.family && r.core_size > 0.0f && r.core_colour[3] > 0.0f && smoke;

	if (const ImpactPart& hit = r.impact; hit.on) {
		out.impact.implode = hit.implode && hit.implosion.count > 0 && burst(hit.implosion) && glow;
		out.impact.shrink = burst(hit.shrink) && bubble;
		out.impact.release = hit.release.count > 0 && burst(hit.release) && glow && bubble;
		out.impact.waves = hit.waves.count > 0 && burst(hit.waves) && bubble;
		out.impact.stain = hit.stain_size > 0.0f && hit.stain_life > 0.0f && stainsReady;
	}
	return out;
}

} // namespace KT1::ShotFollower
