/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core: the per-unit state of every timed row, and the decisions of stun, weapon charge and crushing
// (LUA-FREE H01, step S21). No engine include: the adapter (Rules/TimedRules) implements TimedWorld.
//
// REQ CMB-023 (stun), ECO-018 (charge), CMB-017 (crushing, footfall damage, tread crushing). After the move, once per step, in this order
// (the gadgets'): RunCharges, RunCrush, RunFootfall, RunTreadCrush, RunDue. StunExplosion runs inside the Explosion call-in, before the damage; ChargeFire
// and ChargeWind run when a unit script asks. Units are visited in ascending id. A row's end waits on one DueWheel,
// keyed by row * maxUnits + unit, so a step's ends come out row by row in unit order.
// Columns (check, trace, replay): rule_state and rule_due = rules.

#ifndef KT1_CORE_TIMED_STATE_H
#define KT1_CORE_TIMED_STATE_H

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Common/Column.h"
#include "Game/KT1/Core/Common/DueWheel.h"
#include "Game/KT1/Core/Common/SortedIdList.h"
#include "Game/KT1/Core/Damage/CombatEvents.h"
#include "Game/KT1/Core/SimHost/UnitColumns.h"
#include "Game/KT1/Core/TimedRules/StunPulse.h"
#include "Game/KT1/Core/TimedRules/TimedRule.h"

