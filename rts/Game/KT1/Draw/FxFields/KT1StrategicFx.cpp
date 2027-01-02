/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: StrategicFx (version 1), EFFECTS family: strategic and tactical missiles, interceptors
// and the large blast (LUA-FREE D17). A long-range shell's hit is its weapon's own (FxEvents, CriteriaFx).
//
// Replaces:   LuaUI/Widgets/gfx_strategic.lua and gfx_tactical.lua, LuaUI/fx/strategic.lua and nuke_blast.lua. The widgets
//             stand down (KT1.StandDown). The warnings' alert, ping and sound go to the HUD through Take() (kt1_strategic_bridge.lua).
// Switch:     mod option kt1_strategicfx, family kt1_fam_effects. Unsynced: draw only.
// Data:       the baked table gamedata/fx_largelook; StrategicLookConfig's compiled values
// Reads:      display events (FxEvents: the silo relay, script blasts), DrawView, DrawSight
// Draws:      WorldPreUnit (scorch), World, MiniMap. Genesis: the sim steps since the last drawn frame
// Lua:        Spring.KT1.StrategicFx: SetReduceMotion, Commander, NoBlast, Take
// Doc:        game-build docs/engine/rules/strategicfx.md

#include <algorithm>
#include <cmath>
#include <memory>

#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Game/KT1/Draw/FxCommon/FxLog.h"

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/ViewSettings/EffectDepth.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/DrawPause.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "System/Log/ILog.h"
#include "System/Config/ConfigHandler.h"

