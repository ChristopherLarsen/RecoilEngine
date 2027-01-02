/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: SiloState.h, as spc_silo.lua has it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Defence/DefenceState.h"
#include "Game/KT1/Core/Silo/SiloState.h"
#include "Game/KT1/Core/Silo/MissilePath.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace KT1::Core::Silo {

std::map<int32_t, float> State::PendingWork() const {
	std::map<int32_t, float> pending;
	for (const auto& [tag, ask] : asks)
		if (ask.frames > 0) pending[ask.serial] += 1.0f / ask.frames;
	return pending;
}

float WorkFrames(const SiloUnit& s, float limit, float nominal, float pending) {
	// Several requests can settle together. Reserve their full possible shares
	// and prorate the last step so no work beyond the final slot is billed.
	const float room = (limit - s.store) - s.prog - pending;
	if (!(room > 0) || !(nominal > 0)) return 0;
	return std::max(nominal, 1.0f / room);
}

bool FinishWork(SiloUnit& s, float limit) {
	if (s.prog < 1 || s.store >= limit) return false;
	const float completed = std::min(limit - s.store, std::floor(s.prog));
	s.store += completed;
	s.queued = s.store >= limit && !s.automatic ? 0 : std::max<int32_t>(0, s.queued - static_cast<int32_t>(completed));
	s.prog = s.store >= limit ? 0.0f : s.prog - completed;
	return true;
}

