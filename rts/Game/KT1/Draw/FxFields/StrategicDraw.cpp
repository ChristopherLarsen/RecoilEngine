/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the drawing (gfx_strategic.lua, gfx_tactical.lua). Every figure is the look's own (DESIGN).

#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Game/KT1/Draw/FxFields/TargetBeams.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/ViewSettings/EffectDepth.h"
#include "Game/KT1/Draw/FxBuild/FxBuildGl.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/HudScene.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/myGL.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1::FxFields {
namespace {

constexpr int DISC = 20, SMALL_DISC = 16;        // DESIGN: segments
constexpr int TACTICAL_MAX_LEVEL = 3;            // DESIGN: the last zoom level the tactical looks are drawn at
constexpr float MAP_UNIT = 8.0f;                 // REQ OUT-0001: elmos per map unit
constexpr float TAU = 6.28318530717958647692f;   // DESIGN: a full turn
constexpr float LIFTOFF_S = 4.0f / 3.0f;         // DESIGN: the liftoff blast
constexpr float LIFT_S = 0.5f, TURN_S = 1.2f, TAC_BURST_S = 0.7f, TAC_TRAIL_S = 0.6f, SHOT_TRAIL_S = 0.4f;   // DESIGN: KT1StrategicFx.cpp
constexpr float BURST = 3.75f * MAP_UNIT;        // DESIGN: the tactical burst's first radius

// the state the widgets draw in, put back after
class State {
public:
	State() {
		glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_CURRENT_BIT);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_CULL_FACE);
		glDisable(GL_LIGHTING);
		glEnable(GL_BLEND);
		glEnable(GL_DEPTH_TEST);
		glDepthMask(GL_FALSE);
	}
	~State() { glPopAttrib(); }
	State(const State&) = delete;
	State& operator=(const State&) = delete;
};

} // namespace

void StrategicRule::DrawDecals() {
	if (blasts.empty()) return;
	State state;
	KT1::FxBuild::WorldMatrices matrices;
	Blend(false);
	// Keep State's depth writes off. Even a transparent scorch rim would occlude later units.
	const int viewer = ViewerKey();
	for (const Blast& b: blasts) {
		if (b.plan.decals == nullptr) continue;
		const bool own = viewer == b.allyTeam || viewer == FULL_VIEW;
		const auto seen = b.marksSeen.find(viewer);
		if (!own && seen == b.marksSeen.end()) continue;
		const float age = now - b.t0;
		const std::vector<NukeDecal>& list = b.plan.decals->decals;
		for (size_t i = list.size(); i-- > 0;) {
			const NukeDecal& d = list[i];
			if (age < d.t0 || age >= d.life || !(own || seen->second[i])) continue;
			const float fade = std::min(1.0f, (d.life - age) / 20.0f) * std::min(1.0f, (age - d.t0) / 0.3f);   // DESIGN
			GroundDisc(Ground(), b.at.x, b.at.z, d.radius * b.scale, {d.color[0], d.color[1], d.color[2], d.color[3] * fade}, 0.0f,
				3.0f + static_cast<float>(i));   // DESIGN
		}
	}
}