namespace KT1 {
namespace FxFields {
namespace {

constexpr const char* NAME = "StrategicFx";
constexpr int DRAW_ORDER = 6950;             // DESIGN: after the other effects, as the widgets draw after the gadgets
constexpr size_t WAITING_MAX = 4096;         // DESIGN: events kept while no frame is drawn
constexpr float TAC_TRAIL_S = 0.6f;          // DESIGN: StrategicShots.cpp
constexpr float CATCH_UP_S = 3.0f;            // DESIGN: seconds of steps caught up after a gap; older ones are skipped
constexpr float TAC_LOST_S = 2.0f;           // DESIGN: a missile not heard of for so long is forgotten
constexpr float TAC_BURST_S = 0.7f, LIFT_S = 0.5f, TURN_S = 1.2f;   // DESIGN


float GroundOf(void* ctx, float x, float z) { return static_cast<const DrawView*>(ctx)->GroundHeight(x, z); }

} // namespace

StrategicRule::StrategicRule(): Rule({NAME, 1, false, "gfx_strategic, gfx_tactical", false, true}) {}

const char* StrategicRule::Name() const { return NAME; }
unsigned StrategicRule::Phases() const {
	return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::WorldPreUnit) | PhaseBit(DrawPhase::World) | PhaseBit(DrawPhase::MiniMap) | PhaseBit(DrawPhase::Screen);
}
int StrategicRule::Order() const { return DRAW_ORDER; }
bool StrategicRule::Active() const { return Enabled() && SwitchMode() == Mode::On; }

template<class T> void StrategicRule::Hear(void (StrategicRule::*fn)(const T&, int)) {
	DisplaySink::ListenRaw(T::TYPE, [this, fn](const Core::SimHost::DisplayEvent& e) {
		T m;
		if (!Enabled() || waiting.size() >= WAITING_MAX || !e.Payload(m)) return;
		const int step = e.step;
		waiting.push_back({step, [this, fn, m, step] { (this->*fn)(m, step); }});
	});
}

void StrategicRule::Start() {
	if (Looks::FrontEnd()) return;
	KT1::FxDraw::View().Init({});
	DrawPhases::Add(this);
	Hear(&StrategicRule::OnLaunch);
	Hear(&StrategicRule::OnLeave);
	Hear(&StrategicRule::OnEnd);
	Hear(&StrategicRule::OnTacticalHit);
	Hear(&StrategicRule::OnInterceptor);
	Hear(&StrategicRule::OnInterceptorPos);
	Hear(&StrategicRule::OnInterceptorEnd);
	Hear(&StrategicRule::OnTacticalLaunch);
	Hear(&StrategicRule::OnTacticalPos);
	Hear(&StrategicRule::OnTacticalEnd);
	Hear(&StrategicRule::OnRedirect);
	Hear(&StrategicRule::OnScript);
	DisplaySink::Listen<Core::Fx::CommanderBlast>([this](const Core::Fx::CommanderBlast& m) { Commander(m); });
}

void StrategicRule::Kill() {
	ClearEvents();
	for (auto& [name, p]: pools) p->renderer.Kill();
	births.Clear();
	pools.clear();
	alias.clear();
	texAdd.clear();
	texSmoke.clear();
	beamDefs.clear();
	DropModels();
	waiting.clear();
	view = nullptr;
	facts = nullptr;
	lastStep = -1;
	prepared = failed = false;
}

void StrategicRule::ClearEvents() {
	ClearShake();
	pulse.reset();
	edgeUntil = now = 0.0f;
	recent.clear();
	removed.clear();
	missiles.clear();
	interceptors.clear();
	tubeShots.clear();
	tacticals.clear();
	tacticalFrom.clear();
	bursts.clear();
	tacticalBursts.clear();
	lifts.clear();
	turns.clear();
	marks.clear();
	blasts.clear();
	announcements.clear();
	sounds.clear();
}

// ---------------------------------------------------------------- what the rules ask

float StrategicRule::Time(int step) const { return static_cast<float>(step) * Core::Rate::StepSeconds(); }
GroundAt StrategicRule::Ground() const { return {const_cast<DrawView*>(view), &GroundOf}; }
bool StrategicRule::Overview() const { return camHandler->GetCurrentControllerNum() == CCameraHandler::CAMERA_MODE_OVERVIEW; }

bool StrategicRule::Reduced() const {
	const KT1::FxDraw::SwitchState s = KT1::FxDraw::View().State(KT1::FxDraw::Switch::Blasts);
	return (s.limiting && s.guard) || !s.on;
}

EffectSwitches StrategicRule::Switches() const {
	using KT1::FxDraw::Switch;
	const KT1::FxDraw::FxView& v = KT1::FxDraw::View();
	const bool free = !(v.State(Switch::Blasts).limiting && v.State(Switch::Blasts).guard);
	return {free, free && v.State(Switch::Lights).on, free && v.State(Switch::Decals).on, free && v.State(Switch::Shake).on, reduceMotion};
}

bool StrategicRule::May(StrategicEffect e) const { return Allowed(e, Switches()); }

bool StrategicRule::SeesPos(float x, float z, bool radarToo) const {
	// SF1, PARITY:faf-re CUserSoundManager.cpp:1817-1820, UserEntity.cpp:854-855: the layer picks the grid, Sub and Seabed water vision,
	// all else ordinary vision. Missiles and their blasts are Air, Land or Water; PosSeen takes the grid from the side of the surface
	const float y = std::max(view->GroundHeight(x, z), 0.0f);
	return DrawSight::PosSeen(x, y, z) || (radarToo && DrawSight::PosInRadar(x, y, z));
}


StrategicRule::CutView StrategicRule::CutAt(const Vec3& at) {
	using Generator = CCustomExplosionGenerator;
	const CCamera* player = CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER);
	if (KT1::FxDraw::LogOn() || !Generator::cegCullOn || player == nullptr) return {};   // no cut-off: the log records what is spawned
	return {(float3(at.x, at.y, at.z) - player->GetPos()).dot(player->GetForward()), Generator::CutScale(Generator::cegCullScale, player)};
}

bool StrategicRule::Within(const Vec3& at, float cutoff) {
	const CutView cut = CutAt(at);
	return Core::View::EffectVisible(cut.depth, cutoff, cut.scale);
}

std::string StrategicRule::OwnerName(int unit) const {
	UnitStatus s;
	UnitDefView def;
	if (!view->Status(unit, s) || !view->UnitDefInfo(s.defId, def)) return {};
	return std::string(def.name);
}

