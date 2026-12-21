/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core (LUA-FREE S22): see ShieldBook.h. Each function names the cmb_shields.lua part it ports.

#include "Game/KT1/Core/Shields/ShieldBook.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Projectiles/BeamHit.h"

namespace KT1::Core::Shields {

namespace {

// shield-overlap-order: where along prev..at (0..1) the segment first meets the sphere; 0 when prev is already in
float EntryT(const float (&prev)[3], const float (&at)[3], const float (&c)[3], float r) {
	float d[3], m[3];
	for (int i = 0; i < 3; ++i) { d[i] = at[i] - prev[i]; m[i] = prev[i] - c[i]; }
	const float a = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
	const float b = m[0] * d[0] + m[1] * d[1] + m[2] * d[2];
	const float k = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] - r * r;
	if (k <= 0 || !(a > 0)) return 0;
	const float disc = b * b - a * k;
	if (disc < 0) return 1;
	const float t = (-b - std::sqrt(disc)) / a;
	return t < 0 ? 0 : t > 1 ? 1 : t;
}

float Dist3(const float (&a)[3], const float (&c)[3]) {
	const float dx = a[0] - c[0], dy = a[1] - c[1], dz = a[2] - c[2];
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}
bool Stopper(const ShieldDef& d) { return d.radius > 0 && (d.kind == Kind::Bubble || d.kind == Kind::AntiArtillery); }
bool Enemy(int32_t ally, int32_t unit, ShieldWorld& world) { return ally != NONE && ally != world.AllyTeam(unit); }

} // namespace

void ShieldBook::Created(const ShieldState& state, int32_t pro, int32_t owner, int32_t ally, int32_t weapon, ShieldWorld& world,
		ShotWorld& shotWorld) {
	// A recycled id starts a different event, even within the same frame.
	blasts.erase(BlastKey{BlastKey::Projectile, pro, 0, 0});
	flying.erase(pro);
	if (state.shields.empty()) return;
	Flight f;
	if (!shotWorld.ShotPosition(pro, f.p)) return;
	f.weapon = weapon;
	f.ally = ally;
	f.attacker = owner;
	for (const Shield& s : state.shields) {
		const ShieldDef& d = state.defs[s.def];
		if (!(d.radius > 0)) continue;
		float c[3];
		f.inside[s.unit] = Centre(state, s, world, c) && Dist3(f.p, c) < d.radius;   // fired from inside: never crosses in
	}
	flying[pro] = std::move(f);
}

// NewBlast, then BlastAbsorb, as each of its callers
Blast& ShieldBook::NewBlast(ShieldState& state, const BlastKey& key, const float (&p)[3], float r, float amount, const std::string& dtype,
		int32_t ally, int32_t attacker, int32_t step, ShieldWorld& world, float vsStructure) {
	Blast& b = blasts[key];
	b = Blast{};
	b.x = p[0]; b.y = p[1]; b.z = p[2];
	b.r = r;
	b.amount = amount;
	b.vsStructure = vsStructure;
	b.dtype = dtype;
	b.ally = ally;
	b.attacker = attacker;
	b.step = step;
	if (!nuclear) BlastAbsorb(state, b, step, world);   // PARITY: a nuke bypasses bubble absorption (08-003)
	return b;
}

Blast* ShieldBook::ProjectileBlast(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, ShotWorld& shotWorld) {
	const BlastKey key{BlastKey::Projectile, pro, 0, 0};
	const auto found = blasts.find(key);
	if (found != blasts.end()) return &found->second;
	const auto fl = flying.find(pro);
	if (fl == flying.end()) return nullptr;
	const ShotDef* w = Shot(fl->second.weapon);
	if (w == nullptr || !w->area) return nullptr;
	float p[3];
	if (!shotWorld.ShotPosition(pro, p)) std::copy(fl->second.p, fl->second.p + 3, p);   // DESIGN: x, y, z
	return &NewBlast(state, key, p, w->radius, w->Blast(), w->dtype, fl->second.ally, fl->second.attacker, step, world);
}

void ShieldBook::Destroyed(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, ShotWorld& shotWorld) {
	const auto it = flying.find(pro);
	if (it == flying.end()) return;
	if (!it->second.stopped) ProjectileBlast(state, pro, step, world, shotWorld);   // a burst that hit no unit
	flying.erase(pro);
}

void ShieldBook::Exploded(ShieldState& state, int32_t weapon, const float (&p)[3], int32_t owner, int32_t ownerAlly, int32_t pro,
		int32_t step, ShieldWorld& world) {
	const ShotDef* w = Shot(weapon);
	if (w == nullptr || !w->area || state.shields.empty()) return;
	const auto fl = flying.find(pro);
	const BlastKey shotKey{BlastKey::Projectile, pro, 0, 0};
	const auto known = blasts.find(shotKey);
	const Blast* b = known != blasts.end() ? &known->second : nullptr;
	if (b == nullptr || b->step != step) {   // (a projectile id used again)
		const bool has = fl != flying.end();
		const int32_t ally = (has && fl->second.ally != NONE) ? fl->second.ally : ownerAlly;   // Lua: p and p.ally or the owner's
		const BlastKey key = pro >= 0 ? shotKey : BlastKey{BlastKey::Exploded, weapon, owner, step};
		b = &NewBlast(state, key, p, w->radius, w->Blast(), w->dtype, ally, has ? fl->second.attacker : owner, step, world);
	}
	byShooter[{weapon, owner}] = *b;
}

