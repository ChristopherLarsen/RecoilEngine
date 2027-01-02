/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: ShieldsWorld.h. LUA-FREE S22.

#include "ShieldsWorld.h"
#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "System/float3.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Damage/CombatEvents.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Sim/Misc/TeamHandler.h"
#include "Game/KT1/Rules/Common/Sides.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SupComSimSwitch.h"

namespace KT1::ShieldsSide {

constexpr int32_t NONE = Core::Shields::NONE;

// shd_absorb: the pairs "([%w_]+):([%d%.]+)" in the string's order
std::vector<std::pair<std::string, float>> ParseAbsorb(const std::string& text) {
	std::vector<std::pair<std::string, float>> out;
	const auto word = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_'; };
	const auto digit = [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0 || ch == '.'; };
	size_t i = 0;
	while (i < text.size()) {
		if (!word(text[i])) { ++i; continue; }
		size_t j = i;
		while (j < text.size() && word(text[j])) ++j;
		if (j < text.size() && text[j] == ':' && j + 1 < text.size() && digit(text[j + 1])) {
			size_t k = j + 1;
			while (k < text.size() && digit(text[k])) ++k;
			out.emplace_back(text.substr(i, j - i), static_cast<float>(std::strtod(text.substr(j + 1, k - j - 1).c_str(), nullptr)));   // KT1 lint: allow double Lua's tonumber
			i = k;
		} else {
			i = j;
		}
	}
	return out;
}

void Show(const Core::Shields::Note& n, const Core::Shields::ShieldDef& d) {
	using K = Core::Shields::NoteKind;
	using Core::Shields::Kind;
	namespace Fx = Core::Fx;
	if (n.kind == K::MsgHit) {
		DisplayEvents::Send(Fx::ShieldHit{n.unit, n.weapon, {n.p[0], n.p[1], n.p[2]}, n.amount});   // DESIGN: x, y, z
		Cues::ShieldHit(n.unit, float3(n.p[0], n.p[1], n.p[2]));   // DESIGN: x, y, z
	} else if (n.kind == K::Spill) {
		if (d.command) DisplayEvents::Send(Core::Damage::CommanderSpill{n.unit});
	} else if (n.kind == K::MsgState || n.kind == K::MsgGone) {
		Fx::ShieldState e;
		e.unit = n.unit;
		e.up = n.kind == K::MsgGone ? static_cast<int8_t>(NONE) : (n.direct ? 1 : 0);
		e.fraction = n.amount;
		e.kind = d.kind == Kind::Bubble ? Fx::ShieldKind::Bubble : d.kind == Kind::Personal ? Fx::ShieldKind::Personal : d.kind == Kind::Czar ? Fx::ShieldKind::Czar
			: d.kind == Kind::PersonalBubble ? Fx::ShieldKind::PersonalBubble
			: d.kind == Kind::AntiArtillery ? Fx::ShieldKind::AntiArtillery : Fx::ShieldKind::Transport;
		e.radius = d.radius;
		e.height = d.height;
		e.patchLife = d.patchLife;
		if (d.hull.Is()) {
			e.hullHalf = {d.hull.half[0], d.hull.half[1], d.hull.half[2]};           // DESIGN: across, up, ahead
			e.hullCentre = {d.hull.centre[0], d.hull.centre[1], d.hull.centre[2]};   // DESIGN: across, up, ahead
		}
		DisplayEvents::Send(e);
		Cues::ShieldState(n.unit, e.up, d.height);
	}
}

bool EngineWorld::Position(int32_t unit, float (&pos)[3]) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	pos[0] = u->pos.x; pos[1] = u->pos.y; pos[2] = u->pos.z;
	return true;
}
void EngineWorld::Cargo(int32_t unit, std::vector<int32_t>& out) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return;
	for (const auto& t : u->transportedUnits) out.push_back(t.unit->id);
}
bool EngineWorld::MidPosition(int32_t unit, float (&pos)[3]) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	pos[0] = u->midPos.x; pos[1] = u->midPos.y; pos[2] = u->midPos.z;
	return true;
}
bool EngineWorld::Frame(int32_t unit, Core::Shields::UnitFrame& frame) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	const float3 at[4] = {u->pos, -u->rightdir, u->updir, u->frontdir};   // the model's axes: CSolidObject::ComposeMatrix
	for (int i = 0; i < 3; ++i) {
		frame.pos[i] = at[0][i];
		for (int j = 0; j < 3; ++j) frame.axis[j][i] = at[1 + j][i];
	}
	return true;
}
int32_t EngineWorld::AllyTeam(int32_t unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u == nullptr ? NONE : u->allyteam;
}
bool EngineWorld::SameSide(int32_t ally, int32_t unit) { return Sides::Same(ally, AllyTeam(unit)); }
bool EngineWorld::TeamsAllied(int32_t a, int32_t b) {
	const CUnit* ua = unitHandler.GetUnit(a);
	const CUnit* ub = unitHandler.GetUnit(b);
	return ua != nullptr && ub != nullptr && teamHandler.AlliedTeams(ub->team, ua->team);   // Spring.AreTeamsAllied(a, b) asks it of (b, a)
}
float EngineWorld::ArmourMult(const std::string& name, const std::string& dtype) {
	auto c = armour.find(name);
	if (c == armour.end()) c = armour.find("unassigned");
	if (c == armour.end()) return 1.0f;
	const auto m = c->second.find(dtype);
	return m == c->second.end() ? 1.0f : m->second;   // CMB-007 R3
}
bool EngineWorld::ShotPosition(int32_t projectile, float (&p)[3]) {
	const CProjectile* pro = projectileHandler.GetProjectileBySyncedID(projectile);
	if (pro == nullptr) return false;
	p[0] = pro->pos.x; p[1] = pro->pos.y; p[2] = pro->pos.z;
	return true;
}
void EngineWorld::DeleteShot(int32_t projectile) {
	CProjectile* pro = projectileHandler.GetProjectileBySyncedID(projectile);
	if (pro == nullptr) return;
	if (pro->weapon) static_cast<const CWeaponProjectile*>(pro)->TellStopped();   // pr-combat-03
	pro->quietDelete = true;   // DS-000014: the shot's own land/unit impact is not drawn (FAF FxImpactShield)
	pro->Delete();
}
// the shot keeps the damage its weapon had when it was fired (CWeaponProjectile::damages), upgrades and buffs in it
bool EngineWorld::ShotOwn(int32_t projectile, float& damage, float& radius, float& blast) {
	static const SupComSimSwitch::Switch on{"SupComShieldUpgradeDamage", true};   // 0: a shield loses the weapon def's damage
	if (!on) return false;
	const CProjectile* pro = projectileHandler.GetProjectileBySyncedID(projectile);
	if (pro == nullptr || !pro->weapon) return false;
	const auto* shot = static_cast<const CWeaponProjectile*>(pro);
	const WeaponDef* def = shot->GetWeaponDef();
	if (def == nullptr || shot->damages == nullptr) return false;
	damage = shot->damages->Get(0);
	radius = shot->damages->damageAreaOfEffect;
	if (damage == def->damages.Get(0) && radius == def->damages.damageAreaOfEffect) return false;
	blast = KT1::Damage::FirstHitAmount(def->id, damage);
	return true;
}
void EngineWorld::ShotStruck(int32_t projectile, int32_t weapon, int32_t attacker, const float (&p)[3]) {
	const CProjectile* pro = projectileHandler.GetProjectileBySyncedID(projectile);
	Fx::ShieldStruck(weapon, attacker, float3(p[0], p[1], p[2]), pro != nullptr ? float3(pro->speed) : float3());   // DESIGN: x, y, z
}
// DS-000094: the area damage CWeaponProjectile::Explode would deal, at p; the units under the bubble are sheltered by the
// shield rule's UnitPreDamaged, which knows this shot's blast. No Explosion call-in: the blast is in the book already
void EngineWorld::BurstShot(int32_t projectile, const float (&p)[3]) {
	const CProjectile* pro = projectileHandler.GetProjectileBySyncedID(projectile);
	if (pro == nullptr || !pro->weapon) return;
	const auto* shot = static_cast<const CWeaponProjectile*>(pro);
	const WeaponDef* def = shot->GetWeaponDef();
	if (def == nullptr || def->impactOnly) return;
	const float3 pos(p[0], p[1], p[2]);   // DESIGN: x, y, z
	const DamageArray damages = shot->damages->GetDynamicDamages(shot->GetStartPos(), pos);
	float3 dir = shot->speed;
	const CExplosionParams params = {
		.pos                  = pos,
		.dir                  = dir.SafeNormalize(),
		.damages              = damages,
		.weaponDef            = def,
		.owner                = shot->owner(),
		.hitObject            = ExplosionHitObject(),
		.craterAreaOfEffect   = shot->damages->craterAreaOfEffect,
		.damageAreaOfEffect   = shot->damages->damageAreaOfEffect,
		.edgeEffectiveness    = shot->damages->edgeEffectiveness,
		.explosionSpeed       = shot->damages->explosionSpeed,
		.gfxMod               = 1.0f,
		.maxGroundDeformation = 0.0f,
		.impactOnly           = false,
		.ignoreOwner          = def->noExplode || def->noSelfDamage,
		.damageGround         = false,
		.projectileID         = static_cast<uint32_t>(projectile)
	};
	helper->DamageObjectsInExplosionRadius(params, std::max(1.0f, params.damageAreaOfEffect), def->id);
}
void EngineWorld::SplitShot(int32_t projectile, const float (&p)[3]) { KT1::Damage::ShotStopped(projectile, p); }

} // namespace KT1::ShieldsSide
