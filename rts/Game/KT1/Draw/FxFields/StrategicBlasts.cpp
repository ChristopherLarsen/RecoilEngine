/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the large blasts (gfx_strategic.lua Blast).

#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Game/KT1/Draw/FxCommon/FxLog.h"
#include "System/Log/ILog.h"

#include <map>
#include <algorithm>
#include <cmath>

#include "Game/Camera.h"
#include "Game/GameSetup.h"
#include "Game/GameHelper.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Draw/Decals/DecalsApi.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Map/BaseGroundDrawer.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/Light.h"
#include "Rendering/GL/LightHandler.h"
#include "Sim/Projectiles/ExplosionGenerator.h"

namespace KT1::FxFields {
namespace {

constexpr int PULSE_TTL_PRIORITY = 10;       // DESIGN: the fireball light's

} // namespace

// ---------------------------------------------------------------- the large blast

void StrategicRule::ShineLight(const NukeLight& l, const Vec3& at, float scale) {
	// as AddMapLight from LuaUI: only with full read access
	if (!view->Viewer().fullView || readMap == nullptr) return;
	GL::LightHandler* handler = readMap->GetGroundDrawer()->GetLightHandler();
	if (handler == nullptr) return;
	const float position[3] = {at.x, at.y + 200.0f * scale, at.z};   // DESIGN
	const float keep[3] = {1.0f, 1.0f, 1.0f}, decay[3] = {0.9f, 0.9f, 0.9f};   // DESIGN
	const float3 colour(l.color[0], l.color[1], l.color[2]);
	GL::Light light;
	light.SetPosition(position);
	light.SetDiffuseColor(colour * 4.0f);                            // DESIGN
	light.SetSpecularColor(colour);
	light.SetDiffuseDecayRate(decay);
	light.SetSpecularDecayRate(decay);
	light.SetAmbientDecayRate(keep);
	light.SetDecayFunctionType(keep);
	light.SetRadius(l.radius * scale);
	light.SetTTL(static_cast<unsigned>(l.life / Core::Rate::StepSeconds()));
	light.SetPriority(PULSE_TTL_PRIORITY);
	light.SetIgnoreLOS(false);
	handler->AddLight(light);
}

namespace {
using LayerLog = std::map<const NukeLayer*, KT1::FxDraw::LogLayer>;
}

void StrategicRule::WriteLayers(const std::map<const NukeLayer*, KT1::FxDraw::LogLayer>& log, const char* look, const char* stage,
	const Vec3& at) {
	for (const auto& [l, made] : log)
		made.Write("strategic", look, stage, l->id.c_str(), l->pool, "-", -1.0f, at, now, l->blendCode);
}

// Outside the sim step, like the host's DisplaySink: a generator makes unsynced projectiles only. FxEvents loaded the name at game setup
// (FxEventsNames.cpp), so this gives out no new id.
void StrategicRule::PlayEffect(const std::string& name, const Vec3& at) {
	const unsigned int id = explGenHandler.LoadCustomGeneratorID(name.c_str());
	if (id == CExplosionGeneratorHandler::EXPGEN_ID_INVALID) return;
	const CCustomExplosionGenerator::MadeUnseen unseen(true);   // PARITY: a nuke's blast emitters have EmitIfVisible = false (effects.nx2 nuke_base, nuke_head_*, nuke_plume ...)
	explGenHandler.GenExplosion(id, float3(at.x, at.y, at.z), UpVector, 0.0f, 0.0f, 1.0f, nullptr, ExplosionHitObject());
}

void StrategicRule::PlayBlast(const std::string& variant, const Vec3& at, bool heard, const NukeWave& wave, int defId, int team, int allyTeam,
		bool hidden, const MissileLook* own) {
	const float ground = view->GroundHeight(at.x, at.z);
	const Vec3 base{at.x, std::max(ground, 0.0f), at.z};
	const float3 screen = camera->CalcViewPortCoordinates(float3(at.x, base.y, at.z));
	const CameraFacts& cam = facts->Camera();
	const bool onScreen = screen.z < 1.0f && screen.x >= 0.0f && screen.x <= cam.viewW && screen.y >= 0.0f && screen.y <= cam.viewH;
	// PARITY: audio/CUserSoundManager.cpp:1813-1833: a sound of the world is silent where neither the listener's army nor an ally sees, whoever fired
	if (heard) sounds.push_back({defId >= 0 ? "commander" : variant, base, onScreen, defId, team});   // only a commander's blast names its unit
	const EffectSwitches sw = Switches();
	using KT1::FxDraw::Switch;
	const KT1::FxDraw::FxView& v = KT1::FxDraw::View();
	NukeState s;
	s.water = ground < 0.0f;
	s.reduced = Reduced();
	s.lights = v.State(Switch::Lights).on;
	s.decals = v.State(Switch::Decals).on;
	s.marks = KT1::FxDecals::Active();
	s.shake = v.State(Switch::Shake).on;
	s.reduceMotion = sw.reduceMotion;
	s.wave = wave;
	s.hidden = hidden;
	const NukeVariant* set = large.nuke.Find(variant);
	Vec3 struck = base;                  // the unit it hit, for an effect of its own
	if (set != nullptr && set->hitRadius > 0.0f) {
		for (const int id: view->UnitIds()) {
			UnitStatus u;
			if (view->Status(id, u) && std::hypot(u.midPos.x - at.x, u.midPos.z - at.z) <= set->hitRadius) {
				s.unitHit = true;
				struck = {at.x, std::max(base.y, u.midPos.y), at.z};
				break;
			}
		}
	}
	if (KT1::FxDraw::LogOn()) s.reduced = false;
	Blast b;
	PlanNuke(large.nuke, variant, s, b.plan);
	if (!b.plan.ok) return;
	if (own != nullptr && !own->hit.empty()) {   // the marks, the sound and the shake stay the variant's
		b.plan.layers.clear();
		b.plan.light = nullptr;
		b.plan.effect = nullptr;
		if (!hidden) PlayEffect(s.unitHit && !own->unitHit.empty() ? own->unitHit : own->hit, struck);
	}
	const float grade = variant == "lch_dz" && !s.water ? LauncherRingGrade(base, Ground()) : 0.0f;
	WarpGroup* warp = nullptr;
	if (variant == "commander_warp") {
		const ViewerView who = view->Viewer();
		warp = &warps.emplace_back();
		warp->source = at;
		warp->allyTeam = allyTeam;
		// Either override bypasses point sight. Losing the last one must recheck this arrival.
		warp->viewer.NeedsClear(who.allyTeam, who.fullView || who.globalLos, facts->Step());
	}
	LayerLog log;
	const NukeEmitted out = EmitNuke(b.plan, base, now, NukeSeed(at.x, at.z, facts->Step()),
		[&](const NukeLayer& l, KT1::FxDraw::ParticleAdd p) {
			if (Pool* pool = PoolOf(l.pool); pool != nullptr) {
				if (grade > 0.0f && l.pool == "fx8_ring")
					p.vel.y += LauncherRingSpeed(grade, pool->pool.config.lift, p.size1, p.life);
				const int32_t slot = births.Add(pool->pool, p, base, l.cutoff, now + l.t0 + l.dur);
				if (warp != nullptr && slot >= 0) {
					warp->slots.push_back({&pool->pool, slot, pool->pool.serials[slot], p.lead > 0.0f && !l.fog});
					warp->until = std::max(warp->until, p.birth + p.life);
					const auto& options = CGameSetup::GetModOptions();
					const auto qa = options.find("p10view");
					if (qa != options.end() && (qa->second == "global" || qa->second == "spec" || qa->second == "owner")) {
						warp->start = now;
						warp->qa.push_back({warp->slots.back(), p.birth, p.birth + p.life, l.id == "wflash2", l.id == "wgate"});
					}
				}
			}
			if (KT1::FxDraw::LogOn()) log[&l].Add(p, base, now);
		});
	if (KT1::FxDraw::LogOn()) {
		WriteLayers(log, variant.c_str(), s.unitHit ? "unit" : "land", base);
		LOG("[FXLOG] sys=blast look=%s stage=%s scale=%.3f at=%.1f,%.1f,%.1f t=%.3f", variant.c_str(), s.unitHit ? "unit" : "land",
			b.plan.scale, base.x, base.y, base.z, now);
		if (b.plan.decals != nullptr)
			for (const NukeDecal& d : b.plan.decals->decals)
				LOG("[FXLOG] sys=decal look=%s radius=%.3f life=%.3f t0=%.3f rgba=%.3f,%.3f,%.3f,%.3f", variant.c_str(), d.radius * b.plan.scale,
					d.life, d.t0, d.color[0], d.color[1], d.color[2], d.color[3]);
	}
	b.at = base;
	b.t0 = now;
	b.scale = b.plan.scale;
	b.allyTeam = allyTeam;
	b.bodies = b.plan.bodies;
	b.ends = now + std::max(out.last, BodyEnds(b.plan));
	if (b.plan.light != nullptr) ShineLight(*b.plan.light, base, b.scale);
	if (b.plan.effect != nullptr) PlayEffect(*b.plan.effect, base);
	blasts.push_back(std::move(b));
}

// a blast's own marks, each at its time. Its owner's side sees them at once, the others when they see the place (NukeBlast.h SeeMark)
void StrategicRule::LayMarks() {
	for (Blast& b: blasts) {
		if (b.plan.marks == nullptr) continue;
		for (; b.laid < b.plan.marks->size() && now >= b.t0 + (*b.plan.marks)[b.laid].t0; ++b.laid) {
			const NukeMark& m = (*b.plan.marks)[b.laid];
			Core::Fx::Scorch e;
			e.pos = b.at;
			e.size = m.width;
			e.lifeS = m.life > 0.0f ? m.life : -1.0f;
			e.cutoff = m.cut;
			e.source = m.crater ? Core::Fx::ScorchSource::Script : Core::Fx::ScorchSource::ScriptScorch;
			if (b.allyTeam >= 0 && b.allyTeam < Core::Fx::SEEN_ALLY_TEAMS) e.seen = Core::Fx::SeenMask(1) << b.allyTeam;
			if (!KT1::FxDecals::Lay(e)) break;     // not ready yet: asked again the next step
		}
	}
}

void StrategicRule::EmitLayers(const std::vector<NukeLayer>& layers, const Vec3& at, float seed, const Vec3& vel) {
	if (layers.empty()) return;
	NukePlan plan;
	for (const NukeLayer& l: layers) plan.layers.push_back({&l, l.count, false});
	EmitPlan(plan, at, seed, vel);
}

void StrategicRule::EmitPlan(const NukePlan& plan, const Vec3& at, float seed, const Vec3& vel) {
	LayerLog log;
	EmitNuke(plan, at, now, seed, [&](const NukeLayer& l, KT1::FxDraw::ParticleAdd p) {
		p.vel = {p.vel.x + vel.x, p.vel.y + vel.y, p.vel.z + vel.z};
		if (Pool* pool = PoolOf(l.pool); pool != nullptr) births.Add(pool->pool, p, at, l.cutoff, now + l.t0 + l.dur);
		if (KT1::FxDraw::LogOn()) log[&l].Add(p, at, now);
	});
	if (KT1::FxDraw::LogOn()) WriteLayers(log, "strategic", "path", at);
}

void StrategicRule::Commander(const Core::Fx::CommanderBlast& m) {
	if (!Enabled()) return;
	waiting.push_back({m.killStep, [this, m] {
		if (m.noBlast != 0) {
			removed.insert(m.unit);
			return;
		}
		removed.erase(m.unit);   // a later occupant of an old unit id
		// PARITY:lua/sim/weapons/ACUDeathWeapon.lua:40-43, faf-re entity/Entity.cpp:1922, 1944: its own side hears it; one under water asks
		// water vision, as its place is below the surface
		const bool fogged = !DrawSight::PosSeen(m.pos.x, m.pos.y, m.pos.z) && view->Viewer().allyTeam != m.allyTeam;
		// PARITY: units/U?L0001 DeathWeapon ProjectileId: a commander dies in its own faction's strategic blast
		UnitDefView def;
		const std::string own = view->UnitDefInfo(m.defId, def) ? large.TreeOf(std::string(def.name)) : std::string();
		PlayBlast(large.nuke.Find(own) != nullptr ? own : "commander", m.pos, !fogged, {}, m.defId, m.team, m.allyTeam);
	}});
}

// PARITY:lua/sim/units/CommandUnit.lua WarpInEffectThread, effects/Entities/UnitTeleport01/UnitTeleport01_script.lua: the commander
// arrives in a blue gate flash with rising energy, a ring and mist, a scorch under it and steam off the unit. Ours is the data tree
// "commander_warp" (gamedata/fx_nuke.lua) drawn with our own sprites where the commander becomes active. Seen as any effect: by its
// own side, or where the viewer sees the place; its sound is the arrival cue's, not the blast's.
void StrategicRule::Warp(const Core::Fx::CommanderWarp& m) {
	constexpr const char* WARP = "commander_warp";
	if (!Enabled() || large.nuke.Find(WARP) == nullptr) return;
	if (!DrawSight::PosSeen(m.pos.x, m.pos.y, m.pos.z) && view->Viewer().allyTeam != m.allyTeam) return;
	PlayBlast(WARP, m.pos, false, {}, -1, m.team, m.allyTeam);
	LOG("[KT1FX] commander warp unit %d at %.0f %.0f", m.unit, m.pos.x, m.pos.z);
}

// Only the arrival has both a sight-gated source and a mix of fog and sight layers.
// Preserve the original slot order and occupancy. Never touch a later user of a slot.
void StrategicRule::CheckWarps(bool reset) {
	if (warps.empty()) return;
	const ViewerView who = reset ? ViewerView{} : view->Viewer();
	for (WarpGroup& w: warps) {
		const bool ended = reset || now > w.until;
		const bool changed = !ended && w.viewer.NeedsClear(who.allyTeam, who.fullView || who.globalLos, facts->Step());
		bool checked = false, allowed = false;
		for (WarpSlot& s: w.slots) {
			if (s.pool == nullptr) continue;
			auto& pool = *s.pool;
			if (pool.serials[s.index] != s.serial) {
				s.pool = nullptr;
				continue;
			}
			auto& p = pool.slots[s.index];
			const bool due = s.pending && p.posBirth[3] <= now;
			if (!ended) {
				if (!changed && !due) continue;
				if (!checked) {
					allowed = who.allyTeam == w.allyTeam || DrawSight::PosSeen(w.source.x, w.source.y, w.source.z);
					checked = true;
				}
				if (due) s.pending = false;
				if (allowed) continue;
			}
			// No resurrection on reacquisition or rewind. Zero shape and alpha too:
			// the vertex shader clamps zero life and an LOD ticket can restore it.
			p = {};
			p.posBirth[3] = -1.0f;
			if (pool.dirtyHi <= pool.dirtyLo) pool.dirtyLo = s.index;
			pool.dirtyLo = std::min(pool.dirtyLo, s.index);
			pool.dirtyHi = std::max(pool.dirtyHi, s.index + 1);
			s.pool = nullptr;
		}
		if (ended) w.slots.clear();
	}
	std::erase_if(warps, [](const WarpGroup& w) { return w.slots.empty(); });
}

int StrategicRule::ViewerKey() const {
	const ViewerView who = view->Viewer();
	return who.spectating && who.fullView ? FULL_VIEW : who.allyTeam;
}

// once a tick of the original: which marks of another side the viewer's side sees for the first time
void StrategicRule::LookAtMarks() {
	const int viewer = ViewerKey();
	for (Blast& b: blasts) {
		if (b.plan.decals == nullptr || viewer == b.allyTeam || viewer == FULL_VIEW) continue;
		const std::vector<NukeDecal>& list = b.plan.decals->decals;
		std::vector<bool>& seen = b.marksSeen[viewer];
		seen.resize(list.size());
		for (size_t i = 0; i < list.size(); ++i) {
			const float age = now - b.t0;
			if (seen[i] || age < list[i].t0 || age >= list[i].life) continue;
			seen[i] = SeeMark(b.at.x, b.at.z, list[i].radius * b.scale,
				[this](float x, float z) { return SeesPos(x, z, false); });
		}
	}
}

void StrategicRule::Script(const std::string& variant, const Vec3& at, int allyTeam) {
	if (large.nuke.Find(variant) == nullptr) return;
	PlayBlast(variant, at, SeesPos(at.x, at.z, false), {}, -1, -1, allyTeam);
}

void StrategicRule::OnScript(const Core::Fx::ScriptBlast& m, int) {
	using Core::Fx::ScriptTree;
	const char* name = "";
	switch (m.tree) {
		case ScriptTree::NukDq: name = "nuk_dq"; break;
		case ScriptTree::NukDp: name = "nuk_dp"; break;
		case ScriptTree::NukDz: name = "nuk_dz"; break;
		case ScriptTree::ClsA: name = "cls_a"; break;
		case ScriptTree::StmDh: name = "stm_dh"; break;
		case ScriptTree::LchDz:   // a launcher's own end: part of its death, whose sounds play already
			if (large.nuke.Find("lch_dz") != nullptr) PlayBlast("lch_dz", m.pos, false, {}, -1, -1, m.allyTeam);
			return;
		case ScriptTree::None: return;
	}
	Script(name, m.pos, m.allyTeam);
}

} // namespace KT1::FxFields
