/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the sim steps (LUA-FREE D03; gfx_unit_fx.lua GameFrame, in its order), run in Genesis for every step since
// the last drawn frame: what is in view is gathered for the polls and trails, and the logic emits.

#include "Game/KT1/Draw/UnitFx/UnitFxSystem.h"
#include "Game/KT1/Draw/UnitFx/RootDust.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "System/Log/ILog.h"
#include "System/Matrix44f.h"

namespace KT1::UnitFx {
namespace {

constexpr float CATCH_UP_S = 1.0f;        // DESIGN: steps older than this are not made up after a long frame
constexpr float SAMPLES_DUE_S = 5.0f;     // DESIGN: no unit samples this long into a game is reported once
constexpr float WRECK_RADIUS = 16.0f;     // DESIGN: a wreck def without a radius (gfx_unit_fx.lua isUnitWreck)

bool Due(int32_t step, float everySeconds) { return step % Core::Rate::Every(everySeconds) == 0; }

bool InView(const CMatrix44f& viewProj, const Vec3& p) {
	const float4 c = viewProj * float4(p.x, p.y, p.z, 1.0f);
	return c.w > 0.0f && std::fabs(c.x) <= c.w && std::fabs(c.y) <= c.w;
}

} // namespace

void System::Genesis(const DrawContext& ctx) {
	view = &ctx.view;
	gathered = false;
	if (!Prepare(ctx.view)) {
		asks.clear();
		return;
	}
	auto& fxView = KT1::FxDraw::View();
	fxView.Frame(ctx.facts);
	if (viewer.NeedsClear(fxView.LocalAllyTeam(), fxView.FullView(), ctx.facts.Step())) {
		ClearViewPools(state);
		ClearDamaged(state);
		state.ambient.clear();
		state.charging.clear();
		state.teleports.clear();
		state.falling.clear();
		state.lingering.clear();
		wrecksKnown = false;
		state.burning.clear();
		state.burnt.clear();
		std::fill(state.motion.begin(), state.motion.end(), MoveHistory{});
		walkers = {};
		pulsing.clear();
		lastStep = -1;
	}
	clock = KT1::FxDraw::TimeOf(ctx.facts, clock);
	const int32_t step = ctx.facts.Step();
	const int32_t previous = lastStep;
	if (lastStep < 0 || lastStep > step) lastStep = step - 1;
	lastStep = std::max(lastStep, step - Core::Rate::Every(CATCH_UP_S));
	if (!warned && step > Core::Rate::Every(SAMPLES_DUE_S) && ctx.view.Snapshots<Core::Fx::UnitFxSample>() == nullptr) {
		warned = true;
		LOG_L(L_WARNING, "[KT1] UnitFx: no unit samples are published (the fxevents system): units show no effect");
	}
	drawing = &ctx;
	HandleAsks(ctx, step);
	for (int32_t k = lastStep + 1; k <= step; k++) RunStep(ctx, k);
	// Newest batch only, after all unit effects. No work per repeated render or catch-up step.
	if (previous >= 0 && step > previous) {
		const auto* roots = ctx.view.Snapshots<Core::PlantFall::RootDust>();
		if (roots != nullptr && roots->Ready() && FreshRoots(roots->Step(), previous, step)) {
			const Frame frame = MakeFrame(ctx, step);
			const Env env = MakeEnv(ctx);
			for (const int id : roots->Ids()) {
				const auto* root = roots->Current(id);
				if (root != nullptr && InView(ctx.facts.Camera().viewProj, root->pos))
					EmitRootDust(state, frame, env, *root);
			}
		}
	}
	drawing = nullptr;
	lastStep = step;
}

void System::RunStep(const DrawContext& ctx, int32_t step) {
	const Frame f = MakeFrame(ctx, step);
	const Env e = MakeEnv(ctx);
	Polls(ctx, f, e);
	DecalOut expired;
	ExpireCraters(state, f, expired);
	Apply(expired);
	EmitDamage(state, f, e);
	EmitLingering(state, f, e);
	EmitTeleports(state, f, e);
	EmitFalling(state, f, e);
	EmitCharges(state, f, e);
	Trails(ctx, f, e);
	Pulse(ctx, f, e);
	Plants(ctx, f, e);
	Gather(ctx);
	const auto beforeDust = counters.moveDust;
	EmitMovement(state, f, e, seen, ctx.facts.Step(), ctx.facts.StepFraction());
	// M016 private FOOT-HEAVY only. Read the newly committed slot after the unmodified emitter.
	if (step < 150 || step >= 690 || HudMatch::ModOption("foot_heavy") != "1" || HudMatch::ModOption("foot_contact") != "1") return;
	const auto& dust = state.pools[static_cast<int>(Pool::MoveDust)];
	if (step == 684) {
		const auto live = std::count_if(dust.ends.begin(), dust.ends.end(), [&](float t) { return t > f.time.now; });
		LOG("[H16] tail f=%d n=%u live=%d", step, counters.moveDust, static_cast<int>(live));
	}
	if (counters.moveDust == beforeDust) return;
	if (counters.moveDust != beforeDust + 1 || state.movers.size() != 1 || dust.slots.empty() || step != ctx.facts.Step()) {
		LOG("[H16] INVALID nonisolated or catchup f=%d", step);
		return;
	}
	const SeenUnit& u = seen[state.movers.front()];
	const auto index = dust.next == 0 ? dust.slots.size() - 1 : static_cast<size_t>(dust.next - 1);
	const auto& p = dust.slots[index];
	if (std::string_view(u.def->name) != "t4_land_mega_a" || dust.serials[index] != dust.added || p.posBirth[3] != f.time.now) {
		LOG("[H16] INVALID source or stale slot f=%d", step);
		return;
	}
	const Vec3& v = u.sample->vel;
	const Vec3& dir = u.sample->front;
	LOG("[H16] birth f=%d u=%d n=%u base=%.5f,%.5f at=%.5f,%.5f,%.5f ground=%.5f dir=%.6f,%.6f vel=%.6f,%.6f drift=%.4f,%.4f life=%.4f",
		step, u.unit, counters.moveDust, u.pos.x, u.pos.z, p.posBirth[0], p.posBirth[1], p.posBirth[2],
		ctx.view.GroundHeight(p.posBirth[0], p.posBirth[2]), dir.x, dir.z, v.x, v.z, p.velLife[0], p.velLife[2], p.velLife[3]);
}

// the units in view that are drawn as models (GetVisibleUnits without icons), once per drawn frame
void System::Gather(const DrawContext& ctx) {
	if (gathered) return;
	gathered = true;
	seen.clear();
	const auto* samples = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	const auto* defs = ctx.view.Snapshots<Core::Fx::UnitDefFx>();
	const auto* contrails = ctx.view.Snapshots<Core::Fx::ContrailSample>();
	if (samples == nullptr || defs == nullptr) return;
	const int allyTeam = KT1::FxDraw::View().LocalAllyTeam();
	const float3 camera = ctx.facts.Camera().pos;
	UnitView u;
	for (const int id : ctx.facts.VisibleUnits()) {
		if (!ctx.view.Unit(id, u) || u.hidden) continue;
		SeenUnit s;
		s.icon = u.icon;   // DS-000103: a damaged icon still smokes; the ambience and the trails skip icons themselves
		s.sample = samples->Current(id);
		s.def = defs->Current(u.defId);
		s.contrail = contrails != nullptr ? contrails->Current(id) : nullptr;
		if (s.sample == nullptr || s.def == nullptr) continue;
		s.unit = id;
		s.defId = u.defId;
		s.pos = {u.drawPos.x, u.drawPos.y, u.drawPos.z};
		s.radius = s.def->radius;
		s.height = s.def->height;
		s.dist = camera.distance(u.drawPos);
		s.groundY = ctx.view.GroundHeight(u.drawPos.x, u.drawPos.z);
		s.visible = u.inLos;
		s.allied = u.allyTeam == allyTeam;
		if (s.visible && !s.icon && s.dist <= config.move.near_dist && ShoreReady(*s.sample)) {
			if ((s.def->flags & Core::Fx::UnitDefFlag::Submarine) != 0 && samples->Ready() && samples->Step() == ctx.facts.Step()) {
				if (const auto* serial = samples->CurrentSerial(id)) {
					s.subTeam = u.team;
					s.subSerial = *serial;
				}
			}
			if (const auto from = ShoreFrom(*s.def); !from.empty()) {
				const bool fresh = samples->Ready() && samples->Step() == ctx.facts.Step();
				const auto layer = fresh ? DrawSight::MovementLayer(id) : std::string_view{};
				const bool pair = fresh && samples->HasPrevious() && samples->PrevStep() == samples->Step() - 1;
				s.shore = ShoreOf(from, layer, u.team, pair ? samples->Previous(id) : nullptr, *s.sample);
			}
		}
		seen.push_back(s);
	}
}

void System::Polls(const DrawContext& ctx, const Frame& f, const Env& e) {
	if (Due(f.time.step, config.poll_s) || lastPollGates.Of(Gate::Damage) != e.gates.Of(Gate::Damage)) {
		Gather(ctx);
		PollDamage(state, f, e, seen);
		CountWalkers(walkers, f, &counters);
	}
	if (Due(f.time.step, config.ambient_poll_s) || lastPollGates.Of(Gate::Ambient) != e.gates.Of(Gate::Ambient)) PollPulsing(ctx, f, e);
	lastPollGates = e.gates;
	ScanWrecks(ctx, f, e);
}

void System::PollPulsing(const DrawContext& ctx, const Frame& f, const Env& e) {
	Gather(ctx);
	PollAmbient(state, f, e, seen);
	pulsing = state.ambient;
	std::sort(pulsing.begin(), pulsing.end());
}

// the structures of the last ambient poll, where they are now (a mobile jammer moves)
void System::Pulse(const DrawContext& ctx, const Frame& f, const Env& e) {
	if (pulsing.empty() || !e.gates.Indicators(Gate::Ambient)) return;
	const auto* samples = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	const auto* defs = ctx.view.Snapshots<Core::Fx::UnitDefFx>();
	if (samples == nullptr || defs == nullptr) return;
	pulsingNow.clear();
	UnitView u;
	for (const int32_t id : pulsing) {
		if (!ctx.view.Unit(id, u) || u.hidden || u.icon || (!f.fullView && !u.inLos)) continue;
		SeenUnit s;
		s.unit = id;
		s.defId = u.defId;
		s.pos = {u.drawPos.x, u.drawPos.y, u.drawPos.z};
		s.dist = ctx.facts.Camera().pos.distance(u.drawPos);
		s.visible = u.inLos;
		s.allied = u.allyTeam == e.allyTeam;
		s.sample = samples->Current(id);
		s.def = defs->Current(u.defId);
		if (s.sample == nullptr || s.sample->build < 1.0f) continue;
		pulsingNow.push_back(s);
	}
	EmitAmbient(state, f, e, pulsingNow);
}

// unit wrecks that appeared get their tint and their scorch; gone ones are forgotten. The first look only tints.
void System::ScanWrecks(const DrawContext& ctx, const Frame& f, const Env& e) {
	const auto* features = ctx.view.Snapshots<Core::Fx::FeatureFxSample>();
	const auto* defs = ctx.view.Snapshots<Core::Fx::FeatureDefFx>();
	const bool ready = features != nullptr && features->Ready() && features->Step() == ctx.facts.Step() && defs != nullptr && defs->Ready();
	const auto sight = [&](int32_t id, uint32_t serial) {
		const auto* current = ready ? features->CurrentSerial(id) : nullptr;
		if (current == nullptr || *current != serial) return WreckSight::Lost;
		const auto* sample = features->Current(id);
		const auto* def = sample != nullptr ? defs->Current(sample->defId) : nullptr;
		FeatureView live;
		if (sample == nullptr || def == nullptr || (def->flags & Core::Fx::FeatureDefFlag::UnitWreck) == 0 ||
			!ctx.view.Feature(id, live) || live.defId != sample->defId || !SeenAt(f, e, sample->pos)) return WreckSight::Lost;
		return live.hidden ? WreckSight::Hidden : WreckSight::Shown;
	};
	RetireWreckSmoke(state, sight);
	if (!ready) {
		wrecksKnown = false;
		return;
	}
	std::vector<Wreck> now;
	for (const int id : features->Ids()) {
		const Core::Fx::FeatureFxSample* sample = features->Current(id);
		const Core::Fx::FeatureDefFx* def = sample != nullptr ? defs->Current(sample->defId) : nullptr;
		// Share the feature pass. Newest step only, never backdate an ignition over draw catch-up.
		if (sample != nullptr && sample->burning && sample->canIgnite && def != nullptr && def->treePoints > 0 &&
			f.time.step == ctx.facts.Step() && features->Step() == f.time.step && defs->Ready()) {
			const auto* key = features->CurrentSerial(id);
			FeatureView live;
			if (key != nullptr && ctx.view.Feature(id, live) && !live.hidden && live.defId == sample->defId)
				OnPlantFire(state, f, e, {id, def->treePoints, sample->pos, def->height, *key});
		}
		if (def == nullptr || (def->flags & Core::Fx::FeatureDefFlag::UnitWreck) == 0) continue;
		const auto* serial = features->CurrentSerial(id);
		if (serial != nullptr) now.push_back({id, def->radius > 0.0f ? def->radius : WRECK_RADIUS, *serial, def->wreckLook});
	}
	const auto byId = [](const Wreck& a, const Wreck& b) { return a.feature < b.feature; };
	std::sort(now.begin(), now.end(), byId);
	for (Wreck& w : now) {
		const auto prior = std::lower_bound(wrecks.begin(), wrecks.end(), w, byId);
		const bool fresh = prior == wrecks.end() || prior->feature != w.feature || prior->serial != w.serial;
		if (fresh) Tint(w);
		if (!wrecksKnown || (!fresh && !prior->waiting)) continue;
		// A hidden wreck may start once on reveal, only while continuously observed. Never replay on return from fog.
		const WreckSight source = sight(w.feature, w.serial);
		w.waiting = source == WreckSight::Hidden;
		if (source != WreckSight::Shown) continue;
		DecalOut out;
		const Core::Fx::FeatureFxSample& made = *features->Current(w.feature);
		const Core::Fx::FeatureDefFx* def = defs->Current(made.defId);
		SmokeWreck(state, f, e, w.feature, made.pos, w.radius, def != nullptr ? def->height : 0.0f, Core::Fx::Faction::Human, w.serial);
		OnUnitWreck(state, f, e, made.pos, w.radius, out);
		Apply(out);
	}
	// Plants retires absent or replaced sources by serial. An old wreck id may now be a new tree.
	wrecks = std::move(now);
	wrecksKnown = true;
}

void System::Trails(const DrawContext& ctx, const Frame& f, const Env& e) {
	const TrailRules& t = config.trails;
	const auto* shots = ctx.view.Snapshots<Core::Fx::ShotSample>();
	if (shots != nullptr && Due(f.time.step, t.piece_every_s)) {
		std::vector<Core::Fx::ShotSample> pieces;
		std::vector<int32_t> ids;
		for (const int id : shots->Ids()) {
			const Core::Fx::ShotSample* s = shots->Current(id);
			if (s == nullptr || s->piece == 0 || !InView(ctx.facts.Camera().viewProj, s->pos)) continue;
			pieces.push_back(*s);
			ids.push_back(id);
		}
		EmitPieceTrails(state, f, e, pieces, ids);
	}
	const auto* features = ctx.view.Snapshots<Core::Fx::FeatureFxSample>();
	if (features != nullptr && Due(f.time.step, t.wreck_every_s)) {
		std::vector<Core::Fx::FeatureFxSample> flying;
		for (const Wreck& w : wrecks)
			if (const Core::Fx::FeatureFxSample* s = features->Current(w.feature)) flying.push_back(*s);
		EmitWreckTrails(state, f, e, flying);
	}
	if (Due(f.time.step, t.contrail_every_s)) {
		Gather(ctx);
		EmitContrails(state, f, e, seen);
	}
	if (Due(f.time.step, t.exhaust_every_s)) {
		Gather(ctx);
		EmitExhaust(state, f, e, seen, clock.now - f.time.now);
	}
}

// burning plants; one that is gone stops, and its id may burn again
void System::Plants(const DrawContext& ctx, const Frame& f, const Env& e) {
	const auto* features = ctx.view.Snapshots<Core::Fx::FeatureFxSample>();
	if (features != nullptr && features->Ready()) {
		std::vector<int32_t> gone;
		for (const auto& key : state.burnt) {
			const auto* serial = features->CurrentSerial(key.feature);
			if (serial == nullptr || *serial != key.serial) gone.push_back(key.feature);
		}
		for (const int32_t id : gone) FeatureGone(state, id);
	}
	DecalOut out;
	// Late sight must not extend an accepted fire beyond the plant's lifetime.
	std::erase_if(state.burning, [&](const BurningPlant& fire) {
		if (!fire.direct) return false;
		if (features == nullptr || !features->Ready() || features->Step() != ctx.facts.Step()) return true;
		const auto* sample = features->Current(fire.feature);
		FeatureView live;
		return sample == nullptr || !sample->burning || !ctx.view.Feature(fire.feature, live) ||
			live.hidden || live.defId != sample->defId;
	});
	EmitTrees(state, f, e, out);
	Apply(out);
}

} // namespace KT1::UnitFx
