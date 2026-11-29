/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxDecals: the scorch marks (LUA-FREE D16; the unsynced half of LuaRules/Gadgets/gfx_scorch.lua). The system fills
// the state's tiers (TierOf, by weapon def), the biome's textures and the option's scale.

#include "Game/KT1/Draw/Decals/DecalRequest.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KT1::FxDecals {
namespace {
constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn
constexpr int64_t CELL_ROW = 100003;                // DESIGN (gfx_scorch.lua Key): cells of one column apart

int64_t CellOf(const ScorchConfig& c, float x, float z) {
	return static_cast<int64_t>(std::floor(x / c.cell)) * CELL_ROW + static_cast<int64_t>(std::floor(z / c.cell));
}

auto GridAt(ScorchState& s, int64_t cell) {
	return std::lower_bound(s.grid.begin(), s.grid.end(), cell, [](const CellMark& m, int64_t k) { return m.cell < k; });
}

ScorchMark* MarkOf(ScorchState& s, uint32_t handle) {
	for (ScorchMark& m : s.marks)
		if (m.live && m.handle == handle) return &m;
	return nullptr;
}

void Simple(DecalOutput& out, DecalOp op, MarkKind kind, uint32_t handle, float alpha) {
	DecalRequest r;
	r.op = op;
	r.kind = kind;
	r.handle = handle;
	r.alpha = alpha;
	out.requests.push_back(r);
}

// takes the mark's decal away, with its cell's entry when that still names it; its place stays (gfx_scorch.lua: the
// ring's head passes it later, and until then it counts toward the cap)
void Retire(ScorchState& s, ScorchMark& m, DecalOutput& out) {
	if (!m.live) return;
	m.live = false;
	Simple(out, DecalOp::Remove, MarkKind::Scorch, m.handle, 0.0f);
	const auto at = GridAt(s, m.cell);
	if (at != s.grid.end() && at->cell == m.cell && at->handle == m.handle) s.grid.erase(at);
}

void PassOldest(ScorchState& s) {
	s.marks.erase(s.marks.begin());
	s.stats.alive = static_cast<uint32_t>(s.marks.size());
}

// over the cap: the oldest go
void Trim(ScorchState& s, const ScorchConfig& c, DecalOutput& out) {
	const size_t cap = static_cast<size_t>(std::max(0.0f, std::floor(static_cast<float>(c.cap) * s.scale)));
	while (s.marks.size() > cap) {
		if (s.marks.front().live) ++s.stats.dropped;
		Retire(s, s.marks.front(), out);
		PassOldest(s);
	}
}

struct NewMark {
	float x = 0.0f, z = 0.0f, size = 0.0f;
	MarkKind kind = MarkKind::Scorch;
	bool death = false;
	float alpha = -1.0f, lifeS = 0.0f;     // below 0 and 0: the defaults
};

void Create(ScorchState& s, const ScorchConfig& c, const NewMark& n, float now, DecalOutput& out) {
	if (s.textures.empty()) return;
	const std::string& texture = s.textures[static_cast<size_t>(s.random.Int(0, static_cast<int32_t>(s.textures.size()) - 1))];
	ScorchMark m;
	m.handle = out.nextHandle++;
	m.x = n.x;
	m.z = n.z;
	m.size = n.size;
	m.alpha = m.alpha0 = n.alpha < 0.0f ? c.alpha : n.alpha;
	m.born = now;
	DecalRequest r;
	r.kind = n.kind;
	r.handle = m.handle;
	std::snprintf(r.texture, sizeof(r.texture), "%s", texture.c_str());
	r.x = n.x;
	r.z = n.z;
	r.halfX = r.halfZ = n.size;
	r.rotation = s.random.Unit() * TAU;
	r.alpha = m.alpha;
	out.requests.push_back(r);
	if (n.lifeS > 0.0f)
		m.life = n.lifeS;
	else if (n.death)
		m.life = c.death_life_s + c.death_life_random_s * s.random.Unit();
	else
		m.life = c.life_s * (1.0f - c.life_spread + 2.0f * c.life_spread * s.random.Unit());     // DESIGN: plus or minus
	m.cell = CellOf(c, n.x, n.z);
	s.marks.push_back(m);
	const auto at = GridAt(s, m.cell);
	if (at != s.grid.end() && at->cell == m.cell) at->handle = m.handle;
	else s.grid.insert(at, {m.cell, m.handle});
	++s.stats.created;
	s.stats.alive = static_cast<uint32_t>(s.marks.size());
	Trim(s, c, out);
}

// one of this step's new marks; false: the step has made its share
bool Admit(ScorchState& s, const ScorchConfig& c, int32_t step) {
	if (step != s.step) {
		s.step = step;
		s.made = 0;
	}
	if (s.made >= std::max(1, static_cast<int32_t>(std::floor(c.per_step * s.scale))) * std::max(1, s.span)) return false;
	++s.made;
	return true;
}

float Ground(const MarkWorld& world, float x, float z) {
	return world.groundHeight != nullptr ? world.groundHeight(world.ctx, x, z) : 0.0f;
}

// a look's own mark: its size and life come with it
void OnParity(ScorchState& s, const ScorchConfig& c, const Core::Fx::Scorch& e, int32_t step, float now,
	const MarkWorld& world, DecalOutput& out) {
	if (e.weaponDef >= 0 && e.weaponDef < static_cast<int32_t>(s.parityWeapon.size())) s.parityWeapon[e.weaponDef] = 1;
	if (s.scale <= 0.0f || Ground(world, e.pos.x, e.pos.z) < c.min_ground || !Admit(s, c, step)) return;
	const float size = std::max(c.parity_size_min, std::min(e.size, c.size_max));
	Create(s, c, {e.pos.x, e.pos.z, size, MarkKind::Scorch, false, c.parity_alpha, e.lifeS}, now, out);
}

// a mark near an older one renews it (darker, later expiry) instead of a new one on top
bool Merge(ScorchState& s, const ScorchConfig& c, float x, float z, float now, DecalOutput& out) {
	const int64_t cell = CellOf(c, x, z);
	const auto at = GridAt(s, cell);
	if (at == s.grid.end() || at->cell != cell) return false;
	ScorchMark* old = MarkOf(s, at->handle);
	if (old == nullptr || std::fabs(old->x - x) + std::fabs(old->z - z) >= old->size * c.merge_share) return false;
	old->born = now;
	old->alpha = old->alpha0;
	Simple(out, DecalOp::Alpha, MarkKind::Scorch, old->handle, old->alpha);
	++s.stats.merged;
	return true;
}
} // namespace

