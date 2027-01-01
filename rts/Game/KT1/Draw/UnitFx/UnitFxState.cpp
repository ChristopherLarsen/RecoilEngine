/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: the functions of UnitFxState.h (LUA-FREE D03). Each calls the logic of UnitFxLogic.h with every switch open,
// no budget and nothing to ask the caller (UnitFxLogic.h's Env defaults); the system itself calls the logic with its Env.
// What these cannot say, and so do not do: the walker cap, the unit's own heights and faction at emit time, the local
// ally team (a seen mask counts only with a full view), the criteria effects and the biome's scars (the meadow's).

#include "Game/KT1/Draw/UnitFx/UnitFxState.h"

#include <algorithm>
#include <string>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

constexpr uint32_t SEED = 1;     // DESIGN: every draw reseeds from what it is about; this is the state before any

// the recipes, resolved for this one call
struct Plain {
	explicit Plain(const Frame& f) : book(MakeBook(f.config)), scars{"mainscar_1", "mainscar_2", "mainscar_3", "mainscar_4"} {
		env.book = &book;
		env.scars = scars;
	}
	Book book;
	std::string scars[4];            // DESIGN: the meadow's four
	Env env;
};

} // namespace

void ClearViewPools(UnitFxState& s) {
	for (auto& pool : s.pools) KT1::FxDraw::ClearPool(pool);
	// A ribbon retains both the drawn path and the endpoint for the next segment.
	KT1::FxDraw::ClearRibbons(s.contrails);
	s.tails.clear();
}

// DESIGN: pools whose look is made in code: the config needs no row for them, but one of the same name replaces them
static KT1::FxDraw::ParticlePoolConfig BuiltIn(Pool which) {
	KT1::FxDraw::ParticlePoolConfig pool;
	pool.max = 0;     // any other pool the config does not name is not made
	if (which == Pool::Signal) {
		pool.max = 1024;      // the most structures with an ambient look (80 at full effects) times the 8 arcs of one alive
		pool.look = "arcs";
		pool.grow = 1.0f;
	}
	if (which == Pool::HoverGlow) {
		pool.max = 1024;      // 6 alive a unit
		pool.look = "glow";
		pool.flat = true;
	}
	return pool;
}

void InitState(UnitFxState& s, const UnitFxConfig& c, int32_t maxUnits) {
	for (int i = 0; i < static_cast<int>(Pool::Count); i++) {
		KT1::FxDraw::ParticlePoolConfig pool = BuiltIn(static_cast<Pool>(i));
		for (const NamedPool& row : c.pools)
			if (row.name == PoolName(static_cast<Pool>(i))) pool = row.pool;
		KT1::FxDraw::InitPool(s.pools[i], pool);
	}
	KT1::FxDraw::RibbonPoolConfig ribbons;
	ribbons.look = "smoke";
	ribbons.max = std::max(c.trails.contrail_segments, 0);
	KT1::FxDraw::InitRibbons(s.contrails, ribbons);
	s.tails.clear();
	s.random.Seed(SEED);
	s.damaged.Init(maxUnits);
	s.key.Init(s.damaged);
	s.health.Init(s.damaged);
	s.since.Init(s.damaged);
	s.plays.Init(s.damaged);
	s.hit.Init(s.damaged, -1);
	s.hits.clear();
	s.nextEmit.Init(s.damaged);
	s.size.Init(s.damaged, 1.0f);
	s.pos.Init(s.damaged);
	s.nextPoll = s.nextAmbientPoll = 0.0f;
	s.motion.assign(static_cast<size_t>(std::max(maxUnits, 0)), MoveHistory{});
	s.movers.clear();
	s.ambient.clear();
	s.lingering.clear();
	s.charging.clear();
	s.teleports.clear();
	s.sacrifices.clear();
	s.remnants.clear();
	s.falling.clear();
	s.craters.clear();
	s.burning.clear();
	s.burnt.clear();
	s.dotTicksThisFrame = 0;
	s.dotFrame = 0;
}

void PollDamage(UnitFxState& s, const Frame& f, std::span<const SeenUnit> units) {
	Plain p(f);
	PollDamage(s, f, p.env, units);
}

void PollAmbient(UnitFxState& s, const Frame& f, std::span<const SeenUnit> structures) {
	Plain p(f);
	PollAmbient(s, f, p.env, structures);
}

