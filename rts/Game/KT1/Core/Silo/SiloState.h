/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: missile silos (spc_silo.lua): what the rule keeps and the pure sums on it. Float maths in the Lua's order; the
// trigonometry is handed in (the engine's streflop). No engine include.

#ifndef KT1_CORE_SILO_STATE_H
#define KT1_CORE_SILO_STATE_H

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::Defence { struct FlareAt; }

namespace KT1::Core::Silo {

constexpr uint32_t SAVE_VERSION = 13;   // DESIGN: the save's format (2: the split fields, 07-078; 3: zigMu, 07-018; 4: projectile health, 07-026; 5: the impact's weapon, DS-000217; 6: the missile's own flight; 7: how many shoot at it; 8: drawn by a flare; 9: the spreads of a flight; 10: the spread of its aim point; 11: missiles queued one at a time; 12: a shot's own damage; 13: the tube a missile leaves from)
constexpr uint32_t MIN_SAVE_VERSION = 5;   // DESIGN: the oldest read, the 1226 and 1227 releases'; its missiles, and those its silos launch, fly the straight line
constexpr float EPS = 1e-6f;           // DESIGN: the Lua's slack on ranges and radii

enum class Kind : int32_t { Tactical = 0, Strategic = 1, Interceptor = 2 };
enum class Dead : int32_t { No = 0, Hit = 1, Intercepted = 2, ShotDown = 3, NeverLeft = 4 };   // DESIGN: the codes of the Lua doors

struct Zone {
	std::optional<float> r, d;
	int32_t steps = 1;
	float spread = 0;
	// PARITY: lua/sim/NukeDamage.lua:29-51: with no time it is dealt unit by unit past the bubbles; over time by the engine's area and ring
	// damage, which ask them. Of the original's only XSB2401's missile is slow (XSB2401_unit.bp:201-208)
	bool Slow() const { return spread > 0; }
	template<class A> void Walk(A& a) { a(r, d, steps, spread); }
};
struct Flight {   // an interceptor's own flight values (none: the engine-wide ones)
	std::optional<float> accel, speed, turn;
	bool lead = true;
	template<class A> void Walk(A& a) { a(accel, speed, turn, lead); }
};
// how a launcher's missile flies (MissilePath.h): map units, seconds, degrees; no push or top speed given: the straight line at the
// shared speed. The defaults are the original's own (semiballisticcomponent.lua); a strategic one uses only start, accel and top
struct FlightDef {
	std::optional<float> accel, top;
	float start = 0, angle = 90;              // out of the tube: speed, and degrees above level
	float launchTicks = 2, launchTurn = 6;    // PARITY:faf: steps of the first turn, and its rate
	float heightFactor = 5, minHeight = 2;    // PARITY:faf: the arc's height is distance / factor, this at least
	float boostAngle = 0;                     // PARITY:faf: degrees above level when the climb ends
	// PARITY:faf lua/terranprojectiles.lua:318-331 and the Hadean scripts' ...Range fields: each missile's own, evenly to either side
	float launchTicksRange = 0, launchTurnRange = 0, heightFactorRange = 0, minHeightRange = 0, boostAngleRange = 0;
	std::optional<float> endSpeed, endDistance;
	std::optional<float> splitSpeed, splitAccel;   // the children of a missile shot down
	bool Set() const { return accel && top && *accel > 0 && *top > 0 && heightFactor > 0; }
	template<class A> void Walk(A& a) {
		a(accel, top, start, angle, launchTicks, launchTurn, heightFactor, minHeight, boostAngle, endSpeed, endDistance, splitSpeed, splitAccel);
		a.Since(9, launchTicksRange, launchTurnRange, heightFactorRange, minHeightRange, boostAngleRange);
	}
};
struct Def {
	bool silo = false;
	int32_t kind = 0;
	float max = 1, start = 0;
	bool manual = false, mobile = false, friendly = true;
	bool autoStart = true;   // PARITY: InitialAutoMode; the strategic subs start with auto build off
	float rmin = 0, rmax = 0, damage = 0, radius = 0, work = 1, mass = 0, energy = 0, rate = 0, firePeriod = 0;
	Zone inner, outer;
	std::optional<float> buildTime, charge;
	Flight icpt;
	// a redirector (SPC-011)
	std::optional<float> redirectRange;
	float redirectPeriod = 0, redirectOffset = 0;   // the offset is only a saved game's: SPC-011 v3 has none
	bool redirectTactical = false, redirectStrategic = false;
	// a tactical missile defence weapon (CMB-015)
	std::optional<float> abmRange;
	int32_t abmPeriod = 1;
	float abmSpeed = 0;
	float abmDamage = 0;   // 07-026: that weapon's damage, taken off a missile it hits
	// the launched missile's health (07-026, CMB-015 v1 R4): 0 = none, dies on any hit
	float prjHealth = 0;
	// a tactical missile that splits when intercepted (07-078)
	std::optional<float> splitDamage, splitRadius;
	std::optional<float> zigMu;   // 07-018: the missile's weave in map units; none: no weave
	int32_t weaponDef = -1;   // DS-000217: the weapon its impact is reported as; DESIGN: -1 none, no report
	FlightDef flight;
	std::optional<float> aimSpread;   // PARITY: TrackTargetGroundFuzziness: how far from the middle of its target the missile may aim; none: Values.spread
	int32_t prjCap = 0;   // how many units may shoot at its missile, where the data says so; 0: ShooterCap's rule
	template<class A> void Walk(A& a) {
		a(silo, kind, max, start, manual, mobile, friendly, rmin, rmax, damage, radius, work, mass, energy, rate, firePeriod, inner, outer,
			buildTime, charge, icpt, redirectRange, redirectPeriod, redirectOffset, redirectTactical, redirectStrategic, abmRange, abmPeriod, abmSpeed,
			abmDamage, prjHealth, splitDamage, splitRadius, zigMu, autoStart, weaponDef);
		a.Since(6, flight);   // DESIGN: save version 6
		a.Since(7, prjCap);   // DESIGN: save version 7
		a.Since(10, aimSpread);   // DESIGN: save version 10
	}
};
// CMD-008 v6: a command unit's missile upgrade brings a silo while it is installed. byWeapon: per weapon in the unit's
// order, (switched on, its silo def, -1 none). The last one on wins, so the nuke listed after the tactical missile
// replaces it, as the original's script does (UEL0001_script.lua ProcessEnhancementTacticalNukeMissile).
inline int32_t FittedSilo(const std::vector<std::pair<bool, int32_t>>& byWeapon) {
	int32_t out = -1;
	for (const auto& [on, def] : byWeapon)
		if (on && def >= 0) out = def;
	return out;
}
// Seconds to build one missile. An upgrade silo: the missile's work over the unit's build rate now, nothing else
// (original CAiSiloBuildImpl.cpp:673-678). A building's or ship's silo: its measured time, else R3.
inline float BuildSeconds(const Def& d, float rate, bool upgrade, float timeFactor) {
	if (upgrade) return d.work / rate;
	if (d.buildTime) return *d.buildTime;
	return d.work / rate * (d.kind == static_cast<int32_t>(Kind::Tactical) ? timeFactor : 1.0f);
}
// Both the button and scripted orders use the same capability. In
// particular, an automatic-only store is not a strategic order source.
inline std::optional<Kind> ManualKind(const Def& d) {
	if (!d.silo || !d.manual) return std::nullopt;
	if (d.kind == static_cast<int32_t>(Kind::Tactical)) return Kind::Tactical;
	if (d.kind == static_cast<int32_t>(Kind::Strategic)) return Kind::Strategic;
	return std::nullopt;
}

// the engine-wide values (gamedata/spc_core.lua V.engine)
struct Values {
	float tacticalDelay = 0, strategicDelay = 0, tacticalSpeed = 1, strategicSpeed = 1, timeFactor = 1, spread = 0, margin = 0,
		interceptableAfter = 0, hitRadius = 0, accel = 0, speedMax = 0, turnRate = 0, queuedDelay = 0,
		strategicLift = 0;   // seconds a strategic missile climbs and turns before its cruise speed counts (owner bug nuke speed 2026-12-19)
	template<class A> void Walk(A& a) {
		a(tacticalDelay, strategicDelay, tacticalSpeed, strategicSpeed, timeFactor, spread, margin, interceptableAfter, hitRadius, accel, speedMax, turnRate, queuedDelay, strategicLift);
	}
	float SpreadOf(const Def& d) const { return d.aimSpread.value_or(spread); }
};
struct SiloUnit {
	float store = 0, prog = 0;
	bool automatic = true;
	int32_t def = 0, readyAt = 0, serial = 0;
	int32_t queued = 0;   // missiles asked for one at a time; they are built with auto build off too
	int32_t tube = 0, firedAt = 0;   // the tube its next missile leaves from, and the step of its last launch
	template<class A> void Walk(A& a) {
		a(store, prog, automatic, def, readyAt, serial);
		a.Since(11, queued);   // DESIGN: save version 11
		a.Since(13, tube, firedAt);   // DESIGN: save version 13
	}
};
// the store the silo builds up to now: full with auto build on, else only what was queued
inline float Limit(const SiloUnit& s, float max) { return s.automatic ? max : std::min(max, s.store + static_cast<float>(s.queued)); }
inline bool Building(const SiloUnit& s) { return s.automatic || s.queued > 0; }
// PARITY:faf-re CAiSiloBuildImpl::SiloAddBuild: one more missile, refused when stored and queued ones fill the silo. With auto
// build on, the missile in progress is the queue's first.
inline bool QueueOne(SiloUnit& s, float max) {
	const int32_t have = std::max<int32_t>(s.queued, s.automatic && s.prog > 0 ? 1 : 0);
	if (!(s.store + static_cast<float>(have) < max)) return false;
	s.queued = have + 1;
	return true;
}
// the build order's parameter: none or 1 auto build on, 0 off, BUILD_QUEUE_ONE one missile (the auto switch stays)
constexpr float BUILD_QUEUE_ONE = 2;   // DESIGN: the order's third value
inline void BuildOrder(SiloUnit& s, float max, const std::vector<float>& p) {
	if (!p.empty() && p[0] == BUILD_QUEUE_ONE) QueueOne(s, max);
	else s.automatic = p.empty() || p[0] != 0;
}
// a newly built silo: its starting stock and auto build from its def
inline SiloUnit NewSilo(const Def& d, int32_t def, int32_t serial) {
	SiloUnit s;
	s.store = d.start;
	s.automatic = d.autoStart;
	s.def = def;
	s.serial = serial;
	return s;
}
// PARITY:lua/sim/weapons/DefaultProjectileWeapon.lua:766-769,1143-1164: each launch takes the next tube; a launcher idle for its
// RackReloadTimeout begins again at the first. 30 s on both launchers with two tubes (XSS0302, UES0304)
constexpr float TUBE_RESET_S = 30.0f;   // PARITY: RackReloadTimeout; DESIGN: counted from the launch order
inline int32_t NextTube(SiloUnit& s, int32_t frame, float fps) {
	if (static_cast<float>(frame - s.firedAt) > TUBE_RESET_S * fps) s.tube = 0;
	s.firedAt = frame;
	return s.tube++;
}
// what a shot takes off a missile it reaches. `asked`: what its shooter deals now, 0 without one
constexpr float ShotDamage(float own, float asked) { return own >= 0 ? own : asked; }
constexpr float UNKNOWN_DAMAGE = -1.0f;   // DESIGN: a shot of a save before version 12: its shooter is asked, if it is there
struct Shot {
	int32_t by = 0, ally = 0, frame = 0;
	float sx = 0, sz = 0, x = 0, z = 0, speed = 0;
	float damage = UNKNOWN_DAMAGE;   // taken as it is fired: it still hits for that when the defence is gone
	template<class A> void Walk(A& a) { a(by, ally, frame, sx, sz, x, z, speed); a.Since(12, damage); }
};
struct Aim {
	int32_t unit = 0;
	float rx = 0, rz = 0;
	template<class A> void Walk(A& a) { a(unit, rx, rz); }
};
struct Missile {
	int32_t kind = 0, dead = 0, owner = 0, team = 0, ally = 0, def = 0;
	float x = 0, y = 0, z = 0, sx = 0, sz = 0, dist = 0, gx = 0, gz = 0;
	bool hasG = false, redirected = false, splitChild = false;
	int32_t orderFrame = 0, launchFrame = 0, hitFrame = 0, deadFrame = 0, icpt = 0, icptFrame = 0, target = -1;   // DESIGN: -1 none
	float icptX = 0, icptZ = 0;
	float health = 0;   // 07-026: the health a defence or interceptor hit takes off; 0 = none, dies on any hit
	std::optional<Aim> aim;
	std::optional<Shot> shot;
	std::map<int32_t, int32_t> engageable;   // DESIGN: no longer read or filled (the closest missile is taken); it stays for the save record
	float sy = 0;                            // the height it starts at, elmos
	int32_t cap = 1;                         // the most units that shoot at it at one time
	std::vector<int32_t> shooters;           // the units that do: a defence from taking it as target, an interceptor silo while its shot flies
	std::vector<Shot> more;                  // the shots at it beside `shot`, which is the one drawn
	int32_t killAt = 0;                      // drawn by a flare: the step it is destroyed in the air; 0: not drawn
	int32_t tube = 0;                        // the tube of its launcher it leaves from, counted from 0
	bool waits = false;                      // ordered, still in its tube: it starts from where the tube is when it leaves. An older save's: no
	std::vector<float> way, up;              // MissilePath.h: every tenth of a second from launch, its share of the way and its height; empty: the straight line
	template<class A> void Walk(A& a) {
		a(kind, dead, owner, team, ally, def, x, y, z, sx, sz, dist, gx, gz, hasG, redirected, splitChild, orderFrame, launchFrame, hitFrame, deadFrame, icpt, icptFrame,
			target, icptX, icptZ, health, aim, shot, engageable);
		a.Since(6, sy, way, up);   // DESIGN: save version 6
		a.Since(7, cap, shooters, more);   // DESIGN: save version 7
		a.Since(8, killAt);   // DESIGN: save version 8
		a.Since(13, tube, waits);   // DESIGN: save version 13
	}
	bool ShotAtBy(int32_t unit) const { return std::find(shooters.begin(), shooters.end(), unit) != shooters.end(); }
	bool HasPlace() const { return shooters.size() < static_cast<size_t>(cap); }
	void Leave(int32_t unit) { std::erase(shooters, unit); }
	bool Alive() const { return dead == 0; }
	bool Drawn() const { return killAt > 0; }
};
struct Icpt {
	int32_t by = 0, team = 0, ally = 0, target = 0, launchFrame = 0, lastFrame = 0, result = 0;   // result: 1 hit, 2 missed
	float x = 0, z = 0, sx = 0, sz = 0, hx = 0, hz = 0, speed = 0;
	Flight spec;
	float damage = UNKNOWN_DAMAGE;   // as Shot's
	template<class A> void Walk(A& a) { a(by, team, ally, target, launchFrame, lastFrame, result, x, z, sx, sz, hx, hz, speed, spec); a.Since(12, damage); }
};
struct Band {
	int32_t at = 0;
	bool inner = false, area = false;
	float lo = 0, hi = 0;
	template<class A> void Walk(A& a) { a(at, inner, area, lo, hi); }
};
struct Wave {
	float x = 0, y = 0, z = 0;
	int32_t def = 0, owner = 0, ally = 0;
	std::vector<Band> due;
	template<class A> void Walk(A& a) { a(x, y, z, def, owner, ally, due); }
};
struct Queued {
	int32_t tag = 0, frame = 0;
	template<class A> void Walk(A& a) { a(tag, frame); }
};
struct Ask {   // a build request not yet settled
	int32_t unit = 0, serial = 0;
	float frames = 1;
	template<class A> void Walk(A& a) { a(unit, serial, frames); }
};

struct State {
	std::vector<Def> defs;   // by unit def id
	Values values;
	std::map<int32_t, SiloUnit> silos;
	std::map<int32_t, Queued> queuedAt;
	std::map<int32_t, Missile> all;          // by id, ended ones until the step after
	std::vector<int32_t> missiles;           // in flight, in launch order
	std::map<int32_t, Icpt> allIcpt;
	std::vector<int32_t> interceptors;
	std::vector<Wave> waves;
	std::map<int32_t, int32_t> redirectReady;
	std::map<int32_t, Ask> asks;
	int32_t nextMissile = 1, nextIcpt = 1, nextAsk = 1, nextSerial = 1;
	template<class A> void Walk(A& a) {
		a(defs, values, silos, queuedAt, all, missiles, allIcpt, interceptors, waves, redirectReady, asks, nextMissile, nextIcpt, nextAsk, nextSerial);
	}
	// Unsettled work is reserved against capacity, keyed by the producer's lifetime.
	std::map<int32_t, float> PendingWork() const;
	// keepsWork: the Stop with which another rule clears the orders (a change of depth): only the launches waiting behind them go
	bool Stop(int32_t id, bool keepsWork = false) {
		const auto it = silos.find(id);
		if (it == silos.end()) return false;
		queuedAt.erase(id);
		if (keepsWork) return true;
		it->second.automatic = false;
		it->second.queued = 0;
		it->second.prog = 0;   // PARITY: the original's silo stop turns auto off and drops the missile in progress; stored missiles stay
		return true;
	}
	const Def& Of(int32_t def) const;
	void Purge(int32_t frame);   // forgets what ended before the step before and nothing follows any more
	void ReuseUnit(int32_t unit);
	void ShooterGone(int32_t unit);   // its place on a missile is free again
	// A launcher destroyed before its missile leaves launches nothing, and the missile is lost with it (PARITY:lua/sim/weapons/
	// DefaultProjectileWeapon.lua: the projectile is made at the end of the launch, by the living weapon). Before the step's flight.
	void LaunchersLost(int32_t frame, const std::function<bool(int32_t)>& stands);
};

// Effective cost divisor for this step. Zero when no work remains to request.
float WorkFrames(const SiloUnit& s, float limit, float nominal, float pending);
bool FinishWork(SiloUnit& s, float limit);
float Dist(float ax, float az, float bx, float bz);
// 11-100: one step of a launch order. Ground distance d and the band rmin..rmax in the same unit. Too close: a mobile launcher
// backs off, a fixed one gives up; out of range: a mobile one closes, a fixed one gives up; in the band with no round: the silo
// is set building and the order waits (gives up when the silo holds no rounds at all); otherwise it fires.
enum class FireAt : int32_t { Fire, BackOff, Close, Wait, Fail };
FireAt FireAtStep(float d, float rmin, float rmax, bool mobile, bool loaded, bool canBuild);
// port 06-032 hold fire (PARITY:faf-re EFireState, changelog 3680 fire states on launchers): a launcher on hold fire
// keeps a launch order that is ready to fire, so several strikes can be held and released together. The engine's launch task asks no
// fire state (CUnitFireAtTask.cpp:374); the weapon's script waits (PARITY:lua/sim/weapons/DefaultProjectileWeapon.lua:893-911)
// DS-000038 (parity: CDamage skips allied targets unless the damage is DamageFriendly): a band or blast reaches a
// unit of the firing ally team only when the weapon def's friendly flag is set
inline bool Hits(bool friendly, bool sameAlly) { return friendly || !sameAlly; }
inline bool HoldsLaunch(FireAt step, bool holdFire) { return holdFire && step == FireAt::Fire; }
// where a backing-off launcher heads: from the target away through the launcher, to 1.1 x rmin (PARITY:faf-re CUnitFireAtTask)
void BackOffPoint(float ux, float uz, float tx, float tz, float rmin, float& x, float& z);
constexpr float BACK_OFF_SHARE = 1.1f;   // PARITY:faf-re CUnitFireAtTask (110% of the minimum range)
int32_t Frames(float seconds, float fps);                    // Lua math.floor(s * FPS + 0.5)
// 07-018: the weave's amplitude in map units. distFrac is the share of the flight still to go (1 at launch, 0 at the hit).
// A split child decays from 10.5 by age alone; a parent keeps zigMu, cut to 0.27x in its last 0.26 above 1.08 mu.
float WeaveAmp(float ageS, float distFrac, bool splitChild, float zigMu);
using SinFn = float (*)(float);   // 07-018 review 4: the engine's sine, handed in; synced positions never call libm
void PositionAt(const Missile& m, int32_t f, float zigMu, float fps, float mu, SinFn sine, float& x, float& z);
void Velocity(const Missile& m, float& vx, float& vz);       // elmos a step
// 07-078: the three ground-bound children a tactical missile leaves at (mx, mz) when shot down; empty unless tactical
// with split damage and not itself a split child. Speed in MU a second; mu elmos a MU (1: the points already are MU).
std::vector<Missile> SplitChildren(const Missile& parent, const Def& def, int32_t frame, float mx, float mz, float speed, float fps, float mu = 1.0f);
// 07-003 (SPC-011 v3): send a missile at its turn point back to its launcher's point; false (no change) if already
// redirected, its kind is not allowed, or the turn is outside the redirector's range. Speed in MU a second; mu elmos a MU.
// least: the fewest steps the way back takes (the original's missile first climbs for a second)
bool RedirectBack(Missile& m, const Def& rd, int32_t f, float turnX, float turnZ, float redirX, float redirZ, float launchX, float launchZ, float speed, float fps, float mu, int32_t least = 0);
// SPC-011 v3 R2, case H (PARITY:lua.nx2 lua/sim/weapons/cybran/CDFMissileRedirectWeapon01.lua:132-147): a turned missile is aimed at its
// launcher when the climb ends; with none left then it is destroyed in the air, without its blast
constexpr float REDIRECT_CLIMB_S = 1.0f;
inline bool Orphaned(const Missile& m, int32_t f, int32_t climb, bool launcher) {
	return m.redirected && m.Alive() && !launcher && f == m.launchFrame + climb;
}
// PARITY:lua/defaultantiprojectile.lua:67-123: an enemy flare draws a tactical missile that comes inside its sphere, three at most and each
// missile once: it turns to the flare and is destroyed in the air a moment later. One that touches the flare is destroyed at once, drawn or
// not, the three full or not. A redirected one is no longer its launcher's: left alone. flares: ascending projectile id, their `drawn`
// counted on. random: 0 to 1, asked once for each missile drawn
using RandomFn = float (*)();
using SidesFn = bool (*)(int32_t allyA, int32_t allyB);   // the engine's also asks for alliances
inline bool SameNumber(int32_t a, int32_t b) { return a == b; }
void DrawToFlares(State& state, std::vector<Defence::FlareAt>& flares, int32_t f, float fps, float mu, SinFn sine, RandomFn random,
	SidesFn sameSide = SameNumber);
// DS-000159 (PARITY:faf-re SIM_DoDamageArea): a blast is a sphere at the impact point, the edge inside. dist: the straight-line
// distance from that point to the unit's collision volume (0 inside it); lo and hi in the same unit, lo -1 for the centre too
inline bool InBlast(float dist, float lo, float hi) { return dist > lo + EPS && dist <= hi + EPS; }
// DS-000217: which of a launcher's weapons its silo missile is, so the impact is told as that weapon's: a strategic missile's
// is the first with nuclear damage, a tactical one's the first that aims at a ground point; -1 none (a gun beside it is not)
struct WeaponKind { bool nuclear = false, groundPoint = false; };
int32_t MissileWeapon(const std::vector<WeaponKind>& weapons, int32_t kind);
// PARITY:faf NukeProjectile.lua ForceThread: a strategic missile fells every tree within this, map units
constexpr float NUKE_FELL = 45;
// a missile bursts on the ground, or on the water over it (the water's surface is at 0)
inline float BurstHeight(float ground) { return ground > 0 ? ground : 0; }
std::vector<Band> Bands(const Def& d, int32_t start, float fps);   // CMB-010 v6 R10, in delivery order
// steps an interceptor needs to cover d elmos from speed v (map units a second)
float ReachFrames(float d, float v, float a, float vmax, float mu, float fps);
// SPC-003 v3 R6: a strategic missile a defence may still fire at
bool Hittable(const Missile& m, int32_t f, int32_t after);
// the one a defence takes of those it can reach: the closest on the ground plan, of equals the first offered
struct Closest {
	int32_t id = 0;   // 0: none
	float dist = 0;
	void Offer(int32_t other, float d) { if (id == 0 || d < dist) { id = other; dist = d; } }
};
// 07-026 (CMB-015 v1 R4): a defence or interceptor hit subtracts its damage; the missile is destroyed (dead = how) only when its
// health reaches 0 or below, and the call returns true then. A survivor's defence shot is spent and cleared, so the defence
// engages it again after its period (the caller releases an interceptor's claim on it the same way)
bool DamageMissile(Missile& m, float damage, Dead how);
// the same for one of the shots in `more`: the others fly on. It ends the missile: it becomes the one drawn
bool DamageByMore(Missile& m, size_t which, float damage);
// PARITY: a missile's own number says how many units may shoot at it: a tactical one's is its health, a strategic one's 1, unless
// its data says otherwise
int32_t ShooterCap(const Def& def, int32_t kind, float health);
// the point an interceptor steers at: where the missile will be when reached
void Lead(const Missile& m, const Icpt& i, int32_t f, float accel, float vmax, float mu, float fps, float zigMu, SinFn sine, float& x, float& z);

} // namespace KT1::Core::Silo

#endif
