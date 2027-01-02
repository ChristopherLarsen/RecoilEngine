/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the API of the synced effect system. While the system is not live (off or check) every call does nothing
// and answers its neutral value.

#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"

#include <cstdio>
#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"
#include "System/float3.h"

namespace KT1::Fx {

namespace {

using Core::Fx::FxEnv;

// a per second speed or rate as a per step value
float PerStep(float perSecond) { return perSecond / static_cast<float>(Core::Rate::StepsPerSecond()); }

bool SpawnRef(System& s, const Core::Fx::EffectRef& ref, const float3& pos, const float3& dir, Core::Fx::Priority priority,
	float length, Core::Projectiles::HitEnd end) {
	return s.Run([&](const FxEnv& env) {
		return Core::Fx::Spawn(env, ref, ToVec(pos), ToVec(dir), priority, length, end);
	});
}

// an ability relay, unless the mod options turn them off
template<class F> bool Relay(F&& fn) {
	System* s = Live();
	return s != nullptr && !s->options.relaysOff && s->Run(fn);
}

} // namespace

bool Active() { return Live() != nullptr; }

void CaptureShotVelocities(int step) {
	System* s = Live();
	if (s != nullptr && s->publisher != nullptr) s->publisher->CaptureShotVelocities(step);
}

int32_t EffectId(std::string_view name) {
	System* s = Live();
	return (s != nullptr) ? s->Ref(name).effect : Core::Fx::NO_EFFECT;
}

bool Name(std::string_view faction, std::string_view fxClass, std::string_view scale, std::string_view part,
	char* out, size_t size) {
	if (out != nullptr && size > 0) out[0] = 0;
	if (Live() == nullptr || out == nullptr || size == 0) return false;
	const std::string name = Core::Fx::LibraryName(faction, fxClass, scale, part);
	const int n = std::snprintf(out, size, "%s", name.c_str());
	return n >= 0 && static_cast<size_t>(n) < size;
}

bool Spawn(int32_t effect, const float3& pos, const float3& dir, Core::Fx::Priority priority, float length, Core::Projectiles::HitEnd end) {
	System* s = Live();
	return s != nullptr && SpawnRef(*s, s->RefOf(effect), pos, dir, priority, length, end);
}

bool Spawn(std::string_view name, const float3& pos, const float3& dir, Core::Fx::Priority priority, float length, Core::Projectiles::HitEnd end) {
	System* s = Live();
	return s != nullptr && SpawnRef(*s, s->Ref(name), pos, dir, priority, length, end);
}

bool Move(Core::Fx::MoveKind kind, Core::Fx::SizeBucket size, const float3& pos, bool quadPads) {
	System* s = Live();
	return s != nullptr && s->MoveEffect(kind, size, ToVec(pos), quadPads);
}

bool Intercept(const float3& pos, const float3* from) {
	System* s = Live();
	if (s == nullptr) return false;
	const Core::Fx::Vec3 shooter = (from != nullptr) ? ToVec(*from) : Core::Fx::Vec3{};
	return s->Run([&](const FxEnv& env) {
		return Core::Fx::Intercept(env, ToVec(pos), (from != nullptr) ? &shooter : nullptr);
	});
}

void ShieldStruck(int32_t weaponDef, int32_t owner, const float3& pos, const float3& dir) {
	System* s = Live();
	if (s != nullptr) s->Run([&](const FxEnv& env) { Core::Fx::OnShieldStruck(env, {weaponDef, owner, ToVec(pos), ToVec(dir)}); });
}

void ShotRemoved(int32_t weaponDef, const float3& pos) {
	System* s = Live();
	if (s != nullptr) s->Run([&](const FxEnv& env) { Core::Fx::OnShotRemoved(env, weaponDef, ToVec(pos)); });
}

float Scale() {
	const System* s = Live();
	return (s != nullptr) ? s->state.budget.ScaleValue() : 0.0f;
}

Core::Fx::BudgetStats Stats() {
	const System* s = Live();
	return (s != nullptr) ? s->state.budget.Stats() : Core::Fx::BudgetStats{};
}

uint32_t Intercepts() {
	const System* s = Live();
	return (s != nullptr) ? s->state.intercepts : 0u;
}

bool Teleport(Core::Fx::TeleportKind kind, int32_t unit, float fromX, float fromZ, float toX, float toZ, float value) {
	Core::Fx::Teleport e;
	e.kind = kind;
	e.unit = unit;
	e.from = {fromX, 0.0f, fromZ};
	e.to = {toX, 0.0f, toZ};
	e.value = value;
	return Relay([&](const FxEnv& env) { return Core::Fx::RelayTeleport(env, e); });
}

bool TeleportPad(Core::Fx::TeleportPadKind kind, int32_t unit, int32_t allyTeam, Core::Fx::Faction faction, const float3& from,
	const float3& to, float radius, float charge) {
	Core::Fx::TeleportPad e;
	e.kind = kind;
	e.faction = faction;
	e.unit = unit;
	e.allyTeam = allyTeam;
	e.from = ToVec(from);
	e.to = ToVec(to);
	e.radius = radius;
	e.charge = charge;
	return Relay([&](const FxEnv& env) { return Core::Fx::RelayTeleportPad(env, e); });
}

bool Crash(int32_t unit) {
	return Relay([&](const FxEnv& env) { return Core::Fx::RelayCrash(env, unit); });
}

bool Remnant(int32_t unit, const float3& pos) {
	return Relay([&](const FxEnv& env) { return Core::Fx::RelayRemnant(env, unit, ToVec(pos)); });
}

bool RemnantBeam(int32_t unit, const float3& from, const float3& to) {
	return Relay([&](const FxEnv& env) { return Core::Fx::RelayRemnantBeam(env, unit, ToVec(from), ToVec(to)); });
}

bool Sacrifice(int32_t engineer, int32_t site, const float3& pos, float buildBefore, float buildAfter) {
	Core::Fx::Sacrifice e;
	e.engineer = engineer;
	e.site = site;
	e.pos = ToVec(pos);
	e.before = buildBefore;
	e.after = buildAfter;
	return Relay([&](const FxEnv& env) { return Core::Fx::RelaySacrifice(env, e); });
}

bool ForwardBlast(Core::Fx::BlastClass cls, Core::Fx::BlastFamily family, Core::Fx::Faction faction, const float3& pos,
	int32_t weaponDef) {
	System* s = Live();
	return s != nullptr && s->ForwardBlast(cls, family, faction, ToVec(pos), weaponDef);
}

Core::Fx::BlastClass ClassOf(int32_t weaponDef) {
	const System* s = Live();
	const Core::Fx::SynWeapon* w = (s != nullptr) ? s->Weapon(weaponDef) : nullptr;
	return (w != nullptr) ? w->blastClass : Core::Fx::BlastClass::None;
}

Core::Fx::BlastFamily FamilyOf(int32_t weaponDef) {
	const System* s = Live();
	const Core::Fx::SynWeapon* w = (s != nullptr) ? s->Weapon(weaponDef) : nullptr;
	return (w != nullptr && w->blastClass != Core::Fx::BlastClass::None) ? w->blastFamily : Core::Fx::BlastFamily::None;
}

void WreckPlaced(int32_t feature, int32_t unit, int32_t deathStep) {
	System* s = Live();
	if (s == nullptr) return;
	Core::Fx::PlaceWreck(s->state.wrecks, s->config.wreck, feature, s->world);
	if (s->publisher != nullptr) s->publisher->Placed(unit, deathStep, feature);
}

bool WreckMoving(int32_t feature) {
	const System* s = Live();
	return s != nullptr && Core::Fx::WreckMoving(s->state.wrecks, feature);
}

bool WreckPush(int32_t feature, float vx, float vz, float up, float spin) {
	System* s = Live();
	return s != nullptr && Core::Fx::PushWreck(s->state.wrecks, s->config.wreck, feature, PerStep(vx), PerStep(vz),
		PerStep(up), PerStep(spin));
}

void SetWreckPose(int32_t feature, float rx, float ry, float rz) {
	System* s = Live();
	if (s != nullptr) Core::Fx::SetWreckPose(s->state.wrecks, feature, {rx, ry, rz});
}

void ClearWreckPose(int32_t feature) {
	System* s = Live();
	if (s != nullptr) Core::Fx::ClearWreckPose(s->state.wrecks, feature);
}

float WreckDamageScale() {
	const System* s = Live();
	return (s != nullptr) ? s->config.wreck.explosion_damage_scale : 0.0f;
}

void ReportSilo(std::span<const Core::Fx::MissileIn> missiles, std::span<const Core::Fx::InterceptorIn> interceptors,
	std::span<const Core::Fx::RedirectIn> redirects) {
	System* s = Live();
	if (s == nullptr) return;
	s->Run([&](const FxEnv& env) {
		Core::Fx::RelayStrategic(s->state.strategic, s->config.strategic, missiles, interceptors, redirects, env.step,
			env.world, env.out);
	});
}

} // namespace KT1::Fx
