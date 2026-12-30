/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/ShotFollower: the shot follower's decisions (see ShotFollowerCore.h for what each rule is and where it comes from).

#include "ShotFollowerCore.h"

#include "Game/KT1/Core/Common/Rate.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace KT1::Core::ShotFollower {

namespace {
constexpr int64_t LCG_MOD = 2147483647;      // DESIGN: 2^31 - 1, the Park-Miller modulus (gfx_shots.lua Lcg)
constexpr int64_t LCG_MUL = 16807;           // DESIGN: the minimal standard multiplier (gfx_shots.lua Lcg)
constexpr float DEG_TO_RAD = 0.01745329252f; // DESIGN: pi / 180; the original 0.1 s tick used TurnRate x 0.0017453292
constexpr float ORIENT_EPS = 1e-6f;          // DESIGN: at or under this a vector is taken as zero

float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Scale3(const Vec3& a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Length3(const Vec3& a) { return std::sqrt(Dot3(a, a)); }

// Rodrigues rotation of v about a unit axis by an angle in radians
Vec3 Rotate3(const Vec3& v, const Vec3& axis, float angle)
{
	const float c = std::cos(angle), s = std::sin(angle);
	return Add3(Add3(Scale3(v, c), Scale3(Cross3(axis, v), s)), Scale3(axis, Dot3(axis, v) * (1.0f - c)));
}

// fwd and up unit and perpendicular; a collapsed up is rebuilt from fwd alone (as upright does)
void Orthonormalize(Basis& b)
{
	const float fl = Length3(b.fwd);
	if (!(fl > ORIENT_EPS)) {
		b = Basis{};
		return;
	}
	b.fwd = Scale3(b.fwd, 1.0f / fl);
	const Vec3 up = {b.up.x - b.fwd.x * Dot3(b.up, b.fwd), b.up.y - b.fwd.y * Dot3(b.up, b.fwd),
	                  b.up.z - b.fwd.z * Dot3(b.up, b.fwd)};
	const float ul = Length3(up);
	if (ul > 1e-4f)
		b.up = Scale3(up, 1.0f / ul);
	else
		b.up = MakeBasis(b.fwd).up;
}
}

// ---------------------------------------------------------------- setting, caps, mode

Setting ParseSetting(bool has, float value)
{
	if (!has)
		return DEFAULT_SETTING;
	if (value <= 0)
		return Setting::None;
	if (value < static_cast<float>(Setting::Full))   // DESIGN (owner Q7): 1 short, 2 and up full
		return Setting::Short;
	return Setting::Full;
}

const CapsRow* CapsFor(const ShotFollowerConfig& c, float scale)
{
	if (scale <= 0 || c.capsCount <= 0)
		return nullptr;
	const CapsRow* pick = &c.caps[0];
	for (int32_t i = 0; i < c.capsCount; ++i) {
		if (scale >= c.caps[i].scale)
			pick = &c.caps[i];
	}
	return pick;
}

Mode MakeMode(const ShotFollowerConfig& c, Setting setting, bool limiting, const CapsRow* caps)
{
	Mode m;
	if (caps == nullptr)
		return m;                              // effects off: nothing
	m.pulse = caps->scale >= 1;                // DESIGN: the plasma pulse from the middle row up
	m.flak = caps->scale >= 2;                 // DESIGN: flak's ribbon from the top row up
	if (setting == Setting::None)
		return m;
	m.ribbons = m.keep = m.puffs = true;
	if (setting == Setting::Short) {
		m.missilesOnly = true;
		m.lifeMaxS = c.shortLifeS;
	}
	if (limiting) {                            // the guard stops new ribbons and puffs, not the ribbons already drawing
		m.ribbons = m.puffs = false;
		m.lifeMul = c.guardLifeShare;
	}
	return m;
}

// ---------------------------------------------------------------- per shot

Band BandOf(const ShotFollowerConfig& c, float d2)
{
	if (d2 < c.nearElmos * c.nearElmos)
		return BAND_NEAR;
	if (d2 < c.midElmos * c.midElmos)
		return BAND_MID;
	if (d2 < c.farElmos * c.farElmos)
		return BAND_FAR;
	return BAND_BEYOND;
}

float BodyFade(const ShotFollowerConfig& c, float d2)
{
	const float d = std::sqrt(d2);
	const float start = c.farElmos * (1 - c.fade);
	if (d <= start)
		return 1;
	if (d >= c.farElmos)
		return 0;
	return 1 - (d - start) / (c.farElmos - start);
}

float DepthAlpha(const ShotFollowerConfig& c, float y)
{
	if (y >= 0)
		return 1;
	return std::max(c.depthAlphaMin, 1 + y / c.underFadeElmos);
}

bool Visible(bool enemy, bool inLos, bool fullView) { return fullView || !enemy || inLos; }

bool Collapsed(bool overview, bool ownerIcon) { return overview || ownerIcon; }

bool Eligible(const RibbonTraits& t, Band band, const Mode& mode, bool started)
{
	if (band >= BAND_FAR && !t.layered)
		return false;
	if (t.essential && (mode.ribbons || mode.keep))
		return true;
	const bool highOnly = t.highOnly < 0 ? t.flak : t.highOnly != 0;
	if (highOnly && !mode.flak)
		return false;
	if (mode.missilesOnly && !t.missile)
		return false;
	if (mode.ribbons)
		return true;
	return mode.keep && started;
}

int32_t PointsFor(const CapsRow& caps, Band band)
{
	if (band == BAND_MID)
		return std::max<int32_t>(1, caps.points / 2);   // DESIGN (shots.lua S.Points): mid, half the points
	return caps.points;
}

float LifeUnderMode(float lifeS, const Mode& mode)
{
	float l = lifeS * mode.lifeMul;
	if (mode.lifeMaxS >= 0 && l > mode.lifeMaxS)
		l = mode.lifeMaxS;
	return l;
}

int32_t StrideSteps(float lifeS, int32_t points)
{
	const float lifeSteps = lifeS * Rate::StepsPerSecond();
	const float stride = std::ceil(lifeSteps / std::max<int32_t>(1, points));
	return std::max<int32_t>(1, static_cast<int32_t>(stride));
}

Heavy HeavyFor(const ShotFollowerConfig& c, int32_t shotsInView)
{
	Heavy h;
	h.noExtras = shotsInView > c.heavyExtras;
	h.lifeK = shotsInView > c.heavyLife ? c.heavyLifeK : 1;
	return h;
}

float RibbonLife(const ShotFollowerConfig& c, float lifeS, float flightS, float lengthElmos, float speedElmosPerS)
{
	if (flightS > 0)
		return flightS;
	if (lengthElmos > 0 && speedElmosPerS > c.minSpeedElmosPerS)
		return std::max(c.minLengthLifeS, std::min(lifeS * c.lengthLifeMul, lengthElmos / speedElmosPerS));
	return lifeS;
}

float ExtraLife(const ShotFollowerConfig& c, float lifeS, float flightS, float lengthElmos, float speedElmosPerS)
{
	if (flightS > 0)
		return flightS;
	if (lengthElmos <= 0)
		return lifeS;
	if (speedElmosPerS > c.minSpeedElmosPerS)
		return std::max(c.minLengthLifeS, lengthElmos / speedElmosPerS);
	return lifeS;
}

// ---------------------------------------------------------------- cap plan

PlanResult Plan(PlanShot* shots, int32_t n, const CapsRow* caps, int32_t* order)
{
	PlanResult r;
	int32_t want = 0;
	for (int32_t i = 0; i < n; ++i) {
		shots[i].draw = false;
		if (shots[i].want)
			order[want++] = i;
	}
	if (caps == nullptr) {
		r.capped = want;
		return r;
	}
	if (want > caps->ribbons) {
		std::sort(order, order + want, [shots](int32_t a, int32_t b) {
			const PlanShot& x = shots[a];
			const PlanShot& y = shots[b];
			if (x.priority != y.priority)
				return x.priority < y.priority;
			if (x.d2 != y.d2)
				return x.d2 < y.d2;
			return x.id < y.id;
		});
	}
	r.drawn = std::min(want, caps->ribbons);
	r.capped = want - r.drawn;
	for (int32_t i = 0; i < r.drawn; ++i)
		shots[order[i]].draw = true;
	return r;
}

// ---------------------------------------------------------------- cut-offs
// PARITY: a cut-off of 0 or less never cuts, as the original's emitters and trails

float ViewDepth(float px, float py, float pz, float cx, float cy, float cz, float dx, float dy, float dz, float cutScale)
{
	const float depth = (px - cx) * dx + (py - cy) * dy + (pz - cz) * dz;
	return cutScale > 0 ? depth / cutScale : depth;
}

bool PartIn(float cutoffElmos, bool hasCutoff, float depth, Band band, bool tiers, bool layered)
{
	if (hasCutoff)
		return cutoffElmos <= 0 || depth <= cutoffElmos;
	if (layered)
		return true;
	return !(tiers && band >= BAND_FAR);
}

bool BeamIn(float startDepth, float endDepth, float cutoffElmos)
{
	return cutoffElmos <= 0 || std::min(startDepth, endDepth) <= cutoffElmos;
}

bool CoreOut(float cutoffElmos, bool hasCutoff, float depth) { return hasCutoff && cutoffElmos > 0 && depth > cutoffElmos; }

bool StreamIn(bool layerCutoff, float cutoffElmos, float depth, Band band, bool bodyStream, bool tiers)
{
	// a layered stream answers only to its own cut-off (WVFX-CMD-001 v8 R8; EFFECTS look note 1: the Lua's `a and b or c` drew it
	// past the cut-off in the near and mid bands)
	if (layerCutoff)
		return cutoffElmos <= 0 || depth <= cutoffElmos;
	return band <= BAND_MID || (bodyStream && tiers && band == BAND_FAR);
}

bool ExtraStreamIn(bool layerCutoff, float cutoffElmos, float depth, Band band)
{
	if (layerCutoff)
		return cutoffElmos <= 0 || depth <= cutoffElmos;
	return band <= BAND_MID;
}

// ---------------------------------------------------------------- cadence

int32_t StreamEverySteps(int32_t baseEverySteps, Band band, bool layerCutoff)
{
	const int32_t every = std::max<int32_t>(1, baseEverySteps);
	return (band == BAND_MID && !layerCutoff) ? every * 2 : every;   // DESIGN (gfx_shots.lua): mid, every second puff
}

bool DueAt(int32_t step, int32_t id, int32_t everySteps)
{
	const int32_t every = std::max<int32_t>(1, everySteps);
	const int64_t k = static_cast<int64_t>(step) + id;
	return ((k % every) + every) % every == 0;
}

int32_t EveryFromRate(float perSecond)
{
	if (perSecond <= 0)
		return 1;
	return Rate::Every(static_cast<float>(1) / perSecond);
}

float FirstReachSteps() { return 1.0f / Rate::Speed30(1.0f); }

namespace {
constexpr float WHOLE_STEP = 0.05f;             // DESIGN: a period this near a whole number of steps is that many
constexpr int64_t STEP_PARTS = 1000000;         // DESIGN: a step in whole parts, so that no float drifts over a long game

int64_t FloorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((b - 1 - a) / b); }
} // namespace