std::string StrategicRule::DefName(int defId) const {
	UnitDefView def;
	return defId >= 0 && view->UnitDefInfo(defId, def) ? std::string(def.name) : std::string();
}

// ---------------------------------------------------------------- pools

StrategicRule::Pool* StrategicRule::AddPool(const std::string& name, const KT1::FxDraw::ParticlePoolConfig& config) {
	auto p = std::make_unique<Pool>();
	KT1::FxDraw::InitPool(p->pool, config);
	if (!p->renderer.Init((std::string("StrategicFx.") + name).c_str(), p->pool.config) && !KT1::FxDraw::LogOn()) return nullptr;
	Pool* made = p.get();
	pools[name] = std::move(p);
	return made;
}

StrategicRule::Pool* StrategicRule::PoolOf(const std::string& name) {
	const auto other = alias.find(name);
	const auto at = pools.find(other != alias.end() ? other->second : name);
	return at != pools.end() ? at->second.get() : nullptr;
}

bool StrategicRule::Prepare(const DrawContext& ctx) {
	if (prepared) return true;
	if (failed || !Core::Rate::IsSet()) return false;
	large = {};
	failed = !large.Read();
	if (failed) {
		LOG_L(L_WARNING, "[KT1] StrategicFx off: no table gamedata/fx_largelook");
		return false;
	}
	struct Plain { const char* name; const char* look; int max; bool depth; };
	static constexpr Plain PLAIN[] = {{"smoke", "smoke", 4096, true},   // DESIGN: gfx_strategic.lua MakePools
		{"glow", "glow", 1024, true}, {"spark", "spark", 2048, true},
		{"flash", "glow", 64, false}};   // DESIGN: gfx_strategic.lua MakePools
	for (const Plain& p: PLAIN) {
		KT1::FxDraw::ParticlePoolConfig c;
		c.max = p.max;
		c.look = p.look;
		c.depth = p.depth;
		failed = AddPool(p.name, c) == nullptr;
		if (failed) return false;
	}
	for (const NamedPool& p: large.pools) {
		const bool smoke = p.config.look == "smoke";
		if (AddPool(p.name, p.config) != nullptr) (smoke ? texSmoke : texAdd).push_back(p.name);
		else alias[p.name] = p.config.look == "spark" ? "spark" : (smoke ? "smoke" : "glow");
	}
	KT1::FxDraw::ParticlePoolConfig plume;
	plume.max = 1024;                        // DESIGN
	plume.texture = large.puffTexture;
	plume.frames = large.puffFrames;
	AddPool("plume", plume);
	plume.max = 512;                         // DESIGN: the tactical missile's own
	AddPool("tacplume", plume);
	if (large.tactical.on) AddPool("tactrail", large.tactical.pool);
	LoadModels();
	prepared = true;
	return true;
}

// ---------------------------------------------------------------- warnings

void StrategicRule::Announce(Warning w, const char* kind, int team) {
	Announcement a;
	a.kind = kind;
	const bool replay = gameSetup != nullptr && gameSetup->hostDemo;   // no launch ping in replays
	for (int i = 0; i < w.pingCount && !replay; ++i) {
		const MapPing& p = w.pings[i];
		const bool target = std::string_view(p.label) == "target";
		if (target && team >= 0 && MergePing(look, recent, p.x, p.z, team, now)) continue;
		a.pings[a.pingCount++] = p;
		marks.push_back({p.x, p.z, now, std::string_view(p.label) == "intercept"});
	}
	if (w.edge) edgeUntil = now + look.edge_life;
	a.warning = std::move(w);
	announcements.push_back(std::move(a));
}

// ---------------------------------------------------------------- strategic missiles

