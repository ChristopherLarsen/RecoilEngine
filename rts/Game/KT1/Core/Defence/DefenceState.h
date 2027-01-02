/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core (LUA-FREE S22): missile and torpedo defence (REQ CMB-015 v1, CMB-025 v1), ported from cmb_defence.lua.
// Torpedo defence launches real interceptors (projectiles that fly and hit). Missile defence does what its weapon's flight
// says: an interceptor (straight or homing), a flare that lures, or a redirect; with no flight the shot hits at once.
// No engine include. C-PRJ-1: the nearest missile is chosen over ascending projectile id (the Lua: hash order on a tie).

#ifndef KT1_CORE_DEFENCE_DEFENCESTATE_H
#define KT1_CORE_DEFENCE_DEFENCESTATE_H

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace KT1::Core::Defence {

constexpr int32_t NONE = -1;
enum class MissileKind : uint8_t { Rocket, Torpedo };

constexpr float FLARE_CONTACT_RADIUS = 8.4f;    // DESIGN: elmos, near the flare projectile body's 1 map unit
constexpr int32_t FLARE_MAX_REDIRECTED = 3;     // the original cap, exact
constexpr float FLARE_KILL_BASE_S = 1.05f;      // DESIGN: near the original 1.0-1.5 s delayed kill
constexpr float FLARE_KILL_SPREAD_S = 0.5f;
constexpr float REDIRECT_RETURN_S = 1.0f;       // PARITY:projectiles missile redirect: it climbs this long, then goes for its launcher
constexpr int32_t LURE_LOST = -2;               // Missile::lure: its charge is gone, the torpedo looks for a new target
constexpr float LOST_LIFE_S = 0.5f;             // PARITY:projectiles OnLostTarget: a tracking interceptor's life once its target is gone
constexpr float ELMOS_PER_MU = 8.0f;            // DESIGN: the map scale, for the homing hit's slack
constexpr float HOMING_TICKS_PER_S = 10.0f;     // PARITY:engine: the hit test's target travel is one tenth of a second's
constexpr float UNDER_SURFACE = 0.1f;           // DESIGN: how far below the water plane a charge that rises is held, elmos

struct DefenceWeapon {             // per weapon def that defends
	float range = 0;               // elmos
	int32_t period = 1;            // steps: max(1, floor(fire period x rate + 0.5))
	float damage = 0;
	bool roster = false;           // targets "incoming rocket": it shoots at a silo's missiles too (Rules/Silo asks for its guns)
	MissileKind kind = MissileKind::Rocket;
	int32_t scan = 1;              // steps between two looks for a target
	int32_t shots = 1;             // interceptors leaving in one firing, all at the one target; one reload for them all
	float minRange = 0;            // elmos: no missile nearer than this is shot at
	bool seabedOnly = false;       // it fires only while its unit stands below the water
	// a real interceptor; speeds in elmos a step, accelerations in elmos a step a step
	bool launches = false;         // false: the shot hits at once
	bool redirects = false;        // no harm: the missile becomes the defence's own and flies back at its launcher
	bool straight = false;         // it flies on as it was launched, with or without its target
	bool flare = false;            // it goes for no missile: it lures (FlareWeapon), slows and falls
	float accel = 0;               // tracks: what its speed gains until it is `speed`, 0: at once; a flare: its slowing (below 0)
	bool tracks = false;           // it steers at its target; false: a charge, which sinks and lures
	float turnCos = 1;             // tracks: the cosine and sine of its turn a step (at most half a circle). Rules works them
	float turnSin = 0;             // ... out with the engine's trig: the C library's differs between machines
	float speed = 0;               // tracks: its speed
	float maxSpeed = 0;            // a charge: its speed cap; 0: none
	float lostAccel = 0;           // tracks: what its speed changes once its target is gone (below 0 slows); 0: nothing
	float lostFall = 0;            // tracks: once its target is gone it falls this much faster a step and keeps its life; 0: it does not
	float accelY = 0;              // a charge or a flare: its fall (below 0) or rise
	int32_t accelDelay = 0;        // a charge: steps before accelY acts
	float waterSpeed = 0;          // a charge that enters the water from above: its cap from then on; 0: the entry changes nothing
	float waterSink = 0;           // ... and its speed straight down at the entry
	// the original's DisableWhileReloading: off after a shot, taking no other missile, until this many steps before it is ready; -1: never
	// off. It keeps the missile it has, and its place there (PARITY:engine UnitWeapon.cpp:790-815 clears a flag only, 3717-3738)
	int32_t releaseLead = -1;
	// the original's TargetResetWhenReady: so many steps after a shot it lets go of its missile; -1: it does not
	int32_t releaseAfter = -1;
};

struct FlareWeapon {                 // per weapon def that spawns a lure flare
	float radii[3] = {108, 148, 188};   // elmos; only radii[2] (the outer) is checked. DESIGN: near the original's
	float damage = 205;
};

struct ChargeWeapon {                // per weapon def that spawns a decoy charge
	float radius = 9.5f;             // elmos; DESIGN: near the original 9 (UEF)
	int32_t deflect = 3;             // torpedoes it can deflect; the original cap, exact
};

struct Missile {
	int32_t projectile = NONE; int32_t ally = NONE; float health = 0; MissileKind kind = MissileKind::Rocket;
	bool redirected = false; int32_t killAt = NONE; int32_t launcher = NONE;   // a flare's delayed kill, by its launcher unit
	int32_t lure = NONE;             // the charge or flare projectile it steers at; LURE_LOST: that charge is gone
	int32_t returnTo = NONE;         // redirected by a defence: the unit that launched it; NONE: that one is gone
	int32_t returnAt = NONE;         // ... and the step it turns back at; NONE: not pending
	int32_t cap = 1;                 // the most units that shoot at it at one time (ShooterCap)
	int32_t shooters = 0;            // how many do; Step counts them afresh from the guns' targets: not saved
};
struct Flare { int32_t projectile = NONE; int32_t ally = NONE; int32_t launcher = NONE; int32_t weaponDef = NONE; int32_t redirected = 0; };
struct Charge { int32_t projectile = NONE; int32_t ally = NONE; int32_t launcher = NONE; int32_t weaponDef = NONE; int32_t deflected = 0; };
struct Interceptor {               // in flight; it can hit its own target only
	int32_t projectile = NONE; int32_t ally = NONE; int32_t launcher = NONE; int32_t weaponDef = NONE;
	int32_t target = NONE;         // the missile it was launched at; NONE: that one is gone
	int32_t age = 0;               // steps flown
	bool wet = false;              // it is, or was, under water
	bool entered = false;          // it came into the water from above
	bool lost = false;             // the loss of its target is dealt with
	float last[3] = {0, 0, 0};     // where it was a step ago
};
// PARITY:engine: a gun keeps the missile it took, and its unit's place on it, until that one is gone or out of reach, while it reloads too
struct Gun { int32_t weapon = 0; int32_t weaponDef = NONE; int32_t ready = 0; int32_t target = NONE; };   // weapon number from 1
struct Defender { int32_t unit = NONE; std::vector<Gun> guns; };                    // guns ascending weapon number

// PARITY: a missile's own number says how many units may shoot at it; the data gives a rocket and a torpedo as many as its health
inline int32_t ShooterCap(float health) { return health > 1 ? static_cast<int32_t>(health + 0.5f) : 1; }

// a flare in flight as a silo's missiles meet it (Core/Silo DrawToFlares): they are no projectiles, and count to the same three
struct FlareAt { int32_t projectile = NONE; int32_t ally = NONE; float at[3] = {0, 0, 0}; float radius = 0; int32_t drawn = 0; };

struct DefenceState {
	std::vector<DefenceWeapon> weapons;   // by weapon def id
	std::vector<bool> defends;            // by weapon def id
	std::vector<FlareWeapon> flareWeapons;   // by weapon def id
	std::vector<bool> isFlare;            // by weapon def id
	std::vector<ChargeWeapon> chargeWeapons;   // by weapon def id
	std::vector<bool> isCharge;           // by weapon def id
	std::vector<Missile> missiles;        // ascending projectile id
	std::vector<Flare> flares;            // ascending projectile id
	std::vector<Charge> charges;          // ascending projectile id
	std::vector<Interceptor> interceptors;   // ascending projectile id
	std::vector<Defender> defenders;      // ascending unit id
	// a unit's roster guns, for a silo's missiles. PARITY:units each gun has its own clock: a ship with two has twice the rate of one
	int32_t RosterReady(int32_t unit) const;               // the step the first of them is ready at; 0: at once, or it has none
	void SetRosterReady(int32_t unit, int32_t step);
	bool RosterLooks(int32_t unit, int32_t f) const;       // one of them looks for a target at step f
	bool RosterOff(int32_t unit, int32_t f, int32_t extraSteps) const;   // it has missile guns and every one is off (releaseLead)
	bool RosterLetsGo(int32_t unit, int32_t f, int32_t extraSteps) const;   // ... and every one lets go of its missile (releaseAfter)
	// every one that is ready at f shoots: how many did. flares: those that launch one are put there and not counted
	int32_t FireRoster(int32_t unit, int32_t f, int32_t period, std::vector<Gun>* flares = nullptr);
	void MissileCreated(int32_t projectile, int32_t ally, float health, MissileKind kind);
	void MissileGone(int32_t projectile);
	void FlareCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef);
	void FlareGone(int32_t projectile);
	void ChargeCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef);
	void ChargeGone(int32_t projectile);
	void InterceptorCreated(const Interceptor& interceptor);
	void InterceptorGone(int32_t projectile);
	void DefenderCreated(int32_t unit, const std::vector<std::pair<int32_t, int32_t>>& weapons);   // (number, def)
	void DefenderGone(int32_t unit);
};