StreamPuffs StreamPuffsFor(int32_t step, int32_t id, float everySeconds, Band band, bool layerCutoff)
{
	StreamPuffs out;
	const int32_t thin = StreamEverySteps(1, band, layerCutoff);
	const float period = everySeconds * Rate::StepsPerSecond() * thin;
	const float whole = std::round(period);
	if (everySeconds <= 0 || (whole >= 1 && std::fabs(period - whole) <= WHOLE_STEP)) {
		out.count = DueAt(step, id, StreamEverySteps(Rate::Every(everySeconds), band, layerCutoff)) ? 1 : 0;
		return out;
	}
	const int64_t every = std::max<int64_t>(STEP_PARTS / Rate::StepsPerSecond(), std::llround(period * STEP_PARTS));
	const int64_t now = (static_cast<int64_t>(step) + id) * STEP_PARTS;
	const int64_t last = FloorDiv(now, every);
	out.count = static_cast<int32_t>(last - FloorDiv(now - STEP_PARTS, every));
	out.first = static_cast<float>(now - last * every) / STEP_PARTS;
	out.spacing = static_cast<float>(every) / STEP_PARTS;
	return out;
}

// ---------------------------------------------------------------- puff budget

void PuffBudget::Init(const ShotFollowerConfig& c, int32_t perSecond)
{
	window = std::clamp<int32_t>(Rate::Every(c.puffWindowS), 1, MAX_WINDOW_STEPS);
	assert(Rate::Every(c.puffWindowS) <= MAX_WINDOW_STEPS);
	limit = perSecond;
	total = 0;
	step = -1;
	slots.fill(0);
}

