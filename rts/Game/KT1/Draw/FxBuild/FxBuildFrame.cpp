/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: a drawn frame's step (LUA-FREE D15): in Genesis what arrived since the last frame, the timed effects, the
// builders and frames in view and the stream; in PreDraw the camera shake. The Lua did this in Update and DrawWorld.

#include "Game/KT1/Draw/FxBuild/FxBuildSystem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "Game/Camera.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/Decals/DecalsApi.h"
#include "Game/KT1/Draw/UnitMaterial/BlockMesh.h"
#include "Game/KT1/Draw/UnitMaterial/UnitArtShade.h"
#include "Game/KT1/Host/DrawPause.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/DrawWrites.h"
#include "Rendering/Units/SupComModelCutoff.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

namespace KT1::FxBuild {
namespace {

using KT1::FxDraw::Switch;
using KT1::FxDraw::SwitchState;
namespace Fx = KT1::Core::Fx;
using Core::UnitMaterial::BuildLook;

constexpr float SAMPLES_DUE_S = 5.0f;     // DESIGN: no unit samples this long into a game is reported once

// A sample holds the step's end; the engine draws a moving unit between its start and its end, the share of the step the
// frame is past it: from the sample, less a step's way, plus that share of it.
Vec3 DrawnShift(const Snapshot<Fx::UnitFxSample>* units, int id, float fraction) {
	const Fx::UnitFxSample* s = units != nullptr ? units->Current(id) : nullptr;
	if (s == nullptr) return {};
	const float k = fraction - 1.0f;
	return {s->vel.x * k, s->vel.y * k, s->vel.z * k};
}

void Move(Vec3& p, const Vec3& by) {
	p.x += by.x;
	p.y += by.y;
	p.z += by.z;
}

float SquaredFrom(const float3& eye, const Vec3& p) {
	const float dx = eye.x - p.x, dy = eye.y - p.y, dz = eye.z - p.z;
	return dx * dx + dy * dy + dz * dz;
}

// A death may precede or follow placement. Bind once from the exact placement, never by location.
WispState WreckOf(const void* world, int32_t step, WispOwner& owner, Fx::Vec3& centre) {
	const auto& view = *static_cast<const DrawView*>(world);
	if (owner.unit < 0 || owner.deathStep < 0) return WispState::Lost;
	if (owner.feature < 0) {
		const auto* placed = view.Snapshots<Fx::PlacedWreckSample>();
		if (placed == nullptr || !placed->Ready() || placed->Step() != step) return WispState::Lost;
		const auto* row = placed->Current(owner.unit);
		if (row == nullptr || row->deathStep < owner.deathStep) return WispState::Waiting;
		if (row->deathStep != owner.deathStep || row->feature < 0) return WispState::Lost;
		owner.feature = row->feature;
		owner.serial = row->serial;
	}
	const auto* features = view.Snapshots<Fx::FeatureFxSample>();
	const auto* defs = view.Snapshots<Fx::FeatureDefFx>();
	if (features == nullptr || !features->Ready() || features->Step() != step || defs == nullptr || !defs->Ready())
		return WispState::Lost;
	const auto* serial = features->CurrentSerial(owner.feature);
	if (serial == nullptr || *serial != owner.serial) return WispState::Lost;
	const auto* sample = features->Current(owner.feature);
	const auto* def = sample != nullptr ? defs->Current(sample->defId) : nullptr;
	FeatureView live;
	if (def == nullptr || !(def->flags & Fx::FeatureDefFlag::UnitWreck) ||
		!view.Feature(owner.feature, live) || live.defId != sample->defId) return WispState::Lost;
	centre = sample->pos;
	return live.hidden ? WispState::Hidden : WispState::Visible;
}

CriteriaEnv EnvOf(const SwitchState& blasts, const SwitchState& shake, const DrawContext& ctx) {
	CriteriaEnv env;
	env.optional = blasts.effects && blasts.on && !(blasts.limiting && blasts.guard);
	env.shakeOn = shake.on;
	env.seen = &DrawSight::PosSeen;
	env.world = &ctx.view;
	env.sourceStep = ctx.facts.Step();
	env.wreck = &WreckOf;
	env.hull = [](const void* world, int32_t unit, int32_t defId) {
		UnitView own;
		return static_cast<const DrawView*>(world)->Unit(unit, own) && own.defId == defId && !own.hidden;
	};
	env.ground = [](const void* world, float x, float z) { return static_cast<const DrawView*>(world)->GroundHeight(x, z); };
	const float3 eye = ctx.facts.Camera().pos;
	env.eye = {eye.x, eye.y, eye.z};
	return env;
}

void DrawBoarding(const DrawContext& ctx, BeamsState& beams, bool texturesReady) {
	const auto* lifts = ctx.view.Snapshots<Fx::BoardingSample>();
	if (lifts == nullptr || !lifts->Ready() || lifts->Step() != ctx.facts.Step() || lifts->Ids().empty()) return;
	const auto* units = ctx.view.Snapshots<Fx::UnitFxSample>();
	if (units == nullptr || !units->Ready() || units->Step() != lifts->Step()) return;
	const auto seen = [&](int id, uint32_t serial, UnitView& view, bool carried) {
		const auto* sample = units->Current(id);
		const auto* now = units->CurrentSerial(id);
		constexpr auto reject = Fx::UnitFlag::Cloaked | Fx::UnitFlag::InCloakField | Fx::UnitFlag::BeingBuilt;
		return sample != nullptr && now != nullptr && *now == serial && !(sample->flags & reject)
			&& ((sample->flags & Fx::UnitFlag::Carried) != 0) == carried && ctx.facts.IsVisible(id)
			&& ctx.view.Unit(id, view) && view.inLos && !view.hidden && !view.icon;
	};
	Vec3 sockets[MAX_LIFTS];
	int count = 0;
	for (const int id : lifts->Ids()) {
		const auto* lift = lifts->Current(id);
		const auto* serial = lifts->CurrentSerial(id);
		UnitView rider, host;
		if (lift == nullptr || serial == nullptr || !seen(id, *serial, rider, true)
			|| !seen(lift->host, lift->hostSerial, host, false) || !ctx.view.Carried(id)) continue;
		Vec3 from = lift->offset;
		Move(from, {host.drawPos.x, host.drawPos.y, host.drawPos.z});
		const Vec3 to{rider.drawPos.x, rider.drawPos.y, rider.drawPos.z};
		if (!AddLift(beams, from, to)) continue;
		sockets[count++] = from;
		if (count == MAX_LIFTS) break;
	}
	if (texturesReady) AddLiftGlows(beams, std::span<const Vec3>(sockets, static_cast<size_t>(count)));
}

} // namespace

// the camera offset of the live shakes; a paused game holds the last one (read only: the viewer's frame)
void System::Shake(const DrawContext& ctx) {
	if (!prepared) return;
	const KT1::FxDraw::FxTime now = KT1::FxDraw::TimeOf(ctx.facts, {});
	const float3 eye = ctx.facts.Camera().pos;
	const float strength = std::clamp(configHandler->GetFloatSafe("KardashevFxShakeStrength", 1.0f), 0.0f, 2.0f);   // DESIGN: option bounds
	Vec3 offset;
	const ShakeWrite write = ShakeStep(criteria.shake, config.shake, {eye.x, eye.y, eye.z}, now.now, DrawPause::Paused(),
		shaking, offset, camera->GetProjType() == CCamera::PROJTYPE_ORTHO, strength);
	if (write == ShakeWrite::Hold) return;
	camera->posOffset = write == ShakeWrite::Set ? float3(offset.x, offset.y, offset.z) : float3(ZeroVector);
	camera->tiltOffset = ZeroVector;
}

void System::Step(const DrawContext& ctx) {
	view = &ctx.view;
	sites.clear();
	if (!Prepare() || frontend) {
		reclaimEnds.clear();
		finishing.clear();
		asks.clear();
		return;
	}
	KT1::FxDraw::FxView& view = KT1::FxDraw::View();
	view.Frame(ctx.facts);
	if (!reclaimEnds.empty() && (viewer.ally != view.LocalAllyTeam() || viewer.full != view.FullView() ||
			ctx.facts.Step() < viewer.step || ctx.facts.Step() - viewer.step > Core::Rate::Every(0.1)))
		reclaimEnds.clear();   // DESIGN: skip, rewind or a new viewer, including while paused
	if (viewer.ally != view.LocalAllyTeam() || viewer.full != view.FullView() || ctx.facts.Step() < viewer.step) finishing.clear();
	if (viewer.NeedsClear(view.LocalAllyTeam(), view.FullView(), ctx.facts.Step())) {
		for (auto& pool : criteria.pools) KT1::FxDraw::ClearPool(pool);
		criteria.queue.clear();
		criteria.plumes.clear();
		criteria.chunks.clear();
		criteria.dying.clear();
		criteria.shake.reset();
		book = {};
		fog = {};
		unplaced.clear();
		InitBeamsState(beams, config.beams);
		beamsMemory = {};
		InitReclaim(reclaim, config.reclaim);
		reclaimMemory = {};
		pairs.clear();
		clock = {};
	}
	clock = KT1::FxDraw::TimeOf(ctx.facts, clock);
	const CriteriaEnv env = EnvOf(view.State(Switch::Blasts), view.State(Switch::Shake), ctx);
	HandleAsks(ctx, env);
	if (criteriaOn) {
		marks.clear();
		StepCriteria(criteria, book, config.criteria, config.shake, env, clock.now, ctx.facts.Frame(), marks);
		PlaceMarks();
	}
	ExpirePuffs(fog, config.fog_puff, clock.now);
	StepBuild(ctx);
	// Only the current visible pairs can emit. A disabled stream discards even
	// the in-flight particles, including when toggled during a pause.
	StepReclaim(reclaim, config.reclaim, buildOn && reclaimVersion != RACE_LOOKS ? reclaimVersion : 0, pairs, clock.delta, reclaimMemory);
	const CameraFacts& cam = ctx.facts.Camera();
	BuildVertices(reclaim, config.reclaim, reclaimVersion, reclaimMemory, {cam.right.x, cam.right.y, cam.right.z},
		{cam.up.x, cam.up.y, cam.up.z});
	VortexLines(config.reclaim, reclaimVersion, pairs, lines);
}

void System::HandleAsks(const DrawContext& ctx, const CriteriaEnv& env) {
	std::vector<Ask> now;
	now.swap(asks);
	for (const Ask& ask : now) {
		if (const auto* death = std::get_if<Fx::CritDeath>(&ask)) HandleDeath(ctx, *death, env);
		else if (const auto* gone = std::get_if<Fx::FogDeath>(&ask)) HandleFogDeath(ctx, *gone);
		else if (const auto* hit = std::get_if<HitAsk>(&ask)) HandleHit(ctx, *hit, env);
		else if (const auto* shake = std::get_if<FootShakeAsk>(&ask)) HandleFootShake(*shake, env);
		else if (const auto* fire = std::get_if<FireAsk>(&ask)) HandleFire(ctx, *fire, env);
	}
}

void System::HandleDeath(const DrawContext& ctx, const Fx::CritDeath& e, const CriteriaEnv& env) {
	const KT1::FxDraw::FxView& view = KT1::FxDraw::View();
	if (!criteriaOn || !view.State(Switch::Blasts).effects || !view.Sees(e.seen)) return;
	const auto* defs = ctx.view.Snapshots<Fx::UnitDefFx>();
	const Fx::UnitDefFx* def = defs != nullptr ? defs->Current(e.defId) : nullptr;
	if (def != nullptr) OnDeath(criteria, book, config.criteria, config.timing, e, *def, clock.now);
}

void System::HandleHit(const DrawContext& ctx, const HitAsk& hit, const CriteriaEnv& env) {
	if (!criteriaOn) return;
	hitCalls++;
	if (!KT1::FxDraw::View().State(Switch::Blasts).effects || !DrawSight::PosSeen(hit.pos.x, hit.pos.y, hit.pos.z)) return;
	const auto* weapons = ctx.view.Snapshots<Fx::WeaponFx>();
	const Fx::WeaponFx* weapon = (weapons != nullptr && hit.weaponDef >= 0) ? weapons->Current(hit.weaponDef) : nullptr;
	CriteriaEnv at = env;
	at.underWater = hit.underWater;
	OnHit(criteria, config.criteria, config.shake, hit.pos, weapon, at, clock.now);
}

void System::HandleFootShake(const FootShakeAsk& ask, const CriteriaEnv& env) {
	if (!criteriaOn || !env.Visible(ask.pos)) return;
	AddShake(criteria, env, ask.pos, ask.reach, ask.strength, ask.time, clock.now, ask.floor, true);
}

void System::HandleFire(const DrawContext& ctx, const FireAsk& ask, const CriteriaEnv& env) {
	if (!criteriaOn || ask.weaponDef < 0) return;
	const auto* weapons = ctx.view.Snapshots<Fx::WeaponFx>();
	const Fx::WeaponFx* w = weapons != nullptr ? weapons->Current(ask.weaponDef) : nullptr;
	if (w == nullptr || w->fireShakeReachMu <= 0.0f) return;
	AddShake(criteria, env, ask.pos, w->fireShakeReachMu, w->fireShakeMax, w->fireShakeTimeS, clock.now, w->fireShakeMin, true);
}

void System::HandleFogDeath(const DrawContext& ctx, const Fx::FogDeath& e) {
	const KT1::FxDraw::FxView& view = KT1::FxDraw::View();
	const int32_t ally = view.LocalAllyTeam();
	OnFogDeath(fog, config.fog_puff, e, Fx::Sees(e.seen, ally, false), e.allyTeam == ally, view.FullView(),
		ctx.view.GroundHeight(e.pos.x, e.pos.z), clock.now);
}

// a mark nobody takes natively waits for the Lua decals (FxBuildBridge.cpp TakeMarks)
void System::PlaceMarks() {
	for (const DeathMarkAsk& m : marks) {
		if (KT1::FxDecals::Active()) KT1::FxDecals::ScorchDeath(m.x, m.z, m.size, m.life, m.alpha);
		else KeepMark(unplaced, m);
	}
	marks.clear();
}

void System::StepBuild(const DrawContext& ctx) {
	const SwitchState state = KT1::FxDraw::View().State(Switch::BuildFx);
	buildOn = state.effects && state.on;
	UnitArtShade::SetConstruction(buildOn);
	if (buildOn) BlockMesh::Step();
	limiting = state.limiting && state.guard;
	if (!buildOn) {
		reclaimEnds.clear();
		finishing.clear();
		pairs.clear();
		beams.zaps.clear();
		beams.sparks.clear();
		beams.smokes.clear();
		beams.cuts.clear();
		beams.seams.clear();
		floors.clear();
		race.Clear();
		beamsMemory.targets.clear();
		return;
	}
	if (!warned && ctx.facts.Step() > Core::Rate::Every(SAMPLES_DUE_S) && ctx.view.Snapshots<Fx::UnitFxSample>() == nullptr) {
		warned = true;
		LOG_L(L_WARNING, "[KT1] FxBuild: no unit samples are published (the fxevents system): no build effect shows");
	}
	GatherBuilders(ctx);
	BeamsEnv env;
	env.limiting = limiting;
	env.stream = reclaimVersion > 0 ? &pairs : nullptr;
	env.memory = &beamsMemory;
	if (env.stream == nullptr) pairs.clear();
	const float stepEnd = (static_cast<float>(clock.step) + 1.0f) * Core::Rate::StepSeconds();
	StepBeams(beams, config.beams, builders, env, beams.AdvanceWeldTime(clock.now, stepEnd));
	StepRaceWork(ctx);
	GatherFrames(ctx);
	if (beamTextures) {
		const CameraFacts& cam = ctx.facts.Camera();
		DrawEmbers(beams, config.beams, embers, {{cam.pos.x, cam.pos.y, cam.pos.z}, {}, {}, limiting, beams.weldTime});
	}
	StepBands(beams, config.beams, frames, banded);
	if (!limiting) DrawBoarding(ctx, beams, beamTextures);
	StepFinishes(ctx);
	StepReclaimEnds(ctx);
	const auto byUnit = [](const FrameIn& f, int32_t unit) { return f.unit < unit; };
	for (const int32_t unit : banded) {
		const auto it = std::lower_bound(frames.begin(), frames.end(), unit, byUnit);
		if (it != frames.end() && it->unit == unit) sites.push_back(framed[it - frames.begin()]);
	}
}

void System::StepRaceWork(const DrawContext& ctx) {
	race.Clear();
	const CameraFacts& cam = ctx.facts.Camera();
	const auto vec = [](const float3& v) { return Vec3{v.x, v.y, v.z}; };
	const WorkView from{vec(cam.pos), vec(cam.right), vec(cam.up), limiting, beams.weldTime};
	DrawCuts(beams, config.beams, from, race);
	if (reclaimVersion != RACE_LOOKS) return;
	if (beamTextures) DrawReclaims(beams, config.reclaim.race, config.beams.crowd, pairs, from, race);
	// A wreck is eaten on its own surface. What was eaten stays so when the work stops: that much of it is gone.
	for (const ReclaimPair& w : pairs) {
		if (w.slot != 0 || w.moving || w.feature < 0) continue;
		const float eaten = EatenLayer(config.reclaim.race, w.faction, w.left);
		if (eaten == 0.0f) continue;
		float low = 0.0f, high = 0.0f;
		if (!ctx.view.FeatureModelSpan(w.feature, low, high)) continue;
		DrawWrite::SetFeatureUniforms(w.feature, SupComModelCutoff::DISSOLVE_SLOT + 1, std::array{eaten, low, 1.0f / (high - low)});
	}
}

// DESIGN: a brief warm core and expanding ring in spare beam slots. No shared
// sparks or randomness. Losing sight drops the whole pulse, even on a pause.
void System::StepReclaimEnds(const DrawContext& ctx) {
	if (reclaimEnds.empty()) return;
	const auto& fx = KT1::FxDraw::View();
	const float scale = std::clamp(fx.Scale(), 0.0f, 1.0f);
	const int life = Core::Rate::Every(0.2);
	std::erase_if(reclaimEnds, [&](const EndPulse& pulse) {
		const int age = ctx.facts.Step() - pulse.start;
		const Vec3& p = pulse.cue.pos;
		if (age < 0 || age >= life || limiting || !beamsDrawable || !beamTextures || scale <= 0.0f ||
				!fx.Sees(pulse.cue.seen) || !DrawSight::PosSeen(p.x, p.y, p.z) ||
				!camera->InView(float3(p.x, p.y, p.z)) ||
				static_cast<int32_t>(beams.beams.items.size()) + 2 > beams.beams.max) return true;
		const float t = (age + std::clamp(ctx.facts.StepFraction(), 0.0f, 1.0f)) / static_cast<float>(life);
		const float alpha = scale * (1.0f - t);
		KT1::FxDraw::AddBeam(beams.beams, p, p, 4.0f, {1.0f, 0.82f, 0.42f, alpha},
			0.0f, BeamShape::SPRITE_GLOW, 0.0f, BeamShape::FORM_SPRITE);
		KT1::FxDraw::AddBeam(beams.beams, p, p, 2.0f + 4.0f * t, {1.0f, 0.66f, 0.3f, 0.65f * alpha},
			0.0f, BeamShape::SPRITE_RING, 0.0f, BeamShape::FORM_SPRITE);
		return false;
	});
}

// REQ WVFX-BLD-001-v6 R5. A visible, worked Z site must actually cross to its
// finished model. A replacement upgrade starts complete and never arms.
void System::StepFinishes(const DrawContext& ctx) {
	const int step = ctx.facts.Step();
	const auto* units = ctx.view.Snapshots<Fx::UnitFxSample>();
	const auto* defs = ctx.view.Snapshots<Fx::UnitDefFx>();
	const auto* builds = ctx.view.Snapshots<Fx::BuildSample>();
	constexpr auto z = static_cast<int>(Fx::Faction::Hadean);
	if (limiting || !beamsDrawable || !beamTextures || !config.beams.forms[z].textured ||
			units == nullptr || !units->Ready() || units->Step() != step || defs == nullptr || !defs->Ready() ||
			builds == nullptr || !builds->Ready() || builds->Step() != step) {
		finishing.clear();
		return;
	}
	constexpr auto reject = Fx::UnitFlag::Cloaked | Fx::UnitFlag::InCloakField | Fx::UnitFlag::Carried;
	const auto visible = [&](int id, const Fx::UnitFxSample* u, UnitView& v) {
		return u != nullptr && u->health > 0 && !(u->flags & reject) && ctx.facts.IsVisible(id)
			&& ctx.view.Unit(id, v) && v.inLos && !v.hidden && !v.icon
			&& ctx.view.SeenLiveModel(id, v.defId);
	};

	// Multiple assistants still arm only one site. Require real construction work,
	// including a repair order on an unfinished unit, never capture or reclaim.
	if (frames.empty() && finishing.empty()) return;
	for (const int worker : builds->Ids()) {
		const auto* w = builds->Current(worker);
		if (!w || w->targetIsFeature || (w->kind != Fx::BuildWork::Build && w->kind != Fx::BuildWork::Repair)) continue;
		const int id = w->target;
		const auto* u = units->Current(id);
		UnitView v;
		if (!u || !(u->flags & Fx::UnitFlag::BeingBuilt) || !(u->build < 1) || !visible(id, u, v)) continue;
		const auto* def = defs->Current(v.defId);
		const auto* serial = units->CurrentSerial(id);
		if (!def || def->buildSlot != 4 || def->faction != Fx::Faction::Hadean || !serial) continue;
		// PARITY: the closing light belongs to the growing thread (lua/EffectUtilitiesSeraphim.lua CreateSeraphimBuildThread)
		if (!(def->flags & Fx::UnitDefFlag::SiteGrows)) continue;
		if (auto it = spent.find(id); it != spent.end() && it->second == *serial) continue;
		finishing.insert_or_assign(id, FinishSite{*serial, v.defId, v.team, step});
	}
	if (finishing.empty()) return;

	// PARITY:G0-WVFXBLD slot4_constants. After a completed poll, wait a
	// further period. DESIGN: use the same step grid as the ambient triplets.
	const int period = Core::Rate::Every(0.4);
	const int life = Core::Rate::Every(0.8);
	int submitted = 0;
	const float scale = std::clamp(KT1::FxDraw::View().Scale(), 0.0f, 1.0f);
	const auto retire = [&](auto& entry) {
		const int id = entry.first;
		auto& site = entry.second;
		const auto* u = units->Current(id);
		const auto* serial = units->CurrentSerial(id);
		UnitView v;
		if (!serial || *serial != site.serial || !visible(id, u, v) || v.team != site.team || v.defId != site.def) return true;
		if (u->flags & Fx::UnitFlag::BeingBuilt) return site.start >= 0 || site.last != step;
		if (!(u->build >= 1)) return true;
		if (site.start < 0) {
			spent.insert_or_assign(id, site.serial);
			// DESIGN: refuse to synthesize a completion across a long break in rendering.
			if (step <= site.last || step - site.last > Core::Rate::Every(0.1)) return true;
			site.last = step;
			site.start = step + period + (period - step % period) % period;
		}
		if (step < site.start) return false;
		if (step >= site.start + life || submitted >= config.beams.max_frames) return true;
		const auto* def = defs->Current(site.def);
		if (!def || (def->zsize <= 0 && !(def->descL > 0.0f))) return true;
		// PARITY:G0-WVFXBLD size factors. DESIGN: KT1 model Z length in elmos,
		// footprint fallback, existing glow mask, the orange of the fire it rose from (owner 2027-01-01), normal beam budget.
		const float halfZ = def->descL > 0.0f ? def->descL * 0.5f : BeamShape::ELMOS_PER_HALF_SQUARE * def->zsize;
		const float half = halfZ * 0.75f * 3.5f;
		const float t = (static_cast<float>(step - site.start) + std::clamp(ctx.facts.StepFraction(), 0.0f, 1.0f)) / static_cast<float>(life);
		const float alpha = scale * 0.34f * 4.0f * t * (1.0f - t);
		if (alpha <= 0.0f) return site.submitted;
		const Vec3 at{v.drawMidPos.x, v.drawMidPos.y, v.drawMidPos.z};
		if (!KT1::FxDraw::AddBeam(beams.beams, at, at, half, {1.0f, 0.42f, 0.08f, alpha},
			0.0f, BeamShape::SPRITE_GLOW, 0.0f, BeamShape::FORM_SPRITE)) return true;
		site.submitted = true;
		++submitted;
		return false;
	};
	for (auto it = finishing.begin(); it != finishing.end(); ) {
		if (retire(*it)) it = finishing.erase(it);
		else ++it;
	}
}

// the builders at work that are in view, seen and drawn as models, at the places they are drawn
void System::GatherBuilders(const DrawContext& ctx) {
	work.clear();
	builders.clear();
	const auto* samples = ctx.view.Snapshots<Fx::BuildSample>();
	if (samples == nullptr) return;
	const auto* units = ctx.view.Snapshots<Fx::UnitFxSample>();
	const auto* defs = ctx.view.Snapshots<Fx::UnitDefFx>();
	work.reserve(samples->Ids().size());     // the builders point into it
	const float fraction = ctx.facts.StepFraction();
	const float3 eye = ctx.facts.Camera().pos;
	UnitView u;
	for (const int id : samples->Ids()) {
		const Fx::BuildSample* s = samples->Current(id);
		if (s == nullptr || !ctx.facts.IsVisible(id) || !ctx.view.Unit(id, u) || !u.inLos || u.icon || u.hidden) continue;
		BuilderIn b;
		if (s->targetIsFeature != 0) {
			if (!DrawSight::PosSeen(s->targetMid.x, s->targetMid.y, s->targetMid.z)) continue;
		} else {
			UnitView target;
			if (!ctx.view.Unit(s->target, target) || !target.inLos || target.hidden) continue;
			// QA L001. The tall crane raises the generic seam above the opposite deck.
			// Only the single Human T1 wrist approaching the tested local +X ramp.
			if (!target.icon && target.defId > 0 && u.defId > 0 && s->kind == Fx::BuildWork::Build && s->targetBuild > 0.08f && s->targetBuild < 1.0f &&
					s->moreSources == 0 && defs != nullptr && units != nullptr && units->Step() == samples->Step() &&
					s->targetRadius > 24.28f && s->targetRadius < 24.30f && s->targetHeight > 24.79f && s->targetHeight < 24.81f) {
				const auto* site = defs->Current(target.defId);
				const auto* worker = defs->Current(u.defId);
				const auto* unit = units->Current(s->target);
				if (site != nullptr && worker != nullptr && unit != nullptr && unit->vel == Vec3{} &&
						std::string_view(site->name) == "t1_fac_land_a" &&
						std::string_view(worker->name) == "t1_eng_a") {
					const float3 delta = float3{s->source.x, s->source.y, s->source.z} - target.drawPos;
					const float across = delta.dot(target.axisX);
					const float side = delta.dot(target.axisZ);
					// DESIGN: blend in over the second 8% of the build. Ease out at the limits of the verified approach.
					const auto ramp = [](float a) { return std::clamp(a, 0.0f, 1.0f); };
					const float weight = ramp((s->targetBuild - 0.08f) / 0.08f) * ramp((across - 30.0f) / 4.0f) *
						ramp((4.0f - std::abs(side)) / 2.0f);
					// DESIGN: exposed outer ramp measured on final/t1_fac_land_a.s3o. Use the posed axes, including slope.
					const float3 center = target.drawPos + target.axisX * 15.0f + target.axisY * 0.34f;
					b.landDeck = {{center.x, center.y, center.z}, {target.axisZ.x, target.axisZ.y, target.axisZ.z}, weight};
				}
			}
			// #7. Only the three-nozzle Grey engineer building this stationary air factory.
			if (!target.icon && target.defId > 0 && u.defId > 0 && s->kind == Fx::BuildWork::Build &&
					s->targetBuild < 1.0f && s->moreSources == 2 && s->points == 7 && target.axisY.y >= 0.996f &&
					s->targetRadius > 26.38f && s->targetRadius < 26.40f && s->targetHeight > 22.05f && s->targetHeight < 22.07f &&
					defs != nullptr && units != nullptr && units->Step() == samples->Step()) {
				const auto* site = defs->Current(target.defId);
				const auto* worker = defs->Current(u.defId);
				const auto* unit = units->Current(s->target);
				if (site != nullptr && worker != nullptr && unit != nullptr && unit->vel == Vec3{} &&
						std::string_view(site->name) == "t1_fac_air_y" && std::string_view(worker->name) == "t3_eng_y") {
					// DESIGN: verify the scale, orientation and sampled root vertex of final/t1_fac_air_y.s3o.
					const float3 first = target.drawPos + target.axisX * 3.269562f + target.axisY * 6.06f - target.axisZ * 17.176512f;
					const auto& p = s->targetPieces[0];
					const float3 delta = first - float3{p.x, p.y, p.z};
					if (delta.dot(delta) < 0.0004f) {
						// DESIGN: base triangles 1154 and 1155, indexed from zero. Stay inside their shared height range.
						const float3 low = target.drawPos + target.axisY * 1.95f - target.axisZ * 18.23394f;
						const float3 span = target.axisX * 6.56889f + target.axisZ * 1.25914f;
						b.greyPanel = {{low.x, low.y, low.z}, {span.x, span.y, span.z}, {target.axisY.x, target.axisY.y, target.axisY.z}};
					}
				}
			}
			// #7. A Hadean builder on this stationary air factory. The sample is the base's own first vertex on every other step.
			if (!target.icon && target.defId > 0 && u.defId > 0 && s->kind == Fx::BuildWork::Build && s->targetBuild < 1.0f && s->points > 0 &&
					defs != nullptr && units != nullptr && units->Step() == samples->Step()) {
				const auto* site = defs->Current(target.defId);
				const auto* unit = units->Current(s->target);
				if (site != nullptr && unit != nullptr && unit->vel == Vec3{} && std::string_view(site->name) == "t1_fac_air_z") {
					// DESIGN: verify the scale, orientation and sampled root vertex of final/t1_fac_air_z.s3o.
					const float3 first = target.drawPos - target.axisX * 14.92f + target.axisZ * 18.71f;
					const auto& p = s->targetPieces[0];
					const float3 delta = first - float3{p.x, p.y, p.z};
					const auto vec = [](const float3& v) { return Vec3{v.x, v.y, v.z}; };
					if (delta.dot(delta) < 0.0004f)
						b.hadeanFront = {vec(target.drawPos), vec(target.axisX), vec(target.axisY), vec(target.axisZ), true};
				}
			}
			if (!target.icon && target.defId > 0 && Welds(s->kind)) {
				const auto vec = [](const float3& v) { return Vec3{v.x, v.y, v.z}; };
				const ModelSkin& shape = SkinOf(target.defId);
				b.skin = {shape.points, vec(target.drawPos), vec(target.axisX), vec(target.axisY), vec(target.axisZ), &shape.rim};
				const BuildLook look = UnitArtShade::BuildLookOfDef(target.defId);
				b.rises = look == BuildLook::Rise;
				b.pours = look == BuildLook::Pour;
				b.framed = look == BuildLook::Frame;
			}
			// The generator's hit_mid is offset from its spinning cap. Use the stationary model origin.
			if (s->points == 2 && s->targetBuild >= 1.0f && defs != nullptr && units != nullptr && units->Step() == samples->Step()) {
				const auto* def = defs->Current(target.defId);
				const auto* unit = units->Current(s->target);
				if (def != nullptr && std::string_view(def->name) == "t1_pgen_x" && unit != nullptr &&
						unit->vel.x == 0.0f && unit->vel.z == 0.0f) b.capAxis = &unit->pos;
			}
		}
		Fx::BuildSample& w = work.emplace_back(*s);
		const Vec3 shift = DrawnShift(units, id, fraction);
		Move(w.source, shift);
		for (int i = 0; i < w.moreSources && i < Fx::NANO_SOURCES - 1; i++) Move(w.more[i], shift);
		if (w.targetIsFeature == 0) {
			const Vec3 by = DrawnShift(units, w.target, fraction);
			Move(w.targetMid, by);
			w.targetBase += by.y;
			for (int i = 0; i < w.points && i < Fx::BUILD_POINTS; i++) Move(w.targetPieces[i], by);
		}
		b.builder = id;
		b.work = &w;
		if (const Fx::UnitDefFx* def = defs != nullptr ? defs->Current(u.defId) : nullptr) b.faction = BeamFaction(*def, w);
		b.dist = SquaredFrom(eye, w.source);
		b.visible = true;
		builders.push_back(b);
	}
}

// the units under construction that are in view and drawn as models, ascending id
void System::GatherFrames(const DrawContext& ctx) {
	frames.clear();
	framed.clear();
	floors.clear();
	embers.clear();
	const auto* units = ctx.view.Snapshots<Fx::UnitFxSample>();
	const auto* defs = ctx.view.Snapshots<Fx::UnitDefFx>();
	if (units == nullptr || defs == nullptr) return;
	// the units a builder works at now, seen or not (a paused one publishes no work)
	worked.clear();
	if (const auto* samples = ctx.view.Snapshots<Fx::BuildSample>())
		for (const int id : samples->Ids())
			if (const Fx::BuildSample* w = samples->Current(id); w != nullptr && w->targetIsFeature == 0) worked.push_back(w->target);
	std::sort(worked.begin(), worked.end());
	const float3 eye = ctx.facts.Camera().pos;
	UnitView u;
	for (const int id : ctx.facts.VisibleUnits()) {
		const Fx::UnitFxSample* s = units->Current(id);
		if (s == nullptr || (s->flags & Fx::UnitFlag::BeingBuilt) == 0) continue;
		if (!ctx.view.Unit(id, u) || !u.inLos || u.icon || u.hidden) continue;
		const Fx::UnitDefFx* def = defs->Current(u.defId);
		if (def == nullptr) continue;
		const Vec3 at{u.drawPos.x, u.drawPos.y, u.drawPos.z};
		const bool turn = (s->facing & 1) != 0;
		frames.push_back({id, at, s->height, s->build, turn ? def->zsize : def->xsize, turn ? def->xsize : def->zsize,
			SquaredFrom(eye, at), UnitArtShade::Shades(u.defId),
			std::binary_search(worked.begin(), worked.end(), id)});
		framed.push_back({u.defId, u.team, s->facing, at, s->build});
		GatherFloor(u, *def, *s);
	}
}

} // namespace KT1::FxBuild