class DefenceWorld {
public:
	virtual ~DefenceWorld() = default;
	virtual bool UnitPosition(int32_t unit, float (&p)[3]) = 0;
	virtual int32_t AllyTeam(int32_t unit) = 0;
	virtual bool SameSide(int32_t allyA, int32_t allyB) { return allyA == allyB; }   // the engine also asks for alliances
	virtual bool Inactive(int32_t unit) = 0;
	virtual bool OnLand(int32_t unit) { return false; }          // its layer is land
	virtual bool Elsewhere(int32_t unit) { return false; }       // a roster defence already shoots at a silo's missile
	virtual bool MissilePosition(int32_t projectile, float (&p)[3]) = 0;
	virtual int32_t PeriodOverride(int32_t unit) = 0;            // design/rules.lua fire_period by unit def, steps; NONE
	virtual void Shot(int32_t unit, int32_t step, int32_t missile) = 0;         // GG.CmbDefence.shots
	// what is seen of a firing, while its missile is still there: the muzzle flashes, and the beam of a weapon that hits at once
	virtual void Fired(int32_t unit, int32_t weapon, int32_t weaponDef, int32_t shots, int32_t missile) {}
	virtual void Kill(int32_t unit, int32_t step, int32_t missile) = 0;         // log, then DeleteProjectile
	virtual void Lure(int32_t missile, int32_t flare) = 0;                      // retarget the missile onto the flare projectile
	virtual float Random() = 0;                                                 // the synced math.random()
	// real interceptors. Velocities in elmos a step. Launch: the interceptor's projectile id; NONE: it did not leave
	virtual int32_t Launch(int32_t unit, int32_t weapon, int32_t weaponDef, int32_t shot, int32_t missile) { return NONE; }
	virtual bool Motion(int32_t projectile, float (&p)[3], float (&v)[3]) { return false; }
	virtual void SetVelocity(int32_t projectile, const float (&v)[3]) {}   // a velocity it is given
	virtual void StepVelocity(int32_t projectile, const float (&v)[3], float ceiling) {}   // a change in flight (Core/Projectiles/MeanMove.h)
	virtual void SetLife(int32_t projectile, int32_t steps) {}
	virtual void Burst(int32_t projectile, int32_t missile) {}                  // an interceptor's own impact on that missile
	virtual void LureTorpedo(int32_t missile, int32_t charge) {}                // retarget the torpedo onto the charge
	virtual void LureAim(int32_t missile, const float (&p)[3]) {}               // each step: steer the lured one at the charge or flare
	virtual void LureLost(int32_t missile) {}                                   // its weapon's target again, or a short life
	// the missile is replaced by the unit's own, which climbs: its id, and who launched the old one; NONE: it could not be
	virtual int32_t Redirect(int32_t unit, int32_t missile, int32_t& launcher) { return NONE; }
	virtual void ReturnTo(int32_t missile, int32_t unit) {}
};

// scan_extra_tick x steps per tick; stepsPerSecond handed in by the adapter. threshold (the config's death_threshold) is kept
// harmless for the config's sake: since 07-026 a missile dies only when its health reaches 0 (CMB-015 v1 R4)
struct StepValues { float threshold = 0; int32_t extraSteps = 0; int32_t stepsPerSecond = 1; };

// where a shot leaving `from` at `speed` meets a target at `at` moving `v` a step; out of reach: where the target is now
void MeetPoint(const float (&from)[3], float speed, const float (&at)[3], const float (&v)[3], float (&out)[3]);

// one GameFrame: each defender ascending, each gun ascending
void Step(DefenceState& state, int32_t step, const StepValues& values, DefenceWorld& world);

} // namespace KT1::Core::Defence

#endif