namespace KT1::Core::TimedRules {

constexpr int32_t NONE = -1;
constexpr int32_t MAX_RULES = 16;           // rows of the table
constexpr int32_t MAX_UNIT_WEAPONS = 16;    // weapon numbers 1 .. this
constexpr int32_t WHEEL_BUCKETS = 512;      // DESIGN: steps the ring holds; later ends wait in the overflow heap
constexpr int32_t WHEEL_PER_BUCKET = 16;    // DESIGN: reserved ends per step

// one stun entry in sim units
struct StunEntry {
	int32_t steps = 0;                      // floor(seconds * rate + 0.5)
	float seconds = 0;
	float radius = 0;                       // elmos
	std::vector<int32_t> allow, deny;       // class ids; no allow ids: any
};

struct WeaponStun {
	std::vector<StunEntry> entries;         // empty: the weapon stuns nobody
	bool needsUpgrade = false;
};

struct ChargeSpec {
	float cost = 0;                         // customParams.shot_cost_energy; 0: not a charged weapon
	float drain = 0;                        // energy a second: drain_energy, else cost / max(reload, 1 / rate)
	bool firstFree = false;                 // customParams.charge_first_shot_free: the original's EnergyChargeForFirstShot = false
	bool beam = false;                      // a beam starts no charge the economy cannot carry (the original's EconomySupportsBeam)
};

// the footfalls of a walker in order: seeded 1, then -1, 2, -2, 3, ... round after FOOTFALLS of them (a multiple of every number of points used)
constexpr int32_t FOOTFALLS = 240;
inline constexpr int32_t FOOTFALL_LAST = FOOTFALLS / 2 + 1;
inline constexpr int32_t NextFootfall(int32_t side) { return side >= FOOTFALL_LAST ? -1 : side > 0 ? -side : 1 - side; }
inline constexpr int32_t FootfallIndex(int32_t side) { return side < 0 ? -2 * side - 2 : 2 * side - 3; }   // from 0; of a footfall, not of the seed

struct UnitTimed {
	std::vector<int32_t> classes;           // target_classes and the extra classes, as class ids
	std::array<int32_t, MAX_UNIT_WEAPONS> weapons{};   // weapon def by weapon number - 1; 0: no weapon
	bool pulseImmune = false;               // a commander or an aircraft: no stun pulse takes it, landed or not
	bool crusher = false;                   // customParams.crushes
	bool crushable = false;                 // customParams.crushable
	float footfallAmount = 0;               // REQ CMB-017 v2: damage of one footfall; 0: not a footfaller
	float footfallRadiusElmos = 0;
	float footfallStepElmos = 0;            // travel between footfalls
	float treadAmount = 0;                  // REQ CMB-017 v3: damage of one tread pulse; 0: not a tread crusher
	float treadRadiusElmos = 0;
	int32_t treadPulseSteps = 0;            // steps between pulses (at least 1: BuildDefs)
	WeaponStun deathStun;                   // port 13-101: the stun its death gives (a stun row with weapon 0); empty: none
};

struct TimedDefs {
	std::vector<std::string> classNames;    // class id to name ("anything" and "any" pass every unit)
	std::vector<WeaponStun> stuns;          // by weapon def id
	std::vector<ChargeSpec> charges;        // by weapon def id
	std::vector<UnitTimed> units;           // by unit def id
	StunEntry pulse;                        // port 13-094: the stun pulse's classes (allow, deny); its seconds come by slice
};

// the config in sim units
struct TimedParams {
	int32_t stepsPerSecond = 1;
	int32_t chargeLookSteps = 1;
	int32_t chargeLookCap = 0;
	int32_t stunLogCap = 0;
	float paralyzeOver = 0;
	float stunHitSearch = 0, stunAreaPad = 0, stunHitPad = 0, stunAreaEpsilon = 0;
	float chargeReadyEpsilon = 0, chargeMinRequest = 0;
	float crushContactPad = 0, crushQueryPad = 0, crushMoveThreshold = 0;
	StunPulseConfig pulse;                  // in this rate's steps and in elmos (MakeStunPulse)
};

TimedParams MakeTimedParams(const TimedRulesConfig& config, int32_t stepsPerSecond);

// the engine and the other rules, as the timed rows read and write them; writes go through SimContext::Write
class TimedWorld {
public:
	virtual ~TimedWorld() = default;
	virtual bool ValidUnit(int32_t unit) = 0;
	virtual bool DeadUnit(int32_t unit) = 0;
	virtual bool CanStartPulse(int32_t) { return true; } // completed, able to act
	virtual int32_t UnitTeam(int32_t unit) = 0;                 // NONE: gone
	virtual int32_t UnitDef(int32_t unit) = 0;                  // NONE: gone
	virtual bool Allied(int32_t teamA, int32_t teamB) = 0;
	virtual bool Neutral(int32_t unit) = 0;
	virtual bool Health(int32_t unit, float& health, float& maxHealth) = 0;
	virtual bool Position(int32_t unit, float (&pos)[3]) = 0;
	virtual bool MidPosition(int32_t unit, float (&pos)[3]) = 0;
	virtual bool Velocity(int32_t unit, float (&velocity)[3]) = 0;
	virtual float Radius(int32_t unit) = 0;
	virtual bool InAirLayer(int32_t unit) = 0;                  // supcomLayer "air", else a flying aircraft
	virtual bool HasOrder(int32_t unit) = 0;                    // the queue is not empty
	virtual void UnitsInSphere(const float (&pos)[3], float radius, std::vector<int32_t>& out) = 0;   // fakes left out
	virtual void UnitsInCylinder(float x, float z, float radius, std::vector<int32_t>& out) = 0;
	virtual void SetParalyze(int32_t unit, float damage) = 0;
	virtual void Destroy(int32_t unit, int32_t attacker) = 0;   // Spring.DestroyUnit(unit, false, false, attacker)
	virtual void DamageUnit(int32_t unit, float damage, int32_t attacker) = 0;   // Spring.AddUnitDamage, through Doors::Damage
	// what the sphere touches with its body, the edge inside; without bodies (tests): the base position in the sphere
	virtual void UnitsInBlast(const float (&pos)[3], float radius, std::vector<int32_t>& out) {
		std::vector<int32_t> near;
		UnitsInCylinder(pos[0], pos[2], radius, near);
		for (const int32_t u : near) {
			float p[3];
			if (!Position(u, p)) continue;
			const float dx = p[0] - pos[0], dy = p[1] - pos[1], dz = p[2] - pos[2];
			if (dx * dx + dy * dy + dz * dz <= radius * radius) out.push_back(u);
		}
	}
	// the original's area damage hits props too: wrecks and other non-plant features the sphere touches; plants are left to PlantFall's own contact
	virtual void DamageFeaturesInBlast(const float (&/*pos*/)[3], float /*radius*/, float /*damage*/, int32_t /*attacker*/) {}
	// the points of the model that strike the ground: foot_1.. or wheel_1.., on the ground under the piece as it stands now
	virtual int32_t FootPoints(int32_t /*unit*/) { return 0; }
	virtual bool FootPoint(int32_t /*unit*/, int32_t /*index*/, float (&/*pos*/)[3]) { return false; }
	virtual bool OnSeabed(int32_t /*unit*/) { return false; }
	virtual float PulseReach(int32_t /*unit*/) { return 0.0f; }                 // the stun pulse's: the range of its main gun now
	virtual bool DamageActive() = 0;                                            // the Damage rule is live: ArmourMult below is its table, not the neutral 1.0 it answers while off
	virtual float ArmourMult(int32_t unitDef, const char* damageType) = 0;       // DamageApi::ArmourMult (only consulted while DamageActive)
	virtual bool StunParam(int32_t unit) = 0;                   // the rules param stun_enabled is 1
	virtual void WriteStunParam(int32_t unit, bool on) = 0;
	// the economy (GG.Eco.Request): energy for one weapon's charge, answered later by ChargeGrant
	virtual void RequestEnergy(int32_t team, float want, int32_t unit, int32_t weapon) = 0;
	virtual float ChargeEnergy(int32_t /*unit*/) { return 1.0f; }               // times a charge's energy (adjacency)
	virtual float ChargeSpeed(int32_t /*unit*/) { return 1.0f; }                // times its drain: the rate of fire bonus
	virtual bool EnergyCarries(int32_t /*team*/, float /*cost*/, float /*drain*/) { return true; }   // the store holds the cost or the income the drain
	virtual void Show(const ChargeProgress& event) = 0;
	virtual void Show(const ChargeFired& event) = 0;
};

struct RuleSlot {
	uint8_t state = 0;                      // 0: not active
	int32_t due = NONE;                     // the step it ends
};

struct ChargeSlot {
	bool used = false;                      // a weapon the script asked about
	bool started = false;                   // REQ ECO-018 R5: armed (finished, idle) or had a first target
	bool charging = false;
	float drawn = 0;
	float pending = 0;                      // asked of the economy and not yet answered
	float sent = -1;                        // the progress the last look event told
	int32_t weaponDef = 0;
	float energy = 1;                       // World::ChargeEnergy as this charge began: drawn and pending are after it
	float speed = 0;                        // World::ChargeSpeed as this charge began; 0: not begun
	float rest = 0;                         // what the running tick still lacks (Economy/TickPay.h); drawn counts paid ticks only
	int32_t fullStep = NONE;                // the step it was completed in; only that step reads it, so it is not saved
};

struct StunLogEntry {
	int32_t step = 0;
	int32_t unit = NONE;
	int32_t weaponDef = NONE;
	float seconds = 0;
};

// a shot the charge gate let fire (tests: GG.Charge.shots)
struct ShotLogEntry {
	int32_t step = 0;
	int32_t unit = NONE;
};

// port 13-094: a stun pulse growing outward from its unit
struct ActivePulse {
	int32_t unit = NONE;
	int32_t team = NONE;
	int32_t fireStep = 0;
	int32_t slice = 1;                      // the next slice to run
	template<class A> void Walk(A& a) { a(unit, team, fireStep, slice); }
};

// what a row does to a unit at its start and its end, for a row whose effect another system registers
using EffectFn = void (*)(void* context, int32_t unit, int32_t rule, bool start);

struct RegisteredEffect {
	std::string name;
	EffectFn fn = nullptr;
	void* context = nullptr;
};

struct TimedState {
	void Init(int32_t maxUnits, const TimedRulesConfig& config);

