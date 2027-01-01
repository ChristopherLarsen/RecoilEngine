/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core (LUA-FREE S22): see ShieldBook.h. Each function names the cmb_shields.lua part it ports.

#include "Game/KT1/Core/Shields/ShieldBook.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Projectiles/BeamHit.h"

namespace KT1::Core::Shields {

namespace {

// shield-overlap-order, DS-000111: whether the segment prev..at meets the sphere, and where along it (0..1; 0 when prev is
// already in). A fast shot may pass right through between two steps: both ends are outside then
bool Meets(const float (&prev)[3], const float (&at)[3], const float (&c)[3], float r, float& t) {
	t = 0;
	float d[3], m[3];
	for (int i = 0; i < 3; ++i) { d[i] = at[i] - prev[i]; m[i] = prev[i] - c[i]; }
	const float a = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
	const float b = m[0] * d[0] + m[1] * d[1] + m[2] * d[2];
	const float k = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] - r * r;
	if (k < 0) return true;
	const float disc = b * b - a * k;
	if (!(a > 0) || disc < 0) return false;
	t = (-b - std::sqrt(disc)) / a;
	return t >= 0 && t <= 1;
}

float Dist3(const float (&a)[3], const float (&c)[3]) {
	const float dx = a[0] - c[0], dy = a[1] - c[1], dz = a[2] - c[2];
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}
bool Stopper(const ShieldDef& d) { return d.radius > 0 && (d.kind == Kind::Bubble || d.kind == Kind::AntiArtillery); }
bool Enemy(int32_t ally, int32_t unit, ShieldWorld& world) { return ally != NONE && ally != world.AllyTeam(unit); }

struct Entry { Shield* s = nullptr; float t = 2; float p[3] = {0, 0, 0}; };   // DESIGN: t past the segment's end: none met
// shield-overlap-order: of the bubbles that stop this shot and that prev..at enters, the first one the path touches (ties:
// lowest unit id). A bubble the shot was already inside never stops it
Entry FirstMet(ShieldState& state, const Flight& f, const ShotDef& w, const float (&at)[3], ShieldWorld& world) {
	Entry e;
	if (w.beam) return e;   // BeamStop's
	for (Shield& s : state.shields) {
		const ShieldDef& d = state.defs[s.def];
		if (!Stopper(d) || !s.up || f.Inside(s.unit)) continue;
		if (d.kind == Kind::AntiArtillery && !w.artillery) continue;   // a bubble stops area shots too (PORT08-2026-12-11, 032)
		float c[3], t;
		if (!Enemy(f.ally, s.unit, world) || !Centre(state, s, world, c) || !Meets(f.p, at, c, d.radius, t)) continue;
		if (t < e.t) { e.s = &s; e.t = t; }
	}
	if (e.s != nullptr)
		for (int i = 0; i < 3; ++i) e.p[i] = f.p[i] + (at[i] - f.p[i]) * e.t;
	return e;
}

// DS-000094 (CMB-010 R5, R8): a bubble stops an area shot and the blast happens at its surface. The point is set just outside
// the sphere: a blast from outside is taken by the bubble and shelters what stands under it (R4)
constexpr float SURFACE_GAP = 0.1f;   // DESIGN: elmos; more than the rounding error of a map position
void ToSurface(const ShieldState& state, const Shield& s, ShieldWorld& world, float (&p)[3]) {
	float c[3];
	if (!Centre(state, s, world, c)) return;
	const float dist = Dist3(p, c);
	if (!(dist > 0)) return;
	const float k = (state.defs[s.def].radius + SURFACE_GAP) / dist;
	for (int i = 0; i < 3; ++i) p[i] = c[i] + (p[i] - c[i]) * k;
}
// the same for a shot that bursts at p in the step it enters the bubble (or in its first step): Crossing did not see it yet
void BurstPoint(ShieldState& state, const Flight& f, const ShotDef& w, ShieldWorld& world, float (&p)[3]) {
	const Entry e = FirstMet(state, f, w, p, world);
	if (e.s == nullptr || state.defs[e.s->def].kind != Kind::Bubble) return;
	std::copy(e.p, e.p + 3, p);   // DESIGN: x, y, z
	ToSurface(state, *e.s, world, p);
}

} // namespace