void EmitDamage(UnitFxState& s, const Frame& f) {
	Plain p(f);
	EmitDamage(s, f, p.env);
}

void EmitAmbient(UnitFxState& s, const Frame& f, std::span<const SeenUnit> structures) {
	Plain p(f);
	EmitAmbient(s, f, p.env, structures);
}

void EmitTimed(UnitFxState& s, const Frame& f) {
	Plain p(f);
	DecalOut out;
	EmitLingering(s, f, p.env);
	EmitTeleports(s, f, p.env);
	EmitFalling(s, f, p.env);
	EmitCharges(s, f, p.env);
	EmitTrees(s, f, p.env, out);
}

void EmitPieceTrails(UnitFxState& s, const Frame& f, std::span<const Core::Fx::ShotSample> pieces) {
	Plain p(f);
	EmitPieceTrails(s, f, p.env, pieces, {});
}

void EmitWreckTrails(UnitFxState& s, const Frame& f, std::span<const Core::Fx::FeatureFxSample> wrecksInAir) {
	Plain p(f);
	EmitWreckTrails(s, f, p.env, wrecksInAir);
}

void EmitContrails(UnitFxState& s, const Frame& f, std::span<const SeenUnit> aircraft) {
	Plain p(f);
	EmitContrails(s, f, p.env, aircraft);
}

void EmitExhaust(UnitFxState& s, const Frame& f, std::span<const SeenUnit> aircraft) {
	Plain p(f);
	EmitExhaust(s, f, p.env, aircraft);
}

void Footfall(UnitFxState& s, const Frame& f, const Vec3& foot, float groundY, Core::Fx::SizeBucket size, int32_t legs,
	int32_t step, const float biomeRgb[3]) {
	Plain p(f);
	Footfall(s, f, p.env, foot, groundY, size, legs, step, biomeRgb);
}

void OnTeleport(UnitFxState& s, const Frame& f, const Core::Fx::Teleport& e, Core::Fx::Faction faction, bool allied) {
	Plain p(f);
	OnTeleport(s, f, p.env, e, faction, allied);
}

void OnSacrifice(UnitFxState& s, const Frame& f, const Core::Fx::Sacrifice& e, bool seen) {
	Plain p(f);
	OnSacrifice(s, f, p.env, e, seen);
}

void OnRemnant(UnitFxState& s, const Frame& f, const Core::Fx::Remnant& e) {
	Plain p(f);
	OnRemnant(s, f, p.env, e);
}

void OnCrash(UnitFxState& s, const Frame& f, const Core::Fx::Crash& e) {
	Plain p(f);
	OnCrash(s, f, p.env, e);
}

void OnChargeFired(UnitFxState& s, const Frame& f, const Core::TimedRules::ChargeFired& e) {
	Plain p(f);
	OnChargeFired(s, f, p.env, e);
}

void OnDotTick(UnitFxState& s, const Frame& f, const Core::Damage::DotTick& e, const Vec3& at, float) {
	Plain p(f);     // the area's radius is the event's, as the Lua's
	OnDotTick(s, f, p.env, e, at);
}

void OnBlast(UnitFxState& s, const Frame& f, const BlastIn& in, std::span<const BurnCandidate> plants,
	std::vector<MarkAsk>& marks, std::vector<int32_t>& newCraters) {
	Plain p(f);
	DecalOut out;
	OnBlast(s, f, p.env, in, plants, out);
	for (const MarkWant& w : out.wanted) {
		if (w.request.kind == KT1::FxDecals::MarkKind::Crater) newCraters.push_back(w.ring);
		else marks.push_back({w.request.x, w.request.z, w.request.halfX, s.craters[static_cast<size_t>(w.ring)].life});
	}
}

int32_t CapAt(const std::vector<CapPoint>& points, float scale) {
	if (scale <= 0.0f || points.empty()) return 0;
	for (size_t i = 1; i < points.size(); i++) {
		const CapPoint& a = points[i - 1];
		const CapPoint& b = points[i];
		if (scale > b.scale) continue;
		const float t = b.scale > a.scale ? (scale - a.scale) / (b.scale - a.scale) : 1.0f;
		return static_cast<int32_t>(std::floor(static_cast<float>(a.units) + static_cast<float>(b.units - a.units) * t + 0.5f));   // DESIGN: 0.5 rounds to the nearest
	}
	return points.back().units;
}

} // namespace KT1::UnitFx