ScorchTier TierOf(const ScorchConfig& c, const Core::Fx::WeaponFx& weapon, bool death) {
	const float diameter = weapon.damageAreaOfEffect;
	float size = 0.0f;
	for (const ScorchTierRow& row : c.tiers) {     // largest first: the first whose area or damage is reached
		const bool byArea = row.area_squares > 0.0f && diameter / c.area_unit >= row.area_squares;
		if (byArea || weapon.damage >= row.damage) {
			size = std::max(row.size_min, diameter * c.size_per_area);
			break;
		}
	}
	if (death) size *= c.death_factor;
	return {std::min(size, c.size_max), death};
}

void OnScorch(ScorchState& s, const ScorchConfig& c, const Core::Fx::Scorch& e, bool criteriaDeaths, int32_t step, float now,
	const MarkWorld& world, DecalOutput& out) {
	if (e.source == Core::Fx::ScorchSource::Parity) {
		OnParity(s, c, e, step, now, world, out);
		return;
	}
	const int32_t def = e.weaponDef;
	if (s.scale <= 0.0f || def < 0 || def >= static_cast<int32_t>(s.tiers.size())) return;
	if (def < static_cast<int32_t>(s.parityWeapon.size()) && s.parityWeapon[def] != 0) return;
	const ScorchTier tier = s.tiers[def];
	if (tier.death && criteriaDeaths) return;
	const float x = e.pos.x, z = e.pos.z;
	const float ground = Ground(world, x, z);
	if (ground < c.min_ground) return;                                    // water and shallows
	if (e.pos.y - ground > tier.size * c.air_share + c.air_add) return;   // an air burst
	if (x < c.edge || z < c.edge || x > world.mapSizeX - c.edge || z > world.mapSizeZ - c.edge) return;
	if (Merge(s, c, x, z, now, out) || !Admit(s, c, step)) return;
	NewMark n;
	n.x = x;
	n.z = z;
	n.size = tier.death ? tier.size : tier.size * c.weapon_size;
	n.kind = tier.death ? MarkKind::Death : MarkKind::Weapon;
	n.death = tier.death;
	n.alpha = tier.death ? -1.0f : c.weapon_alpha;
	Create(s, c, n, now, out);
}

bool DeathMark(ScorchState& s, const ScorchConfig& c, float x, float z, float size, float lifeS, float alpha, float now,
	const MarkWorld& world, DecalOutput& out) {
	if (s.scale <= 0.0f || Ground(world, x, z) < c.min_ground) return false;
	Create(s, c, {x, z, size, MarkKind::Death, true, alpha, lifeS}, now, out);
	return true;
}

// once every expire_every_s: the cap (the option may have been lowered), then the oldest marks expire or fade
void ExpireScorch(ScorchState& s, const ScorchConfig& c, float now, DecalOutput& out) {
	if (now < s.nextExpire) return;
	s.nextExpire = now + c.expire_every_s;
	Trim(s, c, out);
	size_t i = 0;
	// by place from the oldest: a renewed mark is born later than its place says
	while (i < s.marks.size() && i <= static_cast<size_t>(std::max(c.scan_max, 0))) {
		ScorchMark& m = s.marks[i];
		const float age = now - m.born;
		if (!m.live || age >= m.life) {
			Retire(s, m, out);
			if (i == 0) PassOldest(s);
			else ++i;
			continue;
		}
		if (m.life - age < c.fade_s) {
			const float alpha = m.alpha0 * (m.life - age) / c.fade_s;
			if (std::fabs(alpha - m.alpha) > c.alpha_step) {
				m.alpha = alpha;
				Simple(out, DecalOp::Alpha, MarkKind::Scorch, m.handle, alpha);
			}
		}
		++i;
	}
}

void ClearScorch(ScorchState& s, DecalOutput& out) {
	for (const ScorchMark& m : s.marks)
		if (m.live) Simple(out, DecalOp::Remove, MarkKind::Scorch, m.handle, 0.0f);
	s.marks.clear();
	s.grid.clear();
	s.stats.alive = 0;
}

} // namespace KT1::FxDecals