void StrategicRule::DrawWorld(const DrawContext& ctx) {
	if (beamDefs.empty()) beamDefs = KT1::TargetBeamDefs();
	KT1::DrawTargetBeams(beamDefs);   // KT1 port 06-046
	const CameraFacts& cam = ctx.facts.Camera();
	{
		State state;
		KT1::FxBuild::WorldMatrices matrices;
		Blend(true);
		glLineWidth(3.0f);   // DESIGN
		DrawStrategic(ctx);
		DrawInterceptors(cam);
		const int viewer = ViewerKey();
		for (const Blast& b: blasts) {
			if (b.bodies == nullptr) continue;
			// PARITY: a mesh is compared as an emitter is, with the same row of the camera's viewport (faf-re Mesh.cpp:5121-5136 with
			// Cartographic.cpp:1897; CEfxEmitter.cpp:78-102), every frame
			const CutView cut = CutAt(b.at);
			const bool own = viewer == b.allyTeam;
			for (const NukeBodyNow& at: BodiesAt(b.plan, now - b.t0)) {
				const NukeBody& body = *at.body;
				if (at.alpha <= 0.0f || at.radius <= 0.0f || !Core::View::EffectVisible(cut.depth, body.cutoff, cut.scale)) continue;
				const float3 place(b.at.x, b.at.y + at.height, b.at.z);
				if (!BodyShown(own, own && DrawSight::OwnShown(place, true), !own && DrawSight::PosSeen(place.x, place.y, place.z))) continue;
				const Rgba colour{body.color[0], body.color[1], body.color[2], at.alpha};
				if (!body.texture.empty()) {
					Blend(false);
					ShellBody(cam, {b.at.x, b.at.y + at.height, b.at.z}, at.radius, at.vert, colour, body.texture, at.shift);
					Blend(true);
				} else if (!body.stages.empty() || body.shape == "plume") {   // a mesh body (port 21-037): the dome's upper half, else whole
					Blend(false);
					MeshBody({b.at.x, b.at.y + at.height, b.at.z}, at.radius, at.vert, colour, body.shape == "dome");
					Blend(true);
				} else if (body.shape == "ring") {
					Blend(false);
					GroundRing(Ground(), b.at.x, b.at.z, at.radius, std::max(8.0f * b.scale, at.radius * 0.06f), colour, 5.0f);   // DESIGN
					Blend(true);
				} else if (body.shape == "crater" || body.shape == "disc") {
					Blend(false);
					GroundDisc(Ground(), b.at.x, b.at.z, at.radius, colour, 0.0f, 4.0f);   // DESIGN
					Blend(true);
				} else if (body.shape == "stem" || body.shape == "column") {
					for (const float k: {0.2f, 0.5f, 0.8f})   // DESIGN: a column of glows up the stem
						Glow(cam, {b.at.x, b.at.y + at.height * k, b.at.z}, at.radius * (1.0f - 0.25f * k), colour, DISC);
				} else if (body.shape == "cap" || body.shape == "sphere" || body.shape == "distortion") {
					Glow(cam, {b.at.x, b.at.y + at.height, b.at.z}, at.radius, colour, DISC);
				} else {   // dome and any other body: a glow disc at its centre height
					Glow(cam, {b.at.x, b.at.y + at.height * 0.5f, b.at.z}, at.radius, colour, DISC);
				}
			}
		}
		for (const Burst& b: bursts) {
			if (!b.on) continue;
			const float k = (now - b.t0) / look.burst_time;
			Glow(cam, b.at, look.burst_radius * (0.3f + 0.7f * k), {0.7f, 0.9f, 1.0f, 1.0f - k}, DISC);      // DESIGN
			Glow(cam, b.at, look.burst_radius * 0.4f * (1.0f - k), {1.0f, 1.0f, 1.0f, 1.0f - k}, DISC);      // DESIGN
		}
	}
	DrawPools(ctx);
	if (ctx.facts.ZoomLevel() <= TACTICAL_MAX_LEVEL) DrawTactical(ctx);
}