void ShieldBook::FollowUp(ShieldState& state, int32_t weapon, const float (&p)[3], float r, float amount, int32_t owner,
		int32_t ownerAlly, int32_t step, ShieldWorld& world) {
	const ShotDef* w = Shot(weapon);
	if (w == nullptr || !w->area || state.shields.empty() || !(amount > 0)) return;
	const Blast& b = NewBlast(state, BlastKey{BlastKey::Exploded, weapon, owner, step}, p, r, amount, w->dtype, ownerAlly, owner, step, world);
	byShooter[{weapon, owner}] = b;
}

void ShieldBook::Expire(int32_t step) {
	std::erase_if(blasts, [step](const auto& kv) { return kv.second.step < step - BLAST_KEEP; });
	std::erase_if(byShooter, [step](const auto& kv) { return kv.second.step < step - BLAST_KEEP; });
}

// projectiles crossing into bubbles (one sphere each, 3D): ascending projectile, then ascending unit
void ShieldBook::Crossing(ShieldState& state, int32_t step, ShieldWorld& world, ShotWorld& shotWorld) {
	std::vector<size_t> stoppers;
	for (size_t k = 0; k < state.shields.size(); ++k)
		if (Stopper(state.defs[state.shields[k].def])) stoppers.push_back(k);
	for (auto it = flying.begin(); it != flying.end();) {
		const int32_t pro = it->first;
		Flight& p = it->second;
		++it;
		float at[3], prev[3];
		if (!shotWorld.ShotPosition(pro, at)) continue;
		std::copy(p.p, p.p + 3, prev);
		std::copy(at, at + 3, p.p);   // DESIGN: x, y, z
		const ShotDef* w = Shot(p.weapon);
		if (w == nullptr) continue;
		// shield-overlap-order: of the bubbles entered this step, the first one the path touches (ties: lowest unit id)
		Shield* hit = nullptr;
		float hitT = 2;
		for (const size_t k : stoppers) {
			Shield& s = state.shields[k];
			const ShieldDef& d = state.defs[s.def];
			float c[3];
			const bool inNow = Centre(state, s, world, c) && Dist3(at, c) < d.radius;
			const bool stops = (d.kind == Kind::AntiArtillery && w->artillery) || d.kind == Kind::Bubble;   // area shots too (PORT08-2026-12-11, 032)
			if (inNow && !p.Inside(s.unit) && s.up && Enemy(p.ally, s.unit, world) && stops) {
				const float t = EntryT(prev, at, c, d.radius);
				if (t < hitT) { hit = &s; hitT = t; }
			}
			if (inNow) p.inside[s.unit] = true;
		}
		if (hit != nullptr) {
			const float amount = (w->area ? w->Blast() : w->damage) + w->shieldDamage;
			Absorb(state, *hit, amount, w->dtype, step, true, p.attacker, world, at, p.weapon);   // R2, R3 (CMB-012 R2); 13-025
			if (state.defs[hit->def].kind == Kind::Bubble) Spill(state, *hit, amount, w->dtype, step, p.attacker, world);   // R5
			p.stopped = true;  // deletion may immediately dispatch Destroyed
			shotWorld.DeleteShot(pro);
			flying.erase(pro);
		}
	}
}

bool ShieldBook::MissileStop(ShieldState& state, const float (&prev)[2], const float (&at)[2], int32_t ally, int32_t attacker,
		float amount, int32_t step, ShieldWorld& world) {
	Shield* hit = nullptr;
	float hitT = 2;
	const float a3[3] = {at[0], 0, at[1]}, p3[3] = {prev[0], 0, prev[1]};
	for (Shield& s : state.shields) {
		const ShieldDef& d = state.defs[s.def];
		if (d.kind != Kind::Bubble || !s.up || !(d.radius > 0) || !Enemy(ally, s.unit, world)) continue;
		float c[3];
		if (!Centre(state, s, world, c)) continue;
		c[1] = 0;
		if (!(Dist3(a3, c) < d.radius) || Dist3(p3, c) < d.radius) continue;   // must cross in this step: launched inside never stops
		const float t = EntryT(p3, a3, c, d.radius);
		if (t < hitT) { hit = &s; hitT = t; }
	}
	if (hit == nullptr) return false;
	const std::string dtype = ShotDef{}.dtype;
	Absorb(state, *hit, amount, dtype, step, true, attacker, world, nullptr, NONE);
	Spill(state, *hit, amount, dtype, step, attacker, world);
	return true;
}