void StrategicRule::OnLaunch(const Core::Fx::StrategicLaunch& ev, int step) {
	Strategic& m = missiles[ev.id];
	m = {};
	m.ev = ev;
	m.plan = PlanFlight(look, ev, Core::Rate::StepSeconds());
	UnitStatus s;
	UnitDefView def;
	const bool known = view->Status(ev.owner, s) && view->UnitDefInfo(s.defId, def);
	const std::string owner(known ? def.name : std::string_view());
	m.tree = large.TreeOf(owner, def.ident);
	m.look = large.ClassOf(def.ident);
	m.model = ModelOf(MissileKind::Strategic, owner);
	m.launch = May(StrategicEffect::Launch);
	m.trailOn = May(StrategicEffect::Trail);
	if (ev.resumed == 0) return;
	const float was = Time(step - 1);   // what fell due before the save has been shown and told
	m.warned = ev.launchStep < step;
	m.vented = was >= m.plan.order;
	m.plumed = was >= m.plan.liftoff;
	if (view->Viewer().allyTeam == ev.allyTeam) LOG("[KT1] StrategicFx: missile %d is shown again after the load", ev.id);   // save scene silo_tube
	if (m.look == nullptr) return;
	for (const auto& phase: m.look->phases) m.phaseDone.push_back(was >= m.plan.liftoff + phase.tick * 0.1f);   // DESIGN: ticks of 0.1 s
}

void StrategicRule::OnLeave(const Core::Fx::StrategicLeave& e, int) {
	const auto at = missiles.find(e.id);
	if (at == missiles.end()) return;
	Core::Fx::StrategicLaunch& ev = at->second.ev;
	ev.sx = e.sx;
	ev.sy = e.sy;
	ev.sz = e.sz;
	ev.hasHeight = 1;
}

void StrategicRule::WarnLaunch(Strategic& m, int step) {
	if (m.warned) return;
	const ViewerView who = view->Viewer();
	Warning w = LaunchWarning(look, m.ev, ViewerOf(m.ev.allyTeam, who.allyTeam, who.spectating && who.fullView),
		DrawSight::LeaderName(m.ev.team).c_str(), Core::Rate::StepSeconds(), enemyWarn);
	if (Time(step) < w.at) return;
	m.warned = true;
	Announce(std::move(w), "nuclear_launch", m.ev.team);
}

bool StrategicRule::SeesLaunch(const Core::Fx::StrategicLaunch& e) const {
	if (!DrawSight::UnderWater(e.owner)) return SeesPos(e.sx, e.sz, false);
	return DrawSight::PosSeen(e.sx, std::min(view->GroundHeight(e.sx, e.sz), -1.0f), e.sz);   // DESIGN: any height below the surface
}

void StrategicRule::OnEnd(const Core::Fx::StrategicEnd& e, int step) {
	const auto at = missiles.find(e.id);
	if (at == missiles.end()) return;
	if (e.result == 3) {   // DESIGN: it never left its launcher (FxEvent.h): no lift-off, no flight, no intercept
		missiles.erase(at);
		return;
	}
	Strategic& m = at->second;
	m.ended = e.step;
	const ViewerView who = view->Viewer();
	if (e.result != 1) {
		m.ev.interceptStep = e.step;
		m.plan.ends = std::min(m.plan.ends, Time(e.step));
		const FlightPoint p = MissileAt(look, m.ev, m.plan, std::min(Time(e.step), m.plan.ends), Ground());
		Vec3 met{m.ev.sx, LaunchPlace(m.ev).y + look.climb_height * 0.5f, m.ev.sz};   // DESIGN: half the climb
		if (p.phase != FlightPhase::None) met = p.pos;
		const bool sees = SeesPos(met.x, met.z, false);
		if (sees || who.allyTeam == m.ev.allyTeam) {
			// the interceptor's own burst; the plain light only for one without
			if (const MissileLook* own = InterceptorNear(e.id, met); own == nullptr || own->hit.empty()) bursts.push_back({met, now, May(StrategicEffect::Burst)});
			else if (May(StrategicEffect::Burst)) PlayEffect(own->hit, met, {0.0f, 1.0f, 0.0f}, true);
		}
		// ui-scan UI25: the original says nothing of an intercept (its "Nuke intercepted" line, lua.nx2:lua/ui/game/vo_computer.lua,
		// is never played): no row, ping or cue unless the option interceptwarn is on
		if (interceptWarn) Announce(InterceptWarning(look, m.ev, ViewerOf(m.ev.allyTeam, who.allyTeam, who.spectating && who.fullView),
			who.allyTeam == m.ev.defenceAlly, sees, met.x, met.z, Core::Rate::StepSeconds()), "nuclear_intercept", -1);
		return;
	}
	m.ev.x = e.x;
	m.ev.z = e.z;
	const NukeWave wave = WaveOf(e.ringElmos, e.bands, e.spreadS, std::max(0.0f, Time(step) - Time(e.step)));
	const bool sees = SeesPos(e.x, e.z, false);
	PlayBlast(m.tree.empty() ? "strategic" : m.tree, {e.x, view->GroundHeight(e.x, e.z), e.z}, sees, wave, -1, -1, m.ev.allyTeam, false, nullptr, true);
}