void PuffBudget::NewStep(int32_t s)
{
	if (s == step)
		return;
	const int32_t from = std::max(step + 1, s - window + 1);
	for (int32_t g = from; g <= s; ++g) {
		int32_t& slot = slots[static_cast<size_t>(g % window)];
		total -= slot;
		slot = 0;
	}
	step = s;
}

bool PuffBudget::Admit()
{
	if (total >= limit || step < 0)
		return false;
	++slots[static_cast<size_t>(step % window)];
	++total;
	return true;
}

// ---------------------------------------------------------------- path puffs

PathPuffs PathPuffsFor(const ShotFollowerConfig& c, PathState& s, int32_t step, float perSecond, float speedElmosPerStep,
	float packSpeedElmosPerS, int32_t readEverySteps, bool forwardSweep)
{
	PathPuffs out;
	const int32_t maxGap = std::max(Rate::Every(c.pathPuffMaxGapS), readEverySteps);   // a long absence counts as maxGapS
	const float gap = s.lastStep < 0 ? (forwardSweep ? 1.0f : FirstReachSteps())
		: static_cast<float>(std::clamp<int32_t>(step - s.lastStep, 1, maxGap));
	s.lastStep = step;
	const float speed = speedElmosPerStep * Rate::StepsPerSecond();                  // elmos per second
	const float k = (packSpeedElmosPerS > 0 && speed > packSpeedElmosPerS) ? speed / packSpeedElmosPerS : 1;
	const float acc = s.carry + perSecond * k * gap * Rate::StepSeconds();
	const float whole = std::floor(acc);
	s.carry = acc - whole;
	out.slots = static_cast<int32_t>(whole);
	out.count = std::min<int32_t>(out.slots, c.pathPuffMax);
	out.stepsBack = gap;
	out.lifeK = 1 / k;
	return out;
}