void StrategicRule::DrawPools(const DrawContext& ctx) {
	CheckWarps();   // includes viewer changes between Genesis and World
	const auto draw = [&](const std::string& name) {
		if (const auto at = pools.find(name); at != pools.end()) at->second->renderer.Draw(at->second->pool, ctx.facts, now);
	};
	draw("plume");
	draw("smoke");
	draw("glow");
	for (const std::string& n: texAdd) draw(n);
	for (const std::string& n: texSmoke) draw(n);
	draw("spark");
	draw("flash");
	// PRIVATE QA. Dispatched arrivals only. No coordinates, unit IDs or live target lookup.
	for (auto& w: warps) {
		const float age = now - w.start;
		if (w.qa.empty() || age > 3.8f) continue;
		const ViewerView who = view->Viewer();
		const bool own = who.allyTeam == w.allyTeam;
		const bool seen = DrawSight::PosSeen(w.source.x, w.source.y, w.source.z);
		const int key = who.spectating + 2 * who.fullView + 4 * who.globalLos + 8 * own + 16 * seen + 32 * (who.allyTeam == 0);
		++w.draws;
		if (w.previous == key && age >= w.logged && age - w.logged < 0.04f) continue;
		const bool edge = w.previous >= 0 && w.previous != key;
		w.previous = key;
		w.logged = age;
		int due = 0, live = 0, stored = 0, reused = 0, dirty = 0, flash = 0, gate = 0;
		for (const auto& t: w.qa) {
			const auto& s = t.slot;
			const auto& pool = *s.pool;
			if (pool.serials[s.index] != s.serial) { ++reused; continue; }
			const auto& p = pool.slots[s.index];
			if (pool.dirtyHi > pool.dirtyLo && s.index >= pool.dirtyLo && s.index < pool.dirtyHi) ++dirty;
			if (t.birth <= now && now < t.end) ++due;
			if (p.posBirth[3] < 0 && p.velLife[3] == 0 && p.shape[0] == 0 && p.shape[1] == 0 && p.color[3] == 0) continue;
			++stored;
			if (p.posBirth[3] <= now && now < p.posBirth[3] + p.velLife[3]) {
				++live;
				flash += t.flash;
				gate += t.gate;
			}
		}
		LOG("[P10VIEW] draw=%d f=%d age=%.5f edge=%d spec=%d full=%d global=%d ally0=%d own=%d seen=%d n=%d due=%d live=%d stored=%d flash=%d gate=%d reused=%d dirty=%d",
			w.draws, ctx.facts.Step(), age, edge, who.spectating, who.fullView, who.globalLos, who.allyTeam == 0, own, seen,
			static_cast<int>(w.qa.size()), due, live, stored, flash, gate, reused, dirty);
	}
}