// PARITY: lua sim/weapon.lua GetDamageTable adds the unit's DamageMod and DamageRadiusMod to each shot, and shield.lua OnDamage takes
// the shot's own amount: a gun upgrade counts against a shield as against a hull
const ShotDef* ShieldBook::ShotOf(int32_t weapon, int32_t pro, ShotWorld& shotWorld, ShotDef& own) const {
	const ShotDef* w = Shot(weapon);
	float damage, radius, blast;
	if (w == nullptr || pro < 0 || !shotWorld.ShotOwn(pro, damage, radius, blast)) return w;
	own = *w;
	own.damage = damage;
	own.radius = radius;
	own.area = radius > 1;   // DESIGN: as KT1Shields ReadDefs
	own.blast = own.area ? blast : -1;
	return &own;
}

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
		int32_t ally, int32_t attacker, int32_t step, ShieldWorld& world, int32_t weapon, float vsStructure, float vsCommand) {
	Blast& b = blasts[key];
	b = Blast{};
	b.weapon = weapon;
	b.x = p[0]; b.y = p[1]; b.z = p[2];
	b.r = r;
	b.amount = amount;
	b.vsStructure = vsStructure; b.vsCommand = vsCommand;
	b.dtype = dtype;
	b.ally = ally;
	b.attacker = attacker;
	b.step = step;
	if (!nuclear) BlastAbsorb(state, b, step, world);   // PARITY: a nuke bypasses bubble absorption (08-003)
	return b;
}

Blast& ShieldBook::NewRing(ShieldState& state, const BlastKey& key, const float (&p)[3], float inner, float r, float amount,
		const std::string& dtype, int32_t ally, int32_t attacker, int32_t step, ShieldWorld& world) {
	Blast& b = blasts[key];
	b = Blast{};
	b.x = p[0]; b.y = p[1]; b.z = p[2];
	b.r = r;
	b.amount = amount;
	b.dtype = dtype;
	b.ally = ally;
	b.attacker = attacker;
	b.step = step;
	RingAbsorb(state, b, inner, step, world);
	return b;
}

Blast* ShieldBook::ProjectileBlast(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, ShotWorld& shotWorld) {
	const BlastKey key{BlastKey::Projectile, pro, 0, 0};
	const auto found = blasts.find(key);
	if (found != blasts.end()) return &found->second;
	const auto fl = flying.find(pro);
	if (fl == flying.end()) return nullptr;
	ShotDef own;
	const ShotDef* w = ShotOf(fl->second.weapon, pro, shotWorld, own);
	if (w == nullptr || !w->area) return nullptr;
	float p[3];
	if (!shotWorld.ShotPosition(pro, p)) std::copy(fl->second.p, fl->second.p + 3, p);   // DESIGN: x, y, z
	BurstPoint(state, fl->second, *w, world, p);
	return &NewBlast(state, key, p, w->radius, w->Blast(), w->dtype, fl->second.ally, fl->second.attacker, step, world, fl->second.weapon);
}

void ShieldBook::Destroyed(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, ShotWorld& shotWorld) {
	const auto it = flying.find(pro);
	if (it == flying.end()) return;
	if (!it->second.stopped) ProjectileBlast(state, pro, step, world, shotWorld);   // a burst that hit no unit
	flying.erase(pro);
}

void ShieldBook::Exploded(ShieldState& state, int32_t weapon, const float (&p)[3], int32_t owner, int32_t ownerAlly, int32_t pro,
		int32_t step, ShieldWorld& world, ShotWorld* shotWorld) {
	ShotDef own;
	const ShotDef* w = shotWorld != nullptr ? ShotOf(weapon, pro, *shotWorld, own) : Shot(weapon);
	if (w == nullptr || !w->area || state.shields.empty()) return;
	const auto fl = flying.find(pro);
	const BlastKey shotKey{BlastKey::Projectile, pro, 0, 0};
	const auto known = blasts.find(shotKey);
	const Blast* b = known != blasts.end() ? &known->second : nullptr;
	if (b == nullptr || b->step != step) {   // (a projectile id used again)
		const bool has = fl != flying.end();
		const int32_t ally = (has && fl->second.ally != NONE) ? fl->second.ally : ownerAlly;   // Lua: p and p.ally or the owner's
		const BlastKey key = pro >= 0 ? shotKey : BlastKey{BlastKey::Exploded, weapon, owner, step};
		float at[3] = {p[0], p[1], p[2]};
		if (has) BurstPoint(state, fl->second, *w, world, at);
		b = &NewBlast(state, key, at, w->radius, w->Blast(), w->dtype, ally, has ? fl->second.attacker : owner, step, world, weapon);
	}
	byShooter[{weapon, owner}] = *b;
}