void StrategicRule::OnTacticalHit(const Core::Fx::StrategicTactical& m, int) {
	// its mark is laid seen or not: the shooter's side has it at once, the others when they first see the place (SeeMark)
	const bool sees = SeesPos(m.x, m.z, false);
	const auto from = tacticalFrom.find(m.id);   // told at the launch: its launcher may be dead by now
	const MissileLook* own = from != tacticalFrom.end() ? large.MissileOf(MissileKind::Tactical, DefName(from->second.ownerDef)) : nullptr;
	PlayBlast("tactical", {m.x, view->GroundHeight(m.x, m.z), m.z}, sees, {}, -1, -1, m.allyTeam, !sees, own);
	tacticalFrom.erase(m.id);
}

void StrategicRule::OnInterceptor(const Core::Fx::StrategicInterceptor& ev, int step) {
	Interceptor& i = interceptors[ev.id];
	i = {};
	i.ev = ev;
	const Vec3 middle{ev.sx, view->GroundHeight(ev.sx, ev.sz), ev.sz};
	if (ev.hasTube != 0) {
		i.tube = {ev.tubeX - middle.x, ev.tubeY - middle.y, ev.tubeZ - middle.z};
		i.way = {ev.wayX, ev.wayY, ev.wayZ};
		if (const auto more = large.tubes.find(DefName(ev.ownerDef)); more != large.tubes.end()) {
			const Vec3 off = TubeOff(more->second, tubeShots[{ev.sx, ev.sz}]++, ev.frontX, ev.frontZ);
			i.tube = {i.tube.x + off.x, i.tube.y + off.y, i.tube.z + off.z};
		}
	}
	i.pos = i.before = {middle.x + i.tube.x, middle.y + i.tube.y, middle.z + i.tube.z};
	i.model = ModelOf(MissileKind::Interceptor, DefName(ev.ownerDef));
	i.trailOn = May(StrategicEffect::Trail);
	// its weapon is no engine weapon, so nobody else plays its flash: at the tube, along it
	i.look = large.MissileOf(MissileKind::Interceptor, DefName(ev.ownerDef));
	if (ev.resumed == 0 && i.look != nullptr && !i.look->launch.empty() && ev.hasTube != 0 && May(StrategicEffect::Launch)
			&& (view->Viewer().allyTeam == ev.defenceAlly || SeesPos(ev.sx, ev.sz, false)))
		PlayEffect(i.look->launch, i.pos, i.way);
	if (const auto m = missiles.find(ev.missile); m != missiles.end()) {
		float x = 0.0f, z = 0.0f;
		SimMissileAt(m->second.ev, Time(ev.launchStep > 0 ? ev.launchStep : step), Core::Rate::StepSeconds(), x, z);
		i.startDistance = std::hypot(x - ev.sx, z - ev.sz);
	}
}