// ---------------------------------------------------------------- seeded jitter

Lcg::Lcg(int64_t seed)
{
	q = ((seed % LCG_MOD) + LCG_MOD) % LCG_MOD;   // Lua's floor modulo: never negative
	if (q == 0)
		q = LCG_MOD - 1;
}

float Lcg::Next()
{
	q = (q * LCG_MUL) % LCG_MOD;
	return static_cast<float>(static_cast<double>(q) / LCG_MOD);   // KT1 lint: allow double the generator's 31-bit state does not fit a float exactly
}

// ---------------------------------------------------------------- orientation

Basis MakeBasis(const Vec3& fwd)
{
	const float len = Length3(fwd);
	if (!(len > ORIENT_EPS))
		return Basis{};                              // a zero vector is the identity
	const Vec3 f = Scale3(fwd, 1.0f / len);
	const float horiz = std::sqrt(f.x * f.x + f.z * f.z);
	Vec3 right{1.0f, 0.0f, 0.0f};                    // vertical fwd: a quarter-turn about X (below)
	if (horiz > ORIENT_EPS)
		right = {f.z / horiz, 0.0f, -f.x / horiz};
	return {f, Cross3(f, right)};                    // fwd.y's sign puts the vertical up on -Z or +Z
}

Vec3 SideOf(const Basis& basis) { return Cross3(basis.fwd, basis.up); }

