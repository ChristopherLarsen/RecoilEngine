/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxDecals: the scorch marks (LUA-FREE D16; the unsynced half of LuaRules/Gadgets/gfx_scorch.lua). The system fills
// the state's tiers (TierOf, by weapon def), the biome's textures and the option's scale.

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/Decals/DecalRequest.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KT1::FxDecals {
namespace {
constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn
constexpr float FOR_GOOD = 1.0e9f;                  // DESIGN: seconds, a life no game reaches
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

// the place at `first` closes: the oldest of the marks that go (at keeps), or of those that stay (0)
void PassOldest(ScorchState& s, uint32_t first) {
	s.marks.erase(s.marks.begin() + first);
	if (first < s.keeps) --s.keeps;
	if (s.scan > first) --s.scan;
	s.stats.alive = static_cast<uint32_t>(s.marks.size());
}

// over the cap: the oldest go. A mark that stays for good neither takes a place of the others nor holds up their passing
void Trim(ScorchState& s, const ScorchConfig& c, DecalOutput& out) {
	const size_t cap = static_cast<size_t>(std::max(0.0f, std::floor(static_cast<float>(c.cap) * s.scale)));
	const auto drop = [&](uint32_t first) {
		if (s.marks[first].live) ++s.stats.dropped;
		Retire(s, s.marks[first], out);
		PassOldest(s, first);
	};
	while (s.keeps > cap) drop(0);
	while (s.marks.size() - s.keeps > cap) drop(s.keeps);
}

struct NewMark {
	float x = 0.0f, z = 0.0f, size = 0.0f;
	MarkKind kind = MarkKind::Scorch;
	bool death = false;
	float alpha = -1.0f, lifeS = 0.0f;     // below 0 and 0: the defaults; a life below 0: for good
	float cutoff = -1.0f;                  // elmos of camera zoom; below 0: NamedCut of its size
	Core::Fx::SeenMask seen = 0;
};

Core::Fx::SeenMask ObserverBit(int observer) {
	return observer >= 0 && observer < Core::Fx::SEEN_ALLY_TEAMS ? (1u << observer) : 0u;
}

// PLACEHOLDER (RND-006 R3): a named scorch (a death blast's, a look's own) gives its own cut-off in its data; ours carry none, so
// the [impact_scorch] cut-off formula stands in with a = the mark's half size in map units and one draw u
float NamedCut(ScorchState& s, const ScorchConfig& c, float sizeElmos) {
	const float a = sizeElmos * 0.5f / c.elmos_per_mu;     // DESIGN: half the diameter, a radius
	return (c.impact_cut_base + c.impact_cut_a * a * (1.0f + s.random.Unit())) * c.elmos_per_mu;
}

// PARITY:SCORCH-DEATH-CUT: a unit's death scorch has its own cut-off, 300 + 300 x a draw map units
float DeathCut(ScorchState& s, const ScorchConfig& c) {
	return (c.death_cut_base + c.death_cut_rand * s.random.Unit()) * c.elmos_per_mu;
}

void Create(ScorchState& s, const ScorchConfig& c, const NewMark& n, float now, DecalOutput& out, float hiddenSeconds) {
	const bool crater = n.kind == MarkKind::Crater && !s.craters.empty(), stays = n.lifeS < 0.0f;
	const std::vector<std::string>& textures = crater ? s.craters : s.textures;
	if (textures.empty()) return;
	const std::string& texture = textures[static_cast<size_t>(s.random.Int(0, static_cast<int32_t>(textures.size()) - 1))];
	ScorchMark m;
	m.x = n.x;
	m.z = n.z;
	m.seen = n.seen | ObserverBit(s.observer);
	m.size = n.size;
	m.alpha = m.alpha0 = n.alpha < 0.0f ? c.alpha : n.alpha;
	m.born = now - hiddenSeconds;
	if (stays)
		m.life = FOR_GOOD;
	else if (n.lifeS > 0.0f)
		m.life = n.lifeS;
	else if (n.death)
		m.life = c.death_life_s + c.death_life_random_s * s.random.Unit();
	else
		m.life = c.life_s * (1.0f - c.life_spread + 2.0f * c.life_spread * s.random.Unit());     // DESIGN: plus or minus
	if (hiddenSeconds >= m.life) return;
	m.handle = out.nextHandle++;
	if (hiddenSeconds > 0.0f && m.life - hiddenSeconds < c.fade_s)
		m.alpha = m.alpha0 * (m.life - hiddenSeconds) / c.fade_s;
	m.cutoff = n.cutoff >= 0.0f ? n.cutoff : NamedCut(s, c, n.size * 2.0f);     // DESIGN: n.size is the half side
	DecalRequest r;
	r.kind = n.kind;
	r.handle = m.handle;
	std::snprintf(r.texture, sizeof(r.texture), "%s", texture.c_str());
	r.x = n.x;
	r.z = n.z;
	r.halfX = r.halfZ = n.size;
	r.rotation = s.random.Unit() * TAU;
	r.alpha = m.alpha;
	r.cutoff = m.cutoff;
	r.lifeS = stays ? 0.0f : m.life - hiddenSeconds;     // 0: until removed
	r.normalMap = crater ? 1 : 0;
	out.requests.push_back(r);
	m.cell = CellOf(c, n.x, n.z);
	if (stays) {
		if (s.scan > s.keeps) ++s.scan;
		s.marks.insert(s.marks.begin() + s.keeps++, m);
	} else {
		s.marks.push_back(m);
	}
	if (n.kind != MarkKind::Crater && !stays) {     // neither a crater nor a mark that stays is a scorch for a later death to renew
		const auto at = GridAt(s, m.cell);
		if (at != s.grid.end() && at->cell == m.cell) at->handle = m.handle;
		else s.grid.insert(at, {m.cell, m.handle});
	}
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
	if (s.made >= std::max(1, static_cast<int32_t>(std::floor(Core::Rate::Budget30(c.per_step) * s.scale))) * std::max(1, s.span)) return false;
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
	NewMark n{e.pos.x, e.pos.z, size, MarkKind::Scorch, false, c.parity_alpha, e.lifeS};
	n.cutoff = e.cutoff > 0.0f ? e.cutoff : -1.0f;
	n.seen = e.seen;
	Create(s, c, n, now, out, world.hiddenSeconds);
}

// a death script's crater, of the size, life and cut-off that come with it.
// PARITY: effects/Entities/SCUDeath01/SCUDeath01_script.lua EffectThread lays it with no look at water, height or other marks;
// a commander's blast its burn and its crater the same (effects/Entities/UEFNukeEffectController01/UEFNukeEffectController01_script.lua:50-52)
void OnScript(ScorchState& s, const ScorchConfig& c, const Core::Fx::Scorch& e, float now, const MarkWorld& world, DecalOutput& out) {
	if (s.scale <= 0.0f || !(e.size > 0.0f)) return;
	const MarkKind kind = e.source == Core::Fx::ScorchSource::ScriptScorch ? MarkKind::Scorch : MarkKind::Crater;
	NewMark n{e.pos.x, e.pos.z, e.size * 0.5f, kind, false, c.parity_alpha, e.lifeS};     // DESIGN: the engine's half side
	n.cutoff = e.cutoff > 0.0f ? e.cutoff : -1.0f;
	n.seen = e.seen;
	Create(s, c, n, now, out, world.hiddenSeconds);
}

// a mark near an older one renews it (darker, later expiry) instead of a new one on top
bool Merge(ScorchState& s, const ScorchConfig& c, float x, float z, float now, DecalOutput& out) {
	const int64_t cell = CellOf(c, x, z);
	const auto at = GridAt(s, cell);
	if (at == s.grid.end() || at->cell != cell) return false;
	ScorchMark* old = MarkOf(s, at->handle);
	if (old == nullptr || old->concealed || now - old->born >= old->life
		|| std::fabs(old->x - x) + std::fabs(old->z - z) >= old->size * c.merge_share) return false;
	old->born = now;
	old->alpha = old->alpha0;
	Simple(out, DecalOp::Alpha, MarkKind::Scorch, old->handle, old->alpha);
	out.requests.back().lifeS = old->life;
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
	// the engine's damageAreaOfEffect is the damage radius in elmos (half the weapon's areaOfEffect): map units for RND-006 R3
	return {std::min(size, c.size_max), death, weapon.damage, weapon.damageAreaOfEffect / c.elmos_per_mu};
}

// RND-006 R3 (case RND-006-E): the generic scorch of a weapon impact. Units: the original states damage_radius, the mark's size
// and its cut-off in its own map units (the zoom unit of RND-006 R1; 1 map unit = 8 elmos), so the radius is taken as the
// weapon's damage radius in elmos / 8 and the size and cut-off come out in map units, x 8 for the engine. The size is the
// mark's full side (the original's decal size is its whole width), so the engine's half side is size x 8 / 2.
namespace {
void OnImpact(ScorchState& s, const ScorchConfig& c, const ScorchTier& tier, const Core::Fx::Scorch& e, int32_t step, float now,
	DecalOutput& out, float hiddenSeconds) {
	const float x = e.pos.x, z = e.pos.z;
	if (!(tier.radiusMu > 0.0f)) return;                                         // made_when: a damage radius
	// made_when: a one-in-ten draw, or far enough from the last position any impact made effects at
	// PARITY:SCORCH-GATE: the original sets the squared distance against the plain radius, not the radius squared
	const bool drawn = s.random.Unit() < c.impact_draw;
	const float dx = (x - s.lastX) / c.elmos_per_mu, dz = (z - s.lastZ) / c.elmos_per_mu;
	if (!drawn && s.hasLast && dx * dx + dz * dz <= tier.radiusMu) return;
	if (!Admit(s, c, step)) return;
	const float a = std::min(1.0f, tier.damage / c.impact_damage_full) * tier.radiusMu;
	const float u = s.random.Unit();
	NewMark n;
	n.x = x;
	n.z = z;
	n.size = a * (c.impact_size_base + c.impact_size_u * u) * c.elmos_per_mu * 0.5f;     // DESIGN: the engine's half side
	n.kind = MarkKind::Weapon;
	n.seen = e.seen;
	n.alpha = c.weapon_alpha;
	n.cutoff = (c.impact_cut_base + c.impact_cut_a * a * (1.0f + u)) * c.elmos_per_mu;
	n.lifeS = c.impact_life_base + c.impact_life_a * a * (1.0f + u);
	if (!(n.size > 0.0f) || hiddenSeconds >= n.lifeS) return;
	s.lastX = x;
	s.lastZ = z;
	s.hasLast = true;
	Create(s, c, n, now, out, hiddenSeconds);
}
} // namespace

void OnScorch(ScorchState& s, const ScorchConfig& c, const Core::Fx::Scorch& e, bool criteriaDeaths, int32_t step, float now,
	const MarkWorld& world, DecalOutput& out) {
	if (e.source == Core::Fx::ScorchSource::Parity) {
		OnParity(s, c, e, step, now, world, out);
		return;
	}
	if (e.source == Core::Fx::ScorchSource::Script || e.source == Core::Fx::ScorchSource::ScriptScorch) {
		OnScript(s, c, e, now, world, out);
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
	// an air burst; a hit on a unit standing on land (a structure) still marks, as the original does
	if (!e.onGroundUnit && e.pos.y - ground > tier.size * c.air_share + c.air_add) return;
	if (x < c.edge || z < c.edge || x > world.mapSizeX - c.edge || z > world.mapSizeZ - c.edge) return;
	if (!tier.death) {     // RND-006 R3: the generic scorch; no merge, made_when decides
		OnImpact(s, c, tier, e, step, now, out, world.hiddenSeconds);
		return;
	}
	if ((world.hiddenSeconds == 0.0f && Merge(s, c, x, z, now, out)) || !Admit(s, c, step)) return;
	NewMark n;
	n.x = x;
	n.z = z;
	n.size = tier.death ? tier.size : tier.size * c.weapon_size;
	n.kind = tier.death ? MarkKind::Death : MarkKind::Weapon;
	n.death = tier.death;
	n.seen = e.seen;
	n.alpha = tier.death ? -1.0f : c.weapon_alpha;
	if (tier.death) n.cutoff = DeathCut(s, c);
	Create(s, c, n, now, out, world.hiddenSeconds);
}

bool DeathMark(ScorchState& s, const ScorchConfig& c, float x, float z, float size, float lifeS, float alpha, float now,
	const MarkWorld& world, DecalOutput& out) {
	if (s.scale <= 0.0f) return false;
	Create(s, c, {x, z, size, MarkKind::Death, true, alpha, lifeS, DeathCut(s, c)}, now, out, world.hiddenSeconds);
	return true;
}

void FocusScorch(ScorchState& s, int observer, bool (*seen)(float, float), DecalOutput& out) {
	const bool changed = s.observer != observer;
	if (!changed && !s.concealed) return;
	if (changed) s.hasLast = false;   // a different observer's last impact cannot suppress this observer's marks
	s.observer = observer;
	s.concealed = false;
	for (ScorchMark& m : s.marks) {
		if (!m.live || (!changed && !m.concealed)) continue;
		const bool show = Core::Fx::Sees(m.seen, observer, observer == -1) || (seen != nullptr && seen(m.x, m.z));
		if (show) m.seen |= ObserverBit(observer);
		else s.concealed = true;
		if (m.concealed == !show) continue;
		m.concealed = !show;
		Simple(out, DecalOp::Alpha, MarkKind::Scorch, m.handle, show ? m.alpha : 0.0f);
	}
}

// Rotate the bounded scan. A short-lived or late-revealed mark can expire before a long-lived predecessor.
void ExpireScorch(ScorchState& s, const ScorchConfig& c, float now, DecalOutput& out) {
	if (now < s.nextExpire) return;
	s.nextExpire = now + c.expire_every_s;
	Trim(s, c, out);
	const size_t count = std::min(s.marks.size(), static_cast<size_t>(std::max(c.scan_max, 1)));
	for (size_t i = 0; i < count; ++i) {
		if (s.scan >= s.marks.size()) s.scan = 0;
		ScorchMark& m = s.marks[s.scan++];
		const float age = now - m.born;
		if (!m.live || age >= m.life) {
			Retire(s, m, out);
			continue;
		}
		if (m.life - age < c.fade_s) {
			const float alpha = m.alpha0 * (m.life - age) / c.fade_s;
			if (std::fabs(alpha - m.alpha) > c.alpha_step) {
				m.alpha = alpha;
				if (!m.concealed) Simple(out, DecalOp::Alpha, MarkKind::Scorch, m.handle, alpha);
			}
		}
	}
	while (s.marks.size() > s.keeps && !s.marks[s.keeps].live) PassOldest(s, s.keeps);
}

void ClearScorch(ScorchState& s, DecalOutput& out) {
	for (const ScorchMark& m : s.marks)
		if (m.live) Simple(out, DecalOp::Remove, MarkKind::Scorch, m.handle, 0.0f);
	s.marks.clear();
	s.keeps = 0;
	s.scan = 0;
	s.concealed = false;
	s.grid.clear();
	s.stats.alive = 0;
}

} // namespace KT1::FxDecals