void StrategicRule::OnInterceptorPos(const Core::Fx::StrategicInterceptorPos& e, int) {
	const auto at = interceptors.find(e.id);
	if (at == interceptors.end()) return;
	Interceptor& i = at->second;
	const auto m = missiles.find(i.ev.missile);
	if (m == missiles.end()) return;
	if (e.hasTarget != 0) {   // the missile flies its own path: the simulation says where it is
		i.target[0] = e.mx;
		i.target[1] = e.mz;
		if (!i.hasTarget) i.startDistance = std::hypot(e.mx - i.ev.sx, e.mz - i.ev.sz);
		i.hasTarget = true;
	}
	i.before = i.pos;
	i.pos = InterceptorDrawn(look, m->second.ev, m->second.plan, e.x, e.z, i.startDistance, Time(e.step) - Time(i.ev.launchStep),
		Time(e.step), Core::Rate::StepSeconds(), Ground(), i.hasTarget ? i.target : nullptr, &i.tube, &i.way);
	if (e.step <= i.ev.launchStep || (i.ev.resumed != 0 && !i.hasPos)) i.before = i.pos;   // it stands in its tube yet, though the match has moved it on level: drawn along the tube
	i.hasPos = true;
	i.trail.push_back({i.pos, Time(e.step)});
}

void StrategicRule::OnInterceptorEnd(const Core::Fx::StrategicInterceptorEnd& e, int step) {
	const auto at = interceptors.find(e.id);
	if (at == interceptors.end()) return;
	Core::Fx::StrategicInterceptorPos last{e.id, e.x, e.z, e.step};
	if (at->second.hasTarget && e.result == 1) {   // a hit: it met its missile here
		last.hasTarget = 1;
		last.mx = e.x;
		last.mz = e.z;
	}
	OnInterceptorPos(last, step);
	at->second.ended = e.step;
}

void StrategicRule::LaunchLayers(const Strategic& m, bool fromOrder) {
	if (!SeesLaunch(m.ev)) return;
	NukePlan plan;
	PlanLaunch(m.look->launch, fromOrder, plan);
	if (plan.layers.empty()) return;
	const float seed = static_cast<float>(m.ev.id * 7919 + (fromOrder ? 17 : 13));   // DESIGN: the widget's seed, and one beside it
	EmitPlan(plan, LaunchPlace(m.ev), seed, {});
}

void StrategicRule::StrategicPlume(Strategic& m, int step) {
	if (!m.vented && m.launch && m.look != nullptr && PartDue(m.plan, LaunchPart::Order, Time(step))) {
		m.vented = true;
		LaunchLayers(m, true);
	}
	if (m.plumed || !m.launch || !PartDue(m.plan, LaunchPart::Liftoff, Time(step))) return;
	Pool* plume = PoolOf("plume");
	if (m.look == nullptr && plume == nullptr) return;
	m.plumed = true;
	if (m.look != nullptr) return LaunchLayers(m, false);
	if (!SeesLaunch(m.ev)) return;
	const Vec3 at = LaunchPlace(m.ev);
	const float seed = static_cast<float>(m.ev.id * 7919 + 13);   // DESIGN: the widget's seed
	const float share = Looks::GuardLimits() ? large.puffReduced : 1.0f;
	for (const auto& p: Puffs(large.strategicPuff, at, now, seed, share)) KT1::FxDraw::AddParticle(plume->pool, p);
}