Vec3 SeedOmega(int32_t projectileId, float rotationalDegS, float rangeDegS)
{
	Lcg random(static_cast<int64_t>(projectileId) * 7919);   // DESIGN: Arc's seed spread (ShotTrackEmit.cpp), no step: once per shot
	const auto gauss = [&random] { return random.Next() + random.Next() + random.Next() - 1.5f; };   // near-Gaussian, -1.5 to 1.5
	Vec3 axis{gauss(), gauss(), gauss()};
	const float speedRad = (rotationalDegS + (random.Next() * 2.0f - 1.0f) * rangeDegS) * DEG_TO_RAD;
	const float len = Length3(axis);
	if (!(len > ORIENT_EPS))
		return {0.0f, 0.0f, speedRad};               // a (near) zero axis: local fwd, the look cannot tell
	return Scale3(axis, speedRad / len);
}

OrientSample SeedOrient(int32_t projectileId, const Vec3& firstVelocity, float rotationalDegS, float rangeDegS)
{
	OrientSample s;
	s.basis = MakeBasis(firstVelocity);
	s.omega = SeedOmega(projectileId, rotationalDegS, rangeDegS);
	s.seeded = true;
	return s;
}

void StepOrient(Basis& basis, Vec3& omega, const Vec3& velocity, const OrientParams& params, float dtS)
{
	if (!(dtS > 0.0f))
		return;
	Orthonormalize(basis);

	// a: velocity align, shortest arc, capped; roll (up) carried by the same rotation
	if (params.velocityAlign && params.turnRateDegS > 0.0f) {
		const float speed = Length3(velocity);
		if (speed > ORIENT_EPS) {
			const Vec3 target = Scale3(velocity, 1.0f / speed);
			const float dot = std::clamp(Dot3(basis.fwd, target), -1.0f, 1.0f);
			const float angle = std::acos(dot);
			const float cap = params.turnRateDegS * DEG_TO_RAD * dtS;
			if (angle > ORIENT_EPS && cap > 0.0f) {
				Vec3 axis = Cross3(basis.fwd, target);
				const float axisLen = Length3(axis);
				axis = axisLen > ORIENT_EPS ? Scale3(axis, 1.0f / axisLen) : Vec3{0.0f, 1.0f, 0.0f};   // opposed: +Y fallback
				const float turn = std::min(angle, cap);
				basis.fwd = Rotate3(basis.fwd, axis, turn);
				basis.up = Rotate3(basis.up, axis, turn);
				Orthonormalize(basis);
			}
		}
	}

	// b: stay upright, rebuilt from the forward alone; roll discarded
	if (params.stayUpright)
		basis = MakeBasis(basis.fwd);

	// c: spin about the reprojected local axis, magnitude preserved and written back
	const float magSq = Dot3(omega, omega);
	if (magSq > 0.0f) {
		const float mag = std::sqrt(magSq);
		if (params.velocityAlign)
			omega = {0.0f, 0.0f, mag};               // local fwd (0,0,1)
		else if (params.stayUpright)
			omega = {0.0f, mag, 0.0f};               // local up (0,1,0)
		const Vec3 right = Cross3(basis.up, basis.fwd);   // local +X
		Vec3 axis = Add3(Add3(Scale3(right, omega.x), Scale3(basis.up, omega.y)), Scale3(basis.fwd, omega.z));
		const float axisLen = Length3(axis);
		if (axisLen > ORIENT_EPS) {
			axis = Scale3(axis, 1.0f / axisLen);
			const float angle = mag * dtS;
			basis.fwd = Rotate3(basis.fwd, axis, angle);
			basis.up = Rotate3(basis.up, axis, angle);
			Orthonormalize(basis);
		}
	}
}

} // namespace KT1::Core::ShotFollower