const Def& State::Of(int32_t def) const {
	static const Def& NONE = *new Def();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

// Unit IDs can be reused while an earlier event still holds the ID. Keep the
// old event and its team, but never look up the replacement as its source.
void State::ReuseUnit(int32_t unit) {
	redirectReady.erase(unit);
	for (auto& [id, m] : all) {
		if (m.owner == unit) m.owner = -1;
		if (m.target == unit) m.target = -1;
		if (m.aim && m.aim->unit == unit) m.aim.reset();
		if (m.shot && m.shot->by == unit) m.shot->by = -1;
		for (Shot& s : m.more) if (s.by == unit) s.by = -1;
		m.Leave(unit);
		m.engageable.erase(unit);
	}
	for (auto& [id, i] : allIcpt)
		if (i.by == unit) i.by = -1;
	for (Wave& wave : waves)
		if (wave.owner == unit) wave.owner = -1;
}

void State::ShooterGone(int32_t unit) {
	for (auto& [id, m] : all) m.Leave(unit);
}

void State::LaunchersLost(int32_t frame, const std::function<bool(int32_t)>& stands) {
	for (const int32_t id : missiles) {
		Missile& m = all[id];
		// a split child, a turned or a drawn missile has left its launcher, though its flight is counted from a new step
		if (!m.Alive() || frame > m.launchFrame || m.splitChild || m.redirected || m.Drawn()) continue;
		if (!stands(m.owner)) m.dead = static_cast<int32_t>(Dead::NeverLeft);
	}
}

void State::Purge(int32_t frame) {
	std::erase_if(allIcpt, [frame](const auto& i) { return i.second.result != 0 && i.second.lastFrame < frame; });
	std::erase_if(all, [this, frame](const auto& m) {
		if (m.second.Alive() || m.second.deadFrame >= frame) return false;
		return std::none_of(allIcpt.begin(), allIcpt.end(), [&m](const auto& i) { return i.second.target == m.first; });
	});
}

namespace {

constexpr float TERM_ZIGMU = 1.08f, TERM_FRACTION = 0.26f, TERM_MULT = 0.27f;   // DESIGN (07-018): near the original's, never equal
constexpr float WEAVE_HOLD_S = 0.95f, WEAVE_STEP_S = 0.31f, WEAVE_START_MU = 10.5f, WEAVE_END_MU = 0.52f, WEAVE_END_FREQ = 1.04f;   // DESIGN (07-018)
constexpr float WEAVE_FREQ_PER_AMP = 0.104f;   // DESIGN (07-018): redraws a second per mu of amplitude; the end phase runs at WEAVE_END_FREQ

// 07-018 review 3: the weave oscillator's cycles, integrated over the piecewise frequency, so the phase is continuous
// when the amplitude steps (split decay, terminal shrink). termAgeS is a parent's terminal-phase start in seconds.
float WeaveCycles(float ageS, bool splitChild, float zigMu, float termAgeS) {
	if (!(ageS > 0)) return 0;
	if (splitChild) {
		float cycles = WEAVE_FREQ_PER_AMP * WEAVE_START_MU * std::min(ageS, WEAVE_HOLD_S);
		float rest = ageS - WEAVE_HOLD_S;
		for (int32_t i = 0; i < 9 && rest > 0; ++i) {
			const float seg = std::min(rest, WEAVE_STEP_S);
			cycles += WEAVE_FREQ_PER_AMP * (9.5f - static_cast<float>(i)) * seg;
			rest -= seg;
		}
		if (rest > 0) cycles += WEAVE_END_FREQ * rest;
		return cycles;
	}
	if (zigMu > TERM_ZIGMU && ageS > termAgeS)
		return WEAVE_FREQ_PER_AMP * zigMu * termAgeS + WEAVE_FREQ_PER_AMP * (zigMu * TERM_MULT) * (ageS - termAgeS);
	return WEAVE_FREQ_PER_AMP * zigMu * ageS;
}

} // namespace

float Dist(float ax, float az, float bx, float bz) {
	const float dx = ax - bx, dz = az - bz;
	return std::sqrt(dx * dx + dz * dz);
}

FireAt FireAtStep(float d, float rmin, float rmax, bool mobile, bool loaded, bool canBuild) {
	if (d < rmin - EPS) return mobile ? FireAt::BackOff : FireAt::Fail;
	if (d > rmax + EPS) return mobile ? FireAt::Close : FireAt::Fail;
	if (loaded) return FireAt::Fire;
	return canBuild ? FireAt::Wait : FireAt::Fail;
}

void BackOffPoint(float ux, float uz, float tx, float tz, float rmin, float& x, float& z) {
	float dx = ux - tx, dz = uz - tz;
	const float n = std::sqrt(dx * dx + dz * dz);
	if (n > EPS) { dx /= n; dz /= n; } else { dx = 1; dz = 0; }   // DESIGN: on the target itself, back off along +x
	x = tx + dx * rmin * BACK_OFF_SHARE;
	z = tz + dz * rmin * BACK_OFF_SHARE;
}

int32_t Frames(float seconds, float fps) { return static_cast<int32_t>(std::floor(seconds * fps + 0.5f)); }   // DESIGN: rounds as the Lua

// 07-018, after Damage SplitWeave's hold/steps/end: a split child starts at 10.5 mu, holds, steps down, ends at 0.52 mu
float WeaveAmp(float ageS, float distFrac, bool splitChild, float zigMu) {
	if (splitChild) {
		if (ageS < WEAVE_HOLD_S) return WEAVE_START_MU;
		const int32_t i = static_cast<int32_t>(std::floor((ageS - WEAVE_HOLD_S) / WEAVE_STEP_S));   // the first step applies at the hold's end
		return i >= 0 && i < 9 ? 9.5f - static_cast<float>(i) : WEAVE_END_MU;   // 9.5, 8.5, ..., 1.5 mu, then the end value
	}
	if (zigMu > TERM_ZIGMU && distFrac <= TERM_FRACTION) return zigMu * TERM_MULT;   // at/below the threshold: jitter only, categorical
	return zigMu;
}

void PositionAt(const Missile& m, int32_t f, float zigMu, float fps, float mu, SinFn sine, float& x, float& z) {
	const float span = static_cast<float>(std::max(1, m.hitFrame - m.launchFrame));
	const float t = WayAt(m, f, fps);
	x = m.sx + (m.x - m.sx) * t;
	z = m.sz + (m.z - m.sz) * t;
	// 07-018: the weave, laterally in sim (was draw-only). The phase is derived from launchFrame/def/start, so no new
	// saved state; it vanishes at launch and at the hit, so Velocity (the straight mean) stays endpoints-consistent.
	// The sine is handed in (review 4): synced positions must not call libm directly.
	if (t <= 0.0f || t >= 1.0f || !(fps > 0) || !(mu > 0) || m.Drawn()) return;   // a drawn one flies straight at the flare
	const float ageS = static_cast<float>(f - m.launchFrame) / fps;
	const float ampMu = WeaveAmp(ageS, 1.0f - t, m.splitChild, zigMu);
	const float dx = m.x - m.sx, dz = m.z - m.sz, len = std::sqrt(dx * dx + dz * dz);
	if (!(ampMu > 0) || len <= EPS || sine == nullptr) return;
	constexpr float TWO_PI = 6.2831853f, PI = 3.14159265f;
	const float termAgeS = (1.0f - TERM_FRACTION) * span / fps;   // a parent's terminal phase starts here in seconds
	uint32_t h = std::bit_cast<uint32_t>(m.sx) * 2654435761u;      // DESIGN: the phase seed, deterministic
	h ^= std::bit_cast<uint32_t>(m.sz) * 40503u;
	h ^= static_cast<uint32_t>(m.launchFrame) * 97531u;
	h ^= static_cast<uint32_t>(m.def) * 2654435761u;
	const float phase = static_cast<float>(h % 6283u) / 1000.0f;
	const float lat = ampMu * mu * sine(TWO_PI * WeaveCycles(ageS, m.splitChild, zigMu, termAgeS) + phase) * sine(PI * t);
	x += -dz / len * lat;
	z += dx / len * lat;
}

void Velocity(const Missile& m, float& vx, float& vz) {
	const float n = static_cast<float>(std::max(1, m.hitFrame - m.launchFrame));
	vx = (m.x - m.sx) / n;
	vz = (m.z - m.sz) / n;
}

std::vector<Missile> SplitChildren(const Missile& parent, const Def& def, int32_t frame, float mx, float mz, float speed, float fps, float mu) {
	std::vector<Missile> out;
	if (parent.kind != static_cast<int32_t>(Kind::Tactical) || parent.splitChild || !def.splitDamage) return out;
	constexpr int32_t CHILDREN = 3;   // DESIGN: exactly three (the original's ChildCount)
	const float rest = Dist(mx, mz, parent.x, parent.z) / (mu > 0 ? mu : 1.0f);   // MU still to fly, as at a launch
	int32_t hit = speed > 0 ? frame + Frames(rest / speed, fps) : frame;
	const FlightDef& w = def.flight;
	if (w.Set() && w.splitSpeed && w.splitAccel)   // PARITY:faf splitcomponent.lua: they push on to their own top speed
		hit = frame + static_cast<int32_t>(std::floor(ReachFrames(rest, *w.top, *w.splitAccel, *w.splitSpeed, 1.0f, fps) + 0.5f));   // DESIGN: rounds as the Lua; rest is in map units
	const std::optional<float> height = HeightAt(parent, frame, fps);
	for (int32_t k = 0; k < CHILDREN; ++k) {
		Missile c;
		c.kind = parent.kind;
		c.owner = parent.owner;
		c.team = parent.team;
		c.ally = parent.ally;
		c.def = parent.def;
		c.cap = ShooterCap(def, c.kind, def.prjHealth);
		c.health = def.prjHealth;   // 07-026: a child starts with the def's projectile health, like a launched tactical missile
		c.x = parent.x; c.y = parent.y; c.z = parent.z;   // the parent's target point, as ground
		c.sx = mx; c.sz = mz;
		c.dist = rest;
		c.splitChild = true;
		c.orderFrame = frame;
		c.launchFrame = frame;
		c.hitFrame = hit;
		c.sy = height.value_or(parent.sy);
		if (height) Straight(c, *height, fps);
		out.push_back(c);
	}
	return out;
}

bool RedirectBack(Missile& m, const Def& rd, int32_t f, float turnX, float turnZ, float redirX, float redirZ, float launchX, float launchZ, float speed, float fps, float mu, int32_t least) {
	if (m.redirected || !rd.redirectRange) return false;
	const bool tactical = m.kind == static_cast<int32_t>(Kind::Tactical);
	if (tactical ? !rd.redirectTactical : !rd.redirectStrategic) return false;
	const float unit = mu > 0 ? mu : 1.0f;   // DESIGN: elmos a MU, guarded as SplitChildren guards its mu
	if (Dist(redirX, redirZ, turnX, turnZ) / unit > *rd.redirectRange) return false;
	const std::optional<float> height = HeightAt(m, f, fps);
	m.sx = turnX; m.sz = turnZ;
	m.x = launchX; m.z = launchZ;
	m.launchFrame = f;
	m.target = -1;   // DESIGN: -1 none
	m.redirected = true;
	m.dist = Dist(turnX, turnZ, launchX, launchZ) / unit;
	m.hitFrame = f + std::max(least, speed > 0 ? Frames(m.dist / speed, fps) : 0);
	if (height) {
		m.y = m.sy;   // back to where it was launched from
		Straight(m, *height, fps);
	}
	return true;
}

void DrawToFlares(State& state, std::vector<Defence::FlareAt>& flares, int32_t f, float fps, float mu, SinFn sine, RandomFn random, SidesFn sameSide) {
	for (Defence::FlareAt& flare : flares) {
		for (const int32_t id : state.missiles) {
			Missile& m = state.all[id];
			if (m.kind != static_cast<int32_t>(Kind::Tactical) || !m.Alive() || m.redirected || sameSide(m.ally, flare.ally) || f < m.launchFrame || f >= m.hitFrame) continue;
			const Def& d = state.Of(m.def);
			float x, z;
			PositionAt(m, f, d.zigMu.value_or(0.0f), fps, mu, sine, x, z);
			const std::optional<float> height = HeightAt(m, f, fps);   // none (an old save's): the level distance
			const float dx = x - flare.at[0], dy = height ? *height - flare.at[1] : 0.0f, dz = z - flare.at[2];
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (dist <= Defence::FLARE_CONTACT_RADIUS) {
				m.dead = static_cast<int32_t>(Dead::ShotDown);
				continue;
			}
			if (m.Drawn() || dist > flare.radius || flare.drawn >= Defence::FLARE_MAX_REDIRECTED) continue;
			++flare.drawn;
			const float speed = d.flight.Set() ? *d.flight.top : state.values.tacticalSpeed;
			m.sx = x; m.sz = z;
			m.x = flare.at[0]; m.z = flare.at[2];
			m.launchFrame = f;
			m.target = -1;   // DESIGN: -1 none
			m.dist = dist / (mu > 0 ? mu : 1.0f);
			m.hitFrame = f + std::max(1, speed > 0 ? Frames(m.dist / speed, fps) : 0);
			if (height) {
				m.y = flare.at[1];
				Straight(m, *height, fps);   // DESIGN: straight at where the flare is now; the original turns at 120 degrees a second
			}
			// there before its time: destroyed there
			m.killAt = std::min(m.hitFrame, f + std::max(1, Frames(Defence::FLARE_KILL_BASE_S + Defence::FLARE_KILL_SPREAD_S * random(), fps)));
		}
	}
}

int32_t MissileWeapon(const std::vector<WeaponKind>& weapons, int32_t kind) {
	const bool strategic = kind == static_cast<int32_t>(Kind::Strategic);
	if (!strategic && kind != static_cast<int32_t>(Kind::Tactical)) return -1;   // DESIGN: -1 none
	for (size_t i = 0; i < weapons.size(); ++i)
		if (strategic ? weapons[i].nuclear : weapons[i].groundPoint) return static_cast<int32_t>(i);
	return -1;   // DESIGN: -1 none
}

std::vector<Band> Bands(const Def& d, int32_t start, float fps) {
	std::vector<Band> out;
	for (const bool inner : {true, false}) {
		const Zone& z = inner ? d.inner : d.outer;
		if (!z.r || !(*z.r > 0) || !z.d) continue;
		if (z.spread <= 0) {
			out.push_back({start, inner, true, -1.0f, *z.r});   // DESIGN: -1 the centre too
			continue;
		}
		const float steps = static_cast<float>(z.steps), width = *z.r / steps;
		for (int32_t k = 1; k <= z.steps; ++k) {
			const float n = static_cast<float>(k);
			out.push_back({start + static_cast<int32_t>(std::floor((n - 1) * z.spread / steps * fps + 0.5f)), inner, k == 1,   // DESIGN: rounds as the Lua
				k == 1 ? -1.0f : (n - 1) * width, n * width});   // DESIGN: -1 the centre too
		}
	}
	std::stable_sort(out.begin(), out.end(), [](const Band& a, const Band& b) { return a.at != b.at ? a.at < b.at : a.inner && !b.inner; });
	return out;
}

float ReachFrames(float d, float v, float a, float vmax, float mu, float fps) {
	constexpr float HALF = 0.5f, LEAST = 1e-6f;   // DESIGN: kinematics, and the Lua's least speed
	const float dm = d / mu;
	const float ta = a > 0 ? std::max(0.0f, (vmax - v) / a) : 0.0f;   // seconds to top speed
	const float da = v * ta + HALF * a * ta * ta;
	float t;
	if (dm <= da && a > 0) t = (-v + std::sqrt(v * v + 2 * a * dm)) / a;   // DESIGN: kinematics
	else t = ta + (dm - da) / std::max(vmax, LEAST);
	return t * fps;
}

bool DamageMissile(Missile& m, float damage, Dead how) {
	m.health = m.health - damage;
	if (m.health > 0) { m.shot.reset(); return false; }
	m.dead = static_cast<int32_t>(how);
	return true;
}

bool DamageByMore(Missile& m, size_t which, float damage) {
	const Shot shot = m.more[which];
	const std::optional<Shot> drawn = m.shot;
	m.more.erase(m.more.begin() + static_cast<std::ptrdiff_t>(which));
	const bool dead = DamageMissile(m, damage, Dead::ShotDown);
	m.shot = dead ? std::optional<Shot>(shot) : drawn;
	return dead;
}

int32_t ShooterCap(const Def& def, int32_t kind, float health) {
	if (def.prjCap > 0) return def.prjCap;
	if (kind == static_cast<int32_t>(Kind::Strategic)) return 1;
	return health > 1 ? static_cast<int32_t>(health + 0.5f) : 1;
}

bool Hittable(const Missile& m, int32_t f, int32_t after) {
	if (m.icpt != 0 && (m.shooters.empty() || !m.HasPlace())) return false;   // one is on its way, and no second may join it
	return m.kind == static_cast<int32_t>(Kind::Strategic) && m.Alive() && !m.redirected && f >= m.launchFrame + after;
}

void Lead(const Missile& m, const Icpt& i, int32_t f, float accel, float vmax, float mu, float fps, float zigMu, SinFn sine, float& x, float& z) {
	constexpr int REFINE = 3;   // DESIGN: the meeting time, refined on the predicted point
	// review 2: predict the woven place at the meeting frame itself; carrying today's weave forward by the straight
	// mean velocity would err by weave(now) - weave(future). The meeting frame is clamped to the flight.
	const int32_t lo = std::min(m.launchFrame, m.hitFrame), hi = std::max(m.launchFrame, m.hitFrame);
	const auto atFrame = [&](float t) { return std::clamp(f + static_cast<int32_t>(std::floor(t + 0.5f)), lo, hi); };
	float t = 0, px = 0, pz = 0;
	for (int n = 0; n < REFINE; ++n) {
		PositionAt(m, atFrame(t), zigMu, fps, mu, sine, px, pz);
		t = std::min(ReachFrames(Dist(i.x, i.z, px, pz), i.speed, accel, vmax, mu, fps), std::max(0.0f, static_cast<float>(m.hitFrame - f)));
	}
	PositionAt(m, atFrame(t), zigMu, fps, mu, sine, px, pz);
	x = px;
	z = pz;
}

} // namespace KT1::Core::Silo