void StrategicRule::StepStrategic(int step) {
	const float t = Time(step);
	const ViewerView who = view->Viewer();
	for (auto it = missiles.begin(); it != missiles.end();) {
		Strategic& m = it->second;
		WarnLaunch(m, step);
		StrategicPlume(m, step);
		const FlightPoint p = MissileAt(look, m.ev, m.plan, t, Ground());
		if (p.phase != FlightPhase::None) {
			m.trail.push_back({p.pos, t});
			if (m.look != nullptr && m.trailOn && (who.allyTeam == m.ev.allyTeam || SeesPos(p.pos.x, p.pos.z, true))) {
				const FlightClass& f = *m.look;
				m.phaseDone.resize(f.phases.size());
				const float rate = static_cast<float>(Core::Rate::StepsPerSecond());
				for (size_t i = 0; i < f.phases.size(); ++i) {
					if (m.phaseDone[i] || t < m.plan.liftoff + f.phases[i].tick * 0.1f) continue;   // DESIGN: ticks of 0.1 s
					m.phaseDone[i] = true;
					Vec3 vel;
					if (m.hasPos) vel = {(p.pos.x - m.pos.x) * rate, (p.pos.y - m.pos.y) * rate, (p.pos.z - m.pos.z) * rate};
					EmitLayers(f.phases[i].layers, p.pos, static_cast<float>(m.ev.id * 31 + static_cast<int>(i) + 1), vel);   // DESIGN: seed
				}
				const int every = std::max(1, Core::Rate::StepsPerSecond() / 10);   // DESIGN: fx_stm.lua UNDER_EVERY, 0.1 s
				if (p.pos.y < 0.0f && step % every == 0) EmitLayers(f.under, p.pos, static_cast<float>(m.ev.id * 13 + step), {});   // DESIGN
				if (!f.exitWater.empty() && m.hasPos && m.pos.y < 0.0f && p.pos.y >= 0.0f && !m.exited) {
					m.exited = true;
					EmitLayers(f.exitWater, {p.pos.x, 0.0f, p.pos.z}, static_cast<float>(m.ev.id * 17), {});   // DESIGN: seed
				}
			}
			m.pos = p.pos;
			m.hasPos = true;
			if (m.ev.defenceUnit != 0 && m.plan.intercepted) {
				const Vec3 from{m.ev.dx, view->GroundHeight(m.ev.dx, m.ev.dz), m.ev.dz};
				const FlightPoint i = InterceptorAt(m.plan, from, p.pos, t);
				if (i.phase != FlightPhase::None) {
					m.interceptTrail.push_back({i.pos, t});
					m.intercept = i.pos;
					m.hasIntercept = true;
				}
			}
		} else {
			m.hasPos = m.hasIntercept = false;
		}
		while (!m.trail.empty() && t - m.trail.front().time > look.trail_life) m.trail.pop_front();
		while (!m.interceptTrail.empty() && t - m.interceptTrail.front().time > look.trail_life) m.interceptTrail.pop_front();
		const bool gone = m.ended >= 0 && t - Time(m.ended) > look.trail_life && m.trail.empty();
		it = gone ? missiles.erase(it) : std::next(it);
	}
	for (auto it = interceptors.begin(); it != interceptors.end();) {
		Interceptor& i = it->second;
		while (!i.trail.empty() && t - i.trail.front().time > look.trail_life) i.trail.pop_front();
		if (i.ended >= 0 && step > i.ended) i.hasPos = false;
		it = i.ended >= 0 && i.trail.empty() ? interceptors.erase(it) : std::next(it);
	}
}

// ---------------------------------------------------------------- the steps

void StrategicRule::Fade(int step) {
	const float t = Time(step);
	std::erase_if(bursts, [&](const Burst& b) { return t - b.t0 > look.burst_time; });
	std::erase_if(tacticalBursts, [&](const Burst& b) { return t - b.t0 > TAC_BURST_S; });
	std::erase_if(lifts, [&](const Flash& l) { return t - l.t0 > LIFT_S; });
	std::erase_if(turns, [&](const Turn& u) { return t - u.t0 > TURN_S; });
	std::erase_if(marks, [&](const MapMark& m) { return t - m.t0 > look.ping_life; });
	std::erase_if(blasts, [&](const Blast& b) { return t > b.ends; });
	std::erase_if(tacticals, [&](const auto& item) {
		const Tactical& m = item.second;
		if (m.ended >= 0) return m.trail.empty() || t - Time(m.ended) > TAC_TRAIL_S;
		return t - Time(m.step) > TAC_LOST_S;
	});
}

void StrategicRule::Step(int step) {
	now = Time(step);
	size_t n = 0;
	for (; n < waiting.size() && waiting[n].step <= step; ++n) waiting[n].run();
	waiting.erase(waiting.begin(), waiting.begin() + static_cast<std::ptrdiff_t>(n));
	StepStrategic(step);
	LayMarks();
	Fade(step);
	if (step % Core::Rate::Every(0.1f) == 0) LookAtMarks();   // PARITY: one look a tick, 0.1 s
}

void StrategicRule::ClearShake() {
	if (!shaking) return;
	auto* view3d = CCameraHandler::GetActiveCamera();
	// A local death or scripted camera may have taken over since our last write.
	if (view3d && view3d->posOffset == float3(lastOffset.x, lastOffset.y, lastOffset.z))
		view3d->posOffset = ZeroVector;
	shaking = false;
}