void ShieldBook::BurstAt(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, float (&p)[3]) {
	if (pro < 0) return;
	const auto known = blasts.find(BlastKey{BlastKey::Projectile, pro, 0, 0});
	if (known != blasts.end() && known->second.step == step) {
		p[0] = known->second.x; p[1] = known->second.y; p[2] = known->second.z;
		return;
	}
	const auto fl = flying.find(pro);
	const ShotDef* w = fl != flying.end() ? Shot(fl->second.weapon) : nullptr;
	if (w != nullptr) BurstPoint(state, fl->second, *w, world, p);
}

void ShieldBook::FollowUp(ShieldState& state, int32_t weapon, const float (&p)[3], float r, float amount, int32_t owner,
		int32_t ownerAlly, int32_t step, ShieldWorld& world) {
	const ShotDef* w = Shot(weapon);
	if (w == nullptr || !w->area || state.shields.empty() || !(amount > 0)) return;
	const Blast& b = NewBlast(state, BlastKey{BlastKey::Exploded, weapon, owner, step}, p, r, amount, w->dtype, ownerAlly, owner, step, world);
	byShooter[{weapon, owner}] = b;
}

void ShieldBook::Expire(int32_t step) {
	std::erase_if(blasts, [step](const auto& kv) { return kv.second.step < step - Rate::Steps(BLAST_KEEP_S); });
	std::erase_if(byShooter, [step](const auto& kv) { return kv.second.step < step - Rate::Steps(BLAST_KEEP_S); });
}

// projectiles crossing into bubbles (one sphere each, 3D): ascending projectile, then ascending unit
void ShieldBook::Crossing(ShieldState& state, int32_t step, ShieldWorld& world, ShotWorld& shotWorld) {
	struct Stopped { int32_t pro; bool burst; float p[3]; int32_t weapon, attacker; };
	std::vector<Stopped> stopped;
	std::vector<size_t> stoppers;
	for (size_t k = 0; k < state.shields.size(); ++k)
		if (Stopper(state.defs[state.shields[k].def])) stoppers.push_back(k);
	for (auto it = flying.begin(); it != flying.end();) {
		const int32_t pro = it->first;
		Flight& p = it->second;
		++it;
		float at[3];
		if (!shotWorld.ShotPosition(pro, at)) continue;
		const ShotDef* w = Shot(p.weapon);
		const Entry hit = w != nullptr ? FirstMet(state, p, *w, at, world) : Entry{};
		std::copy(at, at + 3, p.p);   // DESIGN: x, y, z
		if (w == nullptr) continue;
		for (const size_t k : stoppers) {
			const Shield& s = state.shields[k];
			float c[3];
			if (Centre(state, s, world, c) && Dist3(at, c) < state.defs[s.def].radius) p.inside[s.unit] = true;
		}
		if (hit.s != nullptr) {
			const bool bubble = state.defs[hit.s->def].kind == Kind::Bubble;
			ShotDef own;
			w = ShotOf(p.weapon, pro, shotWorld, own);
			Stopped out{pro, bubble && w->area, {hit.p[0], hit.p[1], hit.p[2]}, p.weapon, p.attacker};
			float direct = w->OnShield();
			if (out.burst) {   // DS-000094: an area shot's blast, met by every bubble it reaches; each spills (BlastAbsorb)
				ToSurface(state, *hit.s, world, out.p);
				byShooter[{p.weapon, p.attacker}] = NewBlast(state, BlastKey{BlastKey::Projectile, pro, 0, 0}, out.p, w->radius,
					w->Blast(), w->dtype, p.ally, p.attacker, step, world, p.weapon);
				direct = w->shieldDamage;
			} else if (w->area) {
				direct = w->Blast() + w->shieldDamage;
			}
			if (direct > 0) {
				Absorb(state, *hit.s, direct, w->dtype, step, true, p.attacker, world, hit.p, p.weapon);   // R2, R3 (CMB-012 R2); 13-025
				if (bubble) Spill(state, *hit.s, direct, w->dtype, step, p.attacker, world);   // R5
			}
			stopped.push_back(out);
			flying.erase(pro);   // deletion may immediately dispatch Destroyed
		}
	}
	// after the walk: a burst may kill units, and their shields go with them
	for (const Stopped& s : stopped) {
		shotWorld.ShotStruck(s.pro, s.weapon, s.attacker, s.p);
		if (s.burst) shotWorld.BurstShot(s.pro, s.p);
		shotWorld.SplitShot(s.pro, s.p);
		shotWorld.DeleteShot(s.pro);
	}
}