void StrategicRule::DrawStrategic(const DrawContext& ctx) {
	const CameraFacts& cam = ctx.facts.Camera();
	const float t = Time(ctx.facts.Step());
	const int ally = view->Viewer().allyTeam;
	for (const auto& [id, m]: missiles) {
		const FlightPlan& p = m.plan;
		const Core::Fx::StrategicLaunch& e = m.ev;
		static const LaunchGlow PLAIN{};   // a launcher without a class
		const LaunchGlow& glow = m.look != nullptr ? m.look->glow : PLAIN;
		const auto tint = [](const float (&c)[4], float a) { return Rgba{c[0], c[1], c[2], c[3] * a}; };
		Blend(true);
		if (glow.wait[3] > 0.0f && m.prep && t >= p.order && t < p.liftoff) {
			const float k = 0.5f + 0.5f * std::sin(t * 12.0f);                                                             // DESIGN
			GroundDisc(Ground(), e.sx, e.sz, 90.0f + 40.0f * k, tint(glow.wait, 0.5f + 0.3f * k), 0.0f, 4.0f);                     // DESIGN
		}
		if (m.launch && t >= p.liftoff && t < p.liftoff + LIFTOFF_S) {
			const float k = (t - p.liftoff) / LIFTOFF_S;
			if (glow.ring[3] > 0.0f)
				GroundRing(Ground(), e.sx, e.sz, 60.0f + 260.0f * k, 60.0f, tint(glow.ring, 0.8f * (1.0f - k)), 6.0f);           // DESIGN
			if (glow.lift[3] > 0.0f)
				Glow(cam, {e.sx, view->GroundHeight(e.sx, e.sz) + 40.0f, e.sz}, 220.0f * (1.0f - k * 0.5f),                      // DESIGN
					tint(glow.lift, 0.9f * (1.0f - k)), DISC);                                                                   // DESIGN
		}
		if (ally != e.allyTeam && !(m.hasPos && SeesPos(m.pos.x, m.pos.z, true))) continue;
		if (m.trailOn) {
			const float stage = static_cast<float>(TrailStage(look, p, t));
			Blend(false);
			glLineWidth(m.look != nullptr ? m.look->width * (0.6f + 0.2f * stage) : 3.0f + 3.0f * stage);                        // DESIGN
			Rgba c{0.94f, 0.94f, 0.96f, 0.75f};                                                                                  // DESIGN
			if (m.look != nullptr) c = {m.look->rgb[0], m.look->rgb[1], m.look->rgb[2], 0.75f};                                  // DESIGN
			Trail(m.trail, t, look.trail_life, c);
			Blend(true);
			glLineWidth(3.0f);                                                                                                   // DESIGN
			Trail(m.interceptTrail, t, look.trail_life, {0.55f, 0.8f, 1.0f, 0.9f});                                              // DESIGN
		}
		Vec3 at, d;
		const bool flies = StrategicPose(m, at, d);
		if (m.look != nullptr && m.look->beam && flies) {
			const FlightClass& f = *m.look;
			const float k = f.beamLength;
			Blend(true);
			glLineWidth(1.5f);                                                                                               // DESIGN: the least on screen
			glBegin(GL_LINES);
			glColor4f(f.rgb0[0], f.rgb0[1], f.rgb0[2], f.a0);
			glVertex3f(at.x, at.y, at.z);
			glColor4f(f.rgb1[0], f.rgb1[1], f.rgb1[2], f.a1);
			glVertex3f(at.x - d.x * k, at.y - d.y * k, at.z - d.z * k);
			glEnd();
			// the same strip in the world: beamWidth elmos across, facing the camera, bright along its middle
			const Vec3 eye{at.x - cam.pos.x, at.y - cam.pos.y, at.z - cam.pos.z};
			Vec3 s{d.y * eye.z - d.z * eye.y, d.z * eye.x - d.x * eye.z, d.x * eye.y - d.y * eye.x};
			const float n = std::hypot(s.x, s.y, s.z), r = n > 1e-3f ? f.beamWidth * 0.5f / n : 0.0f;   // DESIGN: seen end on, no strip
			for (const float side: {-r, r}) {
				glBegin(GL_TRIANGLES);
				glColor4f(f.rgb0[0], f.rgb0[1], f.rgb0[2], f.a0);
				glVertex3f(at.x, at.y, at.z);
				glColor4f(f.rgb1[0], f.rgb1[1], f.rgb1[2], f.a1);
				glVertex3f(at.x - d.x * k, at.y - d.y * k, at.z - d.z * k);
				glColor4f(f.rgb0[0], f.rgb0[1], f.rgb0[2], 0.0f);
				glVertex3f(at.x + s.x * side, at.y + s.y * side, at.z + s.z * side);
				glEnd();
			}
		}
		if (flies && glow.head[3] > 0.0f) {
			Glow(cam, at, 60.0f, tint(glow.head, 1.0f), DISC);                     // DESIGN
			Glow(cam, at, 22.0f, {1.0f, 1.0f, 1.0f, glow.head[3]}, DISC);          // DESIGN
		}
		if (m.hasIntercept) Glow(cam, m.intercept, 45.0f, {0.6f, 0.85f, 1.0f, 1.0f}, DISC);   // DESIGN
	}
}

void StrategicRule::DrawInterceptors(const CameraFacts& cam) {
	const float t = Time(facts->Step());
	for (const auto& [id, i]: interceptors) {
		const bool place = i.hasPos || !i.trail.empty();
		const Vec3 p = i.hasPos || !place ? i.pos : i.trail.back().at;
		if (view->Viewer().allyTeam != i.ev.defenceAlly && !(place && SeesPos(p.x, p.z, true))) continue;
		if (i.trailOn) Trail(i.trail, t, look.trail_life, {0.55f, 0.8f, 1.0f, 0.9f});   // DESIGN
		if (!i.hasPos || i.model.model != nullptr) continue;   // its model flies instead of the light
		Glow(cam, i.pos, 45.0f, {0.6f, 0.85f, 1.0f, 1.0f}, DISC);   // DESIGN
		Glow(cam, i.pos, 16.0f, {1.0f, 1.0f, 1.0f, 1.0f}, DISC);    // DESIGN
	}
}