void StrategicRule::Shake(const DrawContext& ctx) {
	// Consume each request once. A weaker pulse cannot resume after its replacement expires.
	const NukeConfig& k = large.nuke;
	for (Blast& b: blasts) {
		if (!b.plan.pulse) continue;
		if (b.plan.shake != nullptr) {          // the warhead's own phases: they add, none replaces another
			const NukePhase& first = b.plan.shake->front();
			if (now < b.t0 + first.t0) continue;
			b.plan.pulse = false;
			for (const NukePhase& ph: *b.plan.shake)
				Core::ViewSettings::StartShake(pulse, {b.at, ph.reach * b.scale, ph.amp * b.scale, ph.time, b.t0 + ph.t0, 0.0f, true});
			continue;
		}
		if (now < b.t0 + k.pulseT0) continue;
		b.plan.pulse = false;
		Core::ViewSettings::StartShake(pulse, {b.at, k.pulseReach * b.scale, k.pulseAmp * b.scale, k.pulseTime, b.t0 + k.pulseT0, 0.0f, !k.pulseExtra.empty()});
		for (const NukePhase& ph: k.pulseExtra)     // the original's later phases add to the first, none replaces it
			Core::ViewSettings::StartShake(pulse, {b.at, ph.reach * b.scale, ph.amp * b.scale, ph.time, b.t0 + ph.t0, 0.0f, true});
	}
	pulse.Prune(now);
	if (!pulse || !May(StrategicEffect::Shake)) return ClearShake();
	CCamera* view3d = CCameraHandler::GetActiveCamera();
	const auto& c = ctx.facts.Camera().pos;
	const float strength = configHandler->GetFloatSafe("KardashevFxShakeStrength", 1.0f);
	const bool ortho = view3d->GetProjType() == CCamera::PROJTYPE_ORTHO;
	if (DrawPause::Paused() && !ortho && strength > 0) return;
	Vec3 offset;
	bool any = false;
	for (int i = 0; i < pulse.Count(); i++) {
		Vec3 one;
		if (!StrategicOffset(pulse.At(i), {c.x, c.y, c.z}, now, ortho, strength, one)) continue;
		offset.x += one.x;
		offset.y += one.y;
		offset.z += one.z;
		any = true;
	}
	if (!any) return ClearShake();
	lastOffset = offset;
	view3d->posOffset = float3(offset.x, offset.y, offset.z);
	shaking = true;
}

void StrategicRule::Genesis(const DrawContext& ctx) {
	KT1::FxDraw::View().Frame(ctx.facts);
	const int step = ctx.facts.Step();
	if (step < lastStep) {
		// A rewind must not replay old alerts or leave future markers on the map.
		ClearEvents();
		std::erase_if(waiting, [step](const Waiting& w) { return w.step > step; });
	}
	if (lastStep < 0 || step < lastStep || step - lastStep > Core::Rate::Steps(CATCH_UP_S)) lastStep = step - 1;
	while (lastStep < step) Step(++lastStep);
	now = (static_cast<float>(step) + ctx.facts.StepFraction()) * Core::Rate::StepSeconds();
	births.Run(now, &StrategicRule::Within);
	Shake(ctx);
}

void StrategicRule::Draw(const DrawContext& ctx) {
	view = &ctx.view;
	facts = &ctx.facts;
	if (!Prepare(ctx)) return;
	switch (ctx.phase) {
		case DrawPhase::Genesis: Genesis(ctx); break;
		case DrawPhase::WorldPreUnit: DrawDecals(); break;
		case DrawPhase::World: DrawWorld(ctx); break;
		case DrawPhase::MiniMap: DrawMini(ctx); break;
		case DrawPhase::Screen: DrawMarkers(ctx); break;
		default: break;
	}
}

} // namespace FxFields

KT1_REGISTER_SYSTEM(StrategicFx, 6950, FxFields::StrategicRule)   // DESIGN: run order, after the other effects

} // namespace KT1