bool ShieldBook::MissileStop(ShieldState& state, const float (&prev)[2], const float (&at)[2], int32_t ally, int32_t attacker,
		float amount, int32_t step, ShieldWorld& world, const float* heights) {
	Shield* hit = nullptr;
	float hitT = 2;
	const float a3[3] = {at[0], heights != nullptr ? heights[1] : 0, at[1]}, p3[3] = {prev[0], heights != nullptr ? heights[0] : 0, prev[1]};
	for (Shield& s : state.shields) {
		const ShieldDef& d = state.defs[s.def];
		if (d.kind != Kind::Bubble || !s.up || !(d.radius > 0) || !Enemy(ally, s.unit, world)) continue;
		float c[3];
		if (!Centre(state, s, world, c)) continue;
		if (heights == nullptr) c[1] = 0;
		float t;
		if (Dist3(p3, c) < d.radius || !Meets(p3, a3, c, d.radius, t)) continue;   // must cross in this step: launched inside never stops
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

namespace {
// where a hit met a worn shield, for the look: the shot's place, or without one (a beam) the shield's edge towards the
// shooter, or the unit's middle. PARITY: lua/shield.lua CreateImpactEffect turns the impact towards the hit
void HitPoint(const ShieldBook::Hit& h, const ShieldDef& def, const float (&mid)[3], ShieldWorld& world, ShotWorld& shotWorld, float (&point)[3]) {
	if (h.projectile >= 0 && shotWorld.ShotPosition(h.projectile, point)) return;
	std::copy(mid, mid + 3, point);   // DESIGN: x, y, z
	float from[3];
	if (h.attacker < 0 || !world.MidPosition(h.attacker, from)) return;
	if (UnitFrame frame; def.hull.Is() && world.Frame(h.unit, frame)) {   // a dome round the hull: on its surface
		MeetHull(def.hull, frame, from, mid, point);
		return;
	}
	const float d[3] = {from[0] - mid[0], from[1] - mid[1], from[2] - mid[2]};
	const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	if (!(l > 0)) return;
	for (int i = 0; i < 3; ++i) point[i] = mid[i] + d[i] / l * std::min(def.radius, l);   // DESIGN: x, y, z
}
} // namespace

float ShieldBook::PreDamaged(ShieldState& state, const Hit& h, float damage, int32_t step, bool& stopped, ShieldWorld& world,
		ShotWorld& shotWorld) {
	stopped = false;
	if (damage <= 0) return damage;
	ShotDef carried;
	const auto shot = flying.find(h.projectile);
	const bool its = shot != flying.end() && shot->second.weapon == h.weapon;   // not a reused id
	const ShotDef* w = its ? ShotOf(h.weapon, h.projectile, shotWorld, carried) : Shot(h.weapon);
	const bool burst = w != nullptr && h.projectile >= 0 && blasts.count(BlastKey{BlastKey::Projectile, h.projectile, 0, 0}) != 0;
	if (w != nullptr && (w->area || burst) && !state.shields.empty()) {   // CMB-010 v6 R8
		const Blast* b = nullptr;
		const auto own = blasts.find(BlastKey{BlastKey::Projectile, h.projectile, 0, 0});
		if (own != blasts.end()) {
			b = &own->second;
		} else if (h.projectile < 0) {   // only callbacks without an id need the shared fallback
			const auto by = byShooter.find({h.weapon, h.attacker});
			if (by != byShooter.end()) b = &by->second;
		}
		if (b != nullptr && b->step < step - Rate::Steps(BLAST_KEEP_S)) b = nullptr;
		if (b == nullptr && h.projectile >= 0 && flying.count(h.projectile) != 0) b = ProjectileBlast(state, h.projectile, step, world, shotWorld);
		if (b != nullptr && !nuclear) damage = Shelter(state, *b, h.unit, damage, world);   // PARITY: a nuke bypasses bubble shelter (08-003)
		if (damage <= 0) { stopped = true; return 0; }
	}
	const std::string dtype = w != nullptr ? w->dtype : ShotDef{}.dtype;
	// DS-000111: a direct shot that lands in the step it enters a bubble (or in its first step) was not seen by Crossing yet:
	// the bubble on its path takes the hit instead of the unit
	const auto fl = (w != nullptr && !w->area && !w->beam && !nuclear && h.projectile >= 0) ? flying.find(h.projectile) : flying.end();
	float at[3];
	if (fl != flying.end() && fl->second.weapon == h.weapon) {
		if (!fl->second.stopped && shotWorld.ShotPosition(h.projectile, at)) {
			const Entry hit = FirstMet(state, fl->second, *w, at, world);
			if (hit.s != nullptr) {
				Absorb(state, *hit.s, w->OnShield(), dtype, step, true, fl->second.attacker, world, hit.p, h.weapon);
				if (state.defs[hit.s->def].kind == Kind::Bubble) Spill(state, *hit.s, w->OnShield(), dtype, step, fl->second.attacker, world);
				fl->second.stopped = true;
			}
		}
		if (fl->second.stopped) { stopped = true; return 0; }
	}
	for (const int32_t v : {h.unit, h.carrier}) {   // CMB-012 R1: the carrier and its cargo
		Shield* s = v != NONE ? state.Find(v) : nullptr;
		const bool blast = nuclear || cargoOpen > 0;
		// PARITY: a nuke reaches the cargo of a shielded transport (PORT08-2026-12-11), and it stays open (V19, Shield::opened)
		if (v != h.unit && (blast || (s != nullptr && std::binary_search(s->opened.begin(), s->opened.end(), h.unit)))) continue;
		if (s != nullptr && s->up && state.defs[s->def].kind == Kind::Transport) {
			if (blast && v == h.unit) {   // the transport itself is struck: what it carries now is left open
				s->opened.clear();
				world.Cargo(v, s->opened);
				std::sort(s->opened.begin(), s->opened.end());
			}
			// shield-transport-health: the original's transport shield is a bubble that takes the hit and can collapse
			Absorb(state, *s, damage + (w != nullptr ? w->shieldDamage : 0), dtype, step, true, h.attacker, world, nullptr, h.weapon);
			stopped = true;
			return 0;
		}
	}
	Shield* s = state.Find(h.unit);
	if (s != nullptr && s->up && (state.defs[s->def].kind == Kind::Personal || state.defs[s->def].kind == Kind::PersonalBubble || state.defs[s->def].kind == Kind::Czar)) {
		float mid[3], point[3];
		const bool has = world.MidPosition(h.unit, mid);
		if (has) HitPoint(h, state.defs[s->def], mid, world, shotWorld, point);
		stopped = true;
		// port 13-025: the shield takes the shield-only amount too; the unit never more than the shot's own damage
		const float extra = w != nullptr ? w->shieldDamage : 0;
		const float through = PersonalHit(state, *s, damage + extra, dtype, step, h.attacker, world, has ? point : nullptr);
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

float ShieldBook::ShelterCalledAt(const ShieldState& state, int32_t handle, const float (&p)[3], float damage, ShieldWorld& world) const {
	if (nuclear) return damage;   // PARITY: as for a unit
	const auto it = blasts.find(BlastKey{BlastKey::Called, handle, 0, 0});
	return it == blasts.end() ? damage : ShelterAt(state, it->second, p, damage, world);
}

} // namespace KT1::Core::Shields