void StrategicRule::DrawTactical(const DrawContext& ctx) {
	const CameraFacts& cam = ctx.facts.Camera();
	if (const auto at = pools.find("tacplume"); at != pools.end()) at->second->renderer.Draw(at->second->pool, ctx.facts, now);
	{
		State state;
		KT1::FxBuild::WorldMatrices matrices;
		Blend(true);
		for (const Flash& l: lifts) {
			const float k = (now - l.t0) / LIFT_S;
			if (k < 0.0f || k > 1.0f) continue;
			Glow(cam, {l.x, view->GroundHeight(l.x, l.z) + 3.0f * MAP_UNIT, l.z}, 60.0f + 60.0f * k,   // DESIGN
				{1.0f, 0.75f, 0.4f, 0.9f * (1.0f - k)}, SMALL_DISC);                                    // DESIGN
		}
		for (const Turn& u: turns) {
			const Core::Fx::MissileRedirected& e = u.ev;
			const float k = std::clamp((now - u.t0) / TURN_S, 0.0f, 1.0f);
			const Vec3 r{e.redirectorX, view->GroundHeight(e.redirectorX, e.redirectorZ) + 3.0f * MAP_UNIT, e.redirectorZ};   // DESIGN
			Glow(cam, r, 40.0f + 80.0f * k, {0.6f, 0.5f, 1.0f, 1.0f - k}, SMALL_DISC);                  // DESIGN
			Glow(cam, r, 18.0f * (1.0f - k), {1.0f, 1.0f, 1.0f, 1.0f - k}, SMALL_DISC);                 // DESIGN
			const float y = view->GroundHeight(e.x, e.z) + 10.0f * MAP_UNIT;                            // DESIGN
			glLineWidth(3.0f);                                                                          // DESIGN
			glBegin(GL_LINE_STRIP);
			for (int i = 0; i <= 8; ++i) {                                                              // DESIGN: points of the turn
				const float s = static_cast<float>(i) / 8.0f * 0.25f;                                   // DESIGN
				glColor4f(0.7f, 0.6f, 1.0f, (1.0f - k) * (1.0f - static_cast<float>(i) / 9.0f));        // DESIGN
				glVertex3f(e.x + (e.toX - e.x) * s, y, e.z + (e.toZ - e.z) * s);
			}
			glEnd();
		}
	}
	if (const auto at = pools.find("tactrail"); at != pools.end()) at->second->renderer.Draw(at->second->pool, ctx.facts, now);
	State state;
	KT1::FxBuild::WorldMatrices matrices;
	Blend(true);
	for (const auto& [id, m]: tacticals) DrawTacticalOne(cam, m, ctx.facts.StepFraction());
	for (const Burst& b: tacticalBursts) {
		if (!b.on) continue;
		const float k = std::clamp((now - b.t0) / TAC_BURST_S, 0.0f, 1.0f);
		Glow(cam, b.at, BURST + 90.0f * k, {1.0f, 0.75f, 0.4f, 1.0f - k}, SMALL_DISC);                  // DESIGN
		Glow(cam, b.at, BURST * (1.0f - k), {1.0f, 1.0f, 0.9f, 1.0f - k}, SMALL_DISC);                  // DESIGN
		glLineWidth(2.0f);                                                                              // DESIGN
		glBegin(GL_LINES);
		for (int i = 0; i < 8; ++i) {                                                                   // DESIGN: debris streaks
			const float a = static_cast<float>(i) / 8.0f * TAU, r1 = 20.0f + 60.0f * k, r2 = BURST + 110.0f * k;   // DESIGN
			const float ca = std::cos(a), sa = std::sin(a), s2 = std::sin(a * 2.0f);                    // DESIGN
			glColor4f(1.0f, 0.8f, 0.5f, 1.0f - k);                                                      // DESIGN
			glVertex3f(b.at.x + r1 * ca, b.at.y + r1 * 0.5f * s2, b.at.z + r1 * sa);                    // DESIGN
			glColor4f(1.0f, 0.5f, 0.2f, 0.0f);                                                          // DESIGN
			glVertex3f(b.at.x + r2 * ca, b.at.y + r2 * 0.5f * s2 - 20.0f * k, b.at.z + r2 * sa);        // DESIGN
		}
		glEnd();
	}
}

bool StrategicRule::TacticalShown(const Tactical& m) const {
	return m.ended < 0 && m.seenStep == m.step && m.hasVis && facts->Step() - m.step <= 1;
}