	SimHost::UnitColumns units;
	Column<std::array<RuleSlot, MAX_RULES>> rules;               // columns rule_state, rule_due
	Column<std::array<ChargeSlot, MAX_UNIT_WEAPONS>> charge;
	Column<uint8_t> stunEnabled;            // REQ CMB-023 R6: GG.Stun.SetEnabled
	SortedIdList crushers;
	SortedIdList footfallers;
	Column<float> footfallLastX;            // the last position each footfaller was seen at (these four and treadDueStep: save 5)
	Column<float> footfallLastZ;
	Column<float> footfallTravelled;        // travel since the last footfall, elmos
	Column<int32_t> footfallSide;           // 0: unseeded; else the last footfall (NextFootfall): its sign the side, with FootfallIndex its number
	SortedIdList treadCrushers;
	Column<int32_t> treadDueStep;           // the step of the next pulse (save 5)
	SortedIdList charging;                  // units with a used charge slot
	SortedIdList pulsers;                   // port 13-094: units with the stun pulse fitted (save 4)
	Column<int32_t> pulseReady;             // the step its pulse may fire again (save 4)
	Column<int32_t> pulseProtected;         // the step pulses may stun it again (save 4)
	Column<float> pulseOwed;                // energy its next pulse still needs (save 7)
	Column<float> pulsePending;             // of it, asked for and not yet answered (save 7)
	Column<float> pulseRest;                // what its running tick still lacks (save 8)
	SortedIdList pulseCharging;             // units with pulseOwed above 0 (from it on a load)
	std::vector<ActivePulse> pulses;        // save 4, in firing order
	DueWheel wheel;                         // key: rule * maxUnits + unit
	std::vector<std::string> rowIds;        // row index to id
	std::vector<RegisteredEffect> effects;
	std::vector<StunLogEntry> stunLog;      // the newest stunLogCap stuns (tests)
	std::vector<ShotLogEntry> shotLog;      // every shot the gate let fire, while keepShots (tests)
	bool keepShots = false;
	int32_t maxIds = 0;
	int32_t lookStep = NONE, lookCount = 0; // the look events sent this step
};

struct TimedContext {
	const TimedDefs& defs;
	const TimedParams& params;
};

void TimedUnitCreated(TimedState& state, const TimedContext& context, int32_t unit, int32_t unitDef);
void TimedUnitDestroyed(TimedState& state, int32_t unit);
// a unit given or captured is a new unit to the original: its weapon charges start again (`built`: finished)
void TimedUnitGiven(TimedState& state, const TimedContext& context, int32_t unit, bool built, TimedWorld& world);

// stun
void StunExplosion(TimedState& state, const TimedContext& context, int32_t weaponDef, const float (&pos)[3], int32_t attacker,
	int32_t step, TimedWorld& world);
// port 13-101: a unit of def unitDef and team dies at pos: its death stun (no attacker needed; air never)
void StunDeath(TimedState& state, const TimedContext& context, int32_t unitDef, int32_t team, const float (&pos)[3], int32_t step,
	TimedWorld& world);
// REQ CMB-023 R4, R8: one stun; false: a stun that ends as late or later stands
bool Stun(TimedState& state, const TimedContext& context, int32_t unit, const StunEntry& entry, int32_t weaponDef, int32_t step,
	TimedWorld& world);
bool Stunned(const TimedState& state, int32_t unit);
// Match CUnit::SlowUpdate immediately at the timer boundary. Being carried
// can still immobilise a unit independently of the timed stun.
inline bool StunState(float paralysis, float threshold, bool inTransport, bool platform, bool activePassenger) {
	return paralysis > threshold || (inTransport && !platform && !activePassenger);
}
void SetStunEnabled(TimedState& state, int32_t unit, bool on, TimedWorld& world);

// weapon charge; weapon numbers from 1, and the stun pulse, which is no weapon here, asks as this one
inline constexpr int32_t PULSE_WEAPON = 0;   // DESIGN
bool ChargeFire(TimedState& state, const TimedContext& context, int32_t unit, int32_t weapon, int32_t step, TimedWorld& world);
// whether ChargeFire would let the shot go; it takes nothing (a gun asked before its muzzle charge)
bool ChargeReady(TimedState& state, const TimedContext& context, int32_t unit, int32_t weapon, int32_t step, TimedWorld& world);
void ChargeWind(TimedState& state, const TimedContext& context, int32_t unit, int32_t weapon, float progress, int32_t step,
	TimedWorld& world);
// REQ ECO-018 R5: a finished unit's charged weapons start charging at once, idle (the original's IdleState drain);
// a first-shot-free weapon starts full
void ChargeArm(TimedState& state, const TimedContext& context, int32_t unit, TimedWorld& world);
void ChargeSet(TimedState& state, const TimedContext& context, int32_t unit, int32_t weapon, float drawn, TimedWorld& world);
// the economy's answer to RequestEnergy: `share` of `want` was supplied
// step: the one the grant comes in, NONE: not told
void ChargeGrant(TimedState& state, const TimedContext& context, int32_t unit, int32_t weapon, float want, float share, int32_t step = NONE);

void RunCharges(TimedState& state, const TimedContext& context, int32_t step, TimedWorld& world);
// PARITY: DefaultBeamWeapon.lua EconomySupportsBeam: a beam charges when the store holds its cost or the income its drain. The
// income is a sum over the producers: asked only when the store is short.
template<class Income>
bool EconomyCarries(float stored, float cost, float drain, Income&& income) { return stored >= cost || income() >= drain; }
void RunCrush(TimedState& state, const TimedContext& context, int32_t step, TimedWorld& world);
void RunFootfall(TimedState& state, const TimedContext& context, int32_t step, TimedWorld& world);
void RunTreadCrush(TimedState& state, const TimedContext& context, int32_t step, TimedWorld& world);
// port 13-094: fire ready pulses with an eligible enemy in reach, and run the due slices of the growing ones
void RunPulses(TimedState& state, const TimedContext& context, int32_t step, TimedWorld& world);
void SetPulse(TimedState& state, int32_t unit, bool on);
void RunDue(TimedState& state, const TimedContext& context, int32_t step, TimedWorld& world);   // once per step

// any row
int32_t RuleIndex(const TimedState& state, std::string_view id);   // NONE: no such row
void SetEffect(TimedState& state, std::string_view name, EffectFn fn, void* context);
bool Arm(TimedState& state, int32_t rule, int32_t unit, int32_t dueStep);   // the later end stands; false: refused
void Disarm(TimedState& state, int32_t rule, int32_t unit);
int32_t DueStep(const TimedState& state, int32_t rule, int32_t unit);       // NONE: not active

} // namespace KT1::Core::TimedRules

#endif