// CMB-009 v4 R9: a beam stops at the surface of the nearest up bubble it enters; the shield takes the pulse
bool ShieldBook::BeamStop(ShieldState& state, int32_t weaponDefId, const ShotDef& shot, int32_t attacker, bool collideFriendly,
		const float (&from)[3], const float (&dir)[3], float len, int32_t step, ShieldWorld& world, BeamHit& out) {
	if (attacker == NONE) return false;
	BeamHit best;
	bool found = false;
	for (const Shield& s : state.shields) {   // ascending unit: a tie keeps the lowest id
		const ShieldDef& d = state.defs[s.def];
		if (!s.up || d.kind != Kind::Bubble || !(d.radius > 0)) continue;
		if (!collideFriendly && world.TeamsAllied(attacker, s.unit)) continue;
		float c[3];
		if (!Centre(state, s, world, c)) continue;
		if (Dist3(from, c) < d.radius) continue;   // the muzzle stands inside: this bubble is skipped (R9)
		const float dist = KT1::Core::Projectiles::SegmentSphereDist(KT1::Core::Projectiles::V3{from[0], from[1], from[2]},
			KT1::Core::Projectiles::V3{dir[0], dir[1], dir[2]}, len, KT1::Core::Projectiles::V3{c[0], c[1], c[2]}, d.radius);
		if (!(dist > 0 && dist < len)) continue;
		if (found && !(dist < best.dist)) continue;
		best.unit = s.unit;
		best.dist = dist;
		found = true;
	}
	if (!found) return false;
	const float dl = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	for (int i = 0; i < 3; ++i) best.point[i] = from[i] + dir[i] / dl * best.dist;
	Shields::Hit(state, best.unit, shot.OnShield(), shot.dtype, true, attacker, step, world, best.point, weaponDefId);
	out = best;
	return true;
}

float ShieldBook::PreDamaged(ShieldState& state, const Hit& h, float damage, int32_t step, bool& stopped, ShieldWorld& world,
		ShotWorld& shotWorld) {
	stopped = false;
	if (damage <= 0) return damage;
	const ShotDef* w = Shot(h.weapon);
	if (w != nullptr && w->area && !state.shields.empty()) {   // CMB-010 v6 R8
		const Blast* b = nullptr;
		const auto own = blasts.find(BlastKey{BlastKey::Projectile, h.projectile, 0, 0});
		if (own != blasts.end()) {
			b = &own->second;
		} else if (h.projectile < 0) {   // only callbacks without an id need the shared fallback
			const auto by = byShooter.find({h.weapon, h.attacker});
			if (by != byShooter.end()) b = &by->second;
		}
		if (b != nullptr && b->step < step - BLAST_KEEP) b = nullptr;
		if (b == nullptr && h.projectile >= 0 && flying.count(h.projectile) != 0) b = ProjectileBlast(state, h.projectile, step, world, shotWorld);
		if (b != nullptr && !nuclear) damage = Shelter(state, *b, h.unit, damage, world);   // PARITY: a nuke bypasses bubble shelter (08-003)
		if (damage <= 0) { stopped = true; return 0; }
	}
	const std::string dtype = w != nullptr ? w->dtype : ShotDef{}.dtype;
	for (const int32_t v : {h.unit, h.carrier}) {   // CMB-012 R1: the carrier and its cargo
		Shield* s = v != NONE ? state.Find(v) : nullptr;
		if (nuclear && v != h.unit) continue;   // PARITY: a nuke reaches the cargo of a shielded transport (PORT08-2026-12-11)
		if (s != nullptr && s->up && state.defs[s->def].kind == Kind::Transport) {
			// shield-transport-health: the original's transport shield is a bubble that takes the hit and can collapse
			Absorb(state, *s, damage + (w != nullptr ? w->shieldDamage : 0), dtype, step, true, h.attacker, world, nullptr, h.weapon);
			stopped = true;
			return 0;
		}
	}
	Shield* s = state.Find(h.unit);
	if (s != nullptr && s->up && (state.defs[s->def].kind == Kind::Personal || state.defs[s->def].kind == Kind::PersonalBubble || state.defs[s->def].kind == Kind::Czar)) {
		float mid[3];
		const bool has = world.MidPosition(h.unit, mid);
		stopped = true;
		// port 13-025: the shield takes the shield-only amount too; the unit never more than the shot's own damage
		const float extra = w != nullptr ? w->shieldDamage : 0;
		const float through = PersonalHit(state, *s, damage + extra, dtype, step, h.attacker, world, has ? mid : nullptr);
		return std::min(damage, through);
	}
	if (dtype == "FAF_AntiShield") { stopped = true; return 0; }   // CMB-011: the hull ignores it without an up personal shield
	return damage;
}

float ShieldBook::ShelterCalled(const ShieldState& state, int32_t handle, int32_t unit, float damage, ShieldWorld& world) const {
	if (nuclear) return damage;   // PARITY: a nuke bypasses bubble shelter (08-003)
	const auto it = blasts.find(BlastKey{BlastKey::Called, handle, 0, 0});
	return it == blasts.end() ? damage : Shelter(state, it->second, unit, damage, world);
}

} // namespace KT1::Core::Shields