void StrategicRule::DrawTacticalOne(const CameraFacts& cam, const Tactical& m, float fraction) {
	const int step = facts->Step();
	const float t = Time(step);
	const bool shown = TacticalShown(m);
	const Vec3 before = m.hasBefore ? m.before : m.vis;
	Vec3 d{m.vis.x - before.x, m.vis.y - before.y, m.vis.z - before.z};
	const Vec3 at{m.vis.x + d.x * fraction, m.vis.y + d.y * fraction, m.vis.z + d.z * fraction};
	const float n = std::hypot(d.x, d.y, d.z);
	if (n < 1e-3f) d = {0.0f, 1.0f, 0.0f};   // DESIGN: it stands: straight up
	else d = {d.x / n, d.y / n, d.z / n};
	if (large.tactical.on) {
		// PARITY: the body and the beam behind it each stop at their own cut-off, in every camera mode (faf-re Mesh.cpp:2821, CEfxBeam.cpp:435)
		const TacticalLook& k = large.tactical;
		if (shown) MissileBody(at, d, k.length, m.model.model == nullptr && Within(at, k.bodyCutoff) ? k.width : 0.0f, Within(at, k.exhaustCutoff) ? k.exhaust : 0.0f);
	} else {
		const float bright = 1.0f - 0.5f * std::clamp(m.progress, 0.0f, 1.0f);                          // DESIGN
		Blend(true);
		glLineWidth(2.0f);                                                                              // DESIGN
		Trail(m.trail, t, TAC_TRAIL_S, {0.95f, 0.95f, 0.97f, 0.75f * bright});                          // DESIGN
		Trail(m.trail, t, TAC_TRAIL_S / 4.0f, {1.0f, 1.0f, 1.0f, bright});                              // DESIGN
		if (shown) {
			const float body = 2.5f * MAP_UNIT;                                                         // DESIGN
			const Vec3 tail{at.x - d.x * body, at.y - d.y * body, at.z - d.z * body};
			Blend(false);
			glLineWidth(5.0f);                                                                          // DESIGN
			glBegin(GL_LINES);
			glColor4f(0.85f, 0.86f, 0.88f, 1.0f);                                                       // DESIGN
			glVertex3f(at.x, at.y, at.z);
			glColor4f(0.55f, 0.56f, 0.6f, 1.0f);                                                        // DESIGN
			glVertex3f(tail.x, tail.y, tail.z);
			glEnd();
			Blend(true);
			const float flick = 0.8f + 0.2f * std::sin(t * 51.0f + m.length);                     // DESIGN
			Glow(cam, tail, 16.0f * flick, {1.0f, 0.7f, 0.3f, 1.0f}, SMALL_DISC);                       // DESIGN
			Glow(cam, tail, 6.0f, {1.0f, 1.0f, 0.9f, 1.0f}, SMALL_DISC);                                // DESIGN
		}
	}
	if (m.shot.on && step - m.shot.step <= 1) {
		glLineWidth(3.0f);                                                                              // DESIGN
		Trail(m.shot.trail, t, SHOT_TRAIL_S, {0.55f, 0.85f, 1.0f, 1.0f});                               // DESIGN
		Glow(cam, m.shot.at, 14.0f, {0.6f, 0.9f, 1.0f, 1.0f}, SMALL_DISC);                              // DESIGN
		Glow(cam, m.shot.at, 5.0f, {1.0f, 1.0f, 1.0f, 1.0f}, SMALL_DISC);                               // DESIGN
	}
}

void StrategicRule::DrawMarkers(const DrawContext& ctx) {
	if (missiles.empty() && interceptors.empty() && tacticals.empty()) return;
	const int zoom = ctx.facts.ZoomLevel(), step = ctx.facts.Step();
	const bool overview = Overview();
	if (!ShowMarker(zoom, overview, true, true)) return;
	const int ally = view->Viewer().allyTeam;
	const float pulse = MarkerGlow(now, reduceMotion);
	const auto& cam = ctx.facts.Camera();
	State state;
	glDisable(GL_DEPTH_TEST);
	Blend(false);
	const auto mark = [&](const Vec3& at, bool friendly, bool small) {
		const auto p = HudScene::OnScreen({at.x, at.y, at.z});
		if (!(p.z < 1 && p.z >= 0 && p.x >= 0 && p.x < cam.viewW && p.y >= 0 && p.y < cam.viewH)) return;
		const float s = small ? 4.0f : 6.0f;   // DESIGN: half-width in view pixels
		const Rgba tint = friendly ? Rgba{0.35f, 0.9f, 1, 1} : Rgba{1, 0.5f, 0.25f, 1};   // DESIGN
		const auto diamond = [&](float r, Rgba c) {
			glColor4f(c.r, c.g, c.b, c.a);
			glBegin(GL_TRIANGLE_FAN);
			glVertex2f(p.x, p.y + r);
			glVertex2f(p.x + r, p.y);
			glVertex2f(p.x, p.y - r);
			glVertex2f(p.x - r, p.y);
			glEnd();
		};
		diamond(s * 2.0f, {tint.r, tint.g, tint.b, pulse});
		diamond(s + 1, {0.03f, 0.07f, 0.1f, 1});   // DESIGN: dark rim against bright terrain
		diamond(s, tint);
		diamond(s - 2, {0.035f, 0.09f, 0.14f, 1});   // DESIGN
		diamond(1.5f, {1, 1, 1, 1});   // DESIGN
	};
	// Reuse the world draw's per-observer sight rules. Never show a stale trail endpoint.
	const auto tracked = [&](const Vec3& at, int owner, bool small) {
		if (owner == ally || SeesPos(at.x, at.z, true)) mark(at, owner == ally, small);
	};
	for (const auto& [id, m]: missiles)
		if (m.hasPos && m.ended < 0) tracked(m.pos, m.ev.allyTeam, false);
	for (const auto& [id, i]: interceptors)
		if (i.hasPos) tracked(i.pos, i.ev.defenceAlly, true);
	for (const auto& [id, m]: tacticals) {
		if (!ShowMarker(zoom, overview, m.ended < 0 && step - m.step <= 1, m.hasVis && m.seenStep == m.step)) continue;
		mark(m.vis, m.ally == ally, true);
	}
}

void StrategicRule::DrawMini(const DrawContext& ctx) {
	const float t = Time(facts->Step());
	if (marks.empty() && t >= edgeUntil) return;
	const float w = static_cast<float>(ctx.miniMapW), h = static_cast<float>(ctx.miniMapH);
	const float mapX = float3::maxxpos + 1.0f, mapZ = float3::maxzpos + 1.0f;
	State state;
	glDisable(GL_DEPTH_TEST);
	Blend(false);
	glLineWidth(2.0f);                                                                                  // DESIGN
	for (const MapMark& m: marks) {
		const float k = std::fmod((t - m.t0) * 1.5f, 1.0f), x = m.x / mapX * w, y = h - m.z / mapZ * h;  // DESIGN
		const Rgba c = m.intercept ? Rgba{0.5f, 0.8f, 1.0f, 1.0f} : Rgba{1.0f, 0.25f, 0.15f, 1.0f};     // DESIGN
		MiniCircle(x, y, 4.0f + 14.0f * k, {c.r, c.g, c.b, 1.0f - k});                                  // DESIGN
		MiniCircle(x, y, 3.0f, c);                                                                      // DESIGN
	}
	if (t < edgeUntil) {
		const float k = reduceMotion ? 1.0f : 0.5f + 0.5f * std::sin(t * 12.0f);                        // DESIGN
		glColor4f(1.0f, 0.15f, 0.1f, 0.4f + 0.5f * k);                                                  // DESIGN
		glLineWidth(4.0f);                                                                              // DESIGN
		glBegin(GL_LINE_LOOP);
		glVertex2f(1.0f, 1.0f);
		glVertex2f(w - 1.0f, 1.0f);
		glVertex2f(w - 1.0f, h - 1.0f);
		glVertex2f(1.0f, h - 1.0f);
		glEnd();
	}
}

} // namespace KT1::FxFields
