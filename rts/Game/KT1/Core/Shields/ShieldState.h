/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core (LUA-FREE S22): the shield rules of cmb_shields.lua, ported as the Lua has them. No engine include: the
// adapter (Rules/Shields) implements ShieldWorld, tests give their own.
//
// REQ CMB-009 v1..v4 (bubble state, energy, collapse, recharge, regeneration, decay at zero power), CMB-010 v1..v6
// (absorbing, bleed-through, spill, area hits and the covering bubbles), CMB-011 v1 (personal and its personal-bubble
// variant), CMB-012 v1 (transport, anti-artillery). Every number is the Lua number type (float); times are converted to steps as the Lua did,
// floor(seconds x steps per second + 0.5) (Core::Rate::Steps).
//
// Not here (the adapter's): reading defs and values, the projectile walk (which shot crosses into which bubble), the
// energy request, rules params and the look-only messages and log.

#ifndef KT1_CORE_SHIELDS_SHIELDSTATE_H
#define KT1_CORE_SHIELDS_SHIELDSTATE_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Shields {

constexpr int32_t NONE = -1;
// a blast's ally for one that hurts every army (the Lua's -1: non-nil and no ally team), DS-000012
constexpr int32_t EVERY_ARMY = -2;

// DS-000022 (parity: FAF ShieldCollider OnImpact): a falling aircraft's strike on a bubble takes its crash damage, capped at
// a fifth of the shield's MAX health (not of the damage); the wreck keeps the rest
constexpr float CRASH_SHARE = 0.2f;
constexpr float CrashShieldTake(float damage, float shieldMax) {
	return damage < shieldMax * CRASH_SHARE ? damage : shieldMax * CRASH_SHARE;
}

enum class Kind : uint8_t { Bubble, Personal, PersonalBubble, Transport, AntiArtillery, Czar, Other };
Kind KindOf(const std::string& name);
// PARITY:lua sim/Unit.lua:4915-4925: only a shield that is up is switched off as its unit is picked up; one down for a
// recharge or a drained store goes on paying until it would rise, and then goes off
bool FinishesAboard(const struct Shield& s, int32_t step, const struct StepInputs& in);
bool OffWhenCarried(Kind k);   // shield-carried-personal: only a personal shield stays on while carried (the original's RemainEnabledWhenAttached)   // shd_kind; an unknown name is Other (kept, never stops or absorbs)

// why a shield went down (the log's reason; "off" also when switched off)
enum class Reason : uint8_t { None, Collapsed, Off, Carried, Drained, Building };   // Building: not yet raised since construction or upgrade

// DS-000053: the original creates a shield at completion and raises it at once (no drain recharge wait)
inline bool FirstRaise(Reason r) { return r == Reason::Building; }

// per unit def with customParams shd_kind
// owner 2026-12-23, the Czar: "big enough to enclose the unit, not a sphere or a flat shell": an ellipsoid along the unit's own
// axes. The dome that is drawn, the patches on it and the hit volume are all this one shape. Elmos
struct HullDome {
	float half[3] = {0, 0, 0};     // half width, half height, half length
	float centre[3] = {0, 0, 0};   // from the unit's position: across, up, ahead
	bool Is() const { return half[0] > 0 && half[1] > 0 && half[2] > 0; }
};
// where a unit stands and turns: its position and its model's unit axes across, up and ahead
struct UnitFrame {
	float pos[3] = {0, 0, 0};
	float axis[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
};
// where the straight line from..to first meets the dome from outside; false (point untouched): it does not, or starts inside
bool MeetHull(const HullDome& dome, const UnitFrame& unit, const float (&from)[3], const float (&to)[3], float (&point)[3]);

struct ShieldDef {
	Kind kind = Kind::Other;
	float max = 0;                 // shd_max_health
	bool byUpgrade = false;        // shd_by_upgrade: up only while an installed upgrade grants the shield toggle (11-115)
	float radius = 0;              // elmos (shd_radius x elmos per map unit)
	float height = 0;              // elmos above the unit's position (shd_center_height)
	float sizeY = 0;               // elmos: the unit's height (pm_size_y); 0: not given
	HullDome hull;                 // shd_hull "hx hy hz mx my mz", elmos; none: the kind's own shape. Not the size the rules read (radius)
	float patchLife = 0;           // seconds a hit patch lives, for the draw side (shd_patch_life); 0: the common life
	float decay = -1;              // seconds, shd_decay_time or the values' shd.decay_time; < 0: none (DECAY_TIME)
	float regen = 0;               // per second
	float regenDelay = 0;          // seconds
	float recharge = -1;           // seconds; < 0: the values' recharge_time_default
	float drainRecharge = 0;       // seconds
	float upkeep = 0;              // energy per second, requested by the shield itself
	bool paidUpkeep = false;       // the economy already draws its upkeep (eco_upkeep_energy): drains with it
	bool structure = true;         // only a structure's bubble absorbs a commander's death blast
	bool command = false;          // command_unit: PARITY:D18 a commander's shield takes overcharge's commandDamage
	float spill = -1;              // fraction; < 0: the values' spill_fraction_default
	std::vector<std::pair<std::string, float>> absorb;   // shd_absorb "type:mult", in the string's order (a repeat: the last)
	std::string armour;            // cmb_armour_class or armour_profile or "unassigned"
	float assistMult = -1;         // shd_regen_assist_mult: absent uses the legacy build-time formula, zero disables help
	// commander-shields-rest: a second shield tier an upgrade installs (UAL0001 ShieldHeavy, UAL0301 ShieldHeavy, UEL0301
	// ShieldGeneratorField): the base def names its tier's def slot (past the unit defs) and the gate upgrade; the tier's slot
	// names its base. NONE and empty: none.
	int32_t tier = NONE;
	int32_t base = NONE;
	std::string tierGate;          // shd_tier_gate: the upgrade name that switches the shield to its tier
	// DS-000169 (PARITY): elmos above the unit's position of a personal bubble's hit sphere: half the unit's height, not the
	// drawn bubble's centre (height), which may sit at the feet. No unit height: the drawn centre
	float HitHeight() const { return sizeY > 0 ? sizeY * 0.5f : height; }
	float AssistPerWork() const { return assistMult < 0 ? -1.0f : assistMult > 0 ? regen / assistMult : 0.0f; }
	bool HasAbsorb(const std::string& dtype, float& mult) const;
};

// the values the rules read (cmb_values.lua shd, design/rules.lua)
struct ShieldValues {
	float rechargeDefault = 0;     // shd.recharge_time_default
	float spillDefault = 0;        // shd.spill_fraction_default
	float decayDefault = 5.0f;     // DESIGN (owner 2026-11-20): DECAY_TIME when no def or value gives one
	float decayOverride = -1;      // GG.Shields.SetDecayTime (tests); < 0: none
};

// a hit's attacker and the step it was in (CMB-010 R6)
struct ByAttacker {
	int32_t attacker = NONE;
	int32_t step = NONE;
	float take = 0;                // spill only: what was taken this step
};

struct Shield {
	int32_t unit = NONE;
	int32_t def = NONE;            // unit def id
	float health = 0;
	bool up = true;
	Reason reason = Reason::None;
	int32_t upAt = NONE;           // the step it comes back up; NONE: not set
	int32_t regenAt = 0;
	bool collapsed = false;
	bool wantOn = false;
	bool shortage = false;         // the Lua's s.short
	int32_t decaying = NONE;       // the step it reaches zero while decaying; NONE: not decaying
	float frac = 1;                // the last power fraction
	bool hasFrac = false;          // s.frac set (regeneration uses 1 until then)
	std::vector<ByAttacker> directBy, spillBy;   // ascending attacker (NONE for no attacker)
	// V19: cargo a warhead or a command death left open to damage, until the shield next comes up (ascending unit).
	// PARITY: lua/shield.lua:1173-1232 and units/XEA0306/XEA0306_script.lua:71-86
	std::vector<int32_t> opened;
	// look only (rules params and messages), kept so the adapter sends only changes
	int32_t sentFlick = NONE, sentUp = NONE, sentStep = NONE, sentAt = 0;
};

// what the engine gives the rules
class ShieldWorld {
public:
	virtual ~ShieldWorld() = default;
	virtual bool Position(int32_t unit, float (&pos)[3]) = 0;          // false: gone
	virtual bool MidPosition(int32_t unit, float (&pos)[3]) = 0;       // the unit's mid point; false: gone
	virtual void Cargo(int32_t /*unit*/, std::vector<int32_t>& /*out*/) {}   // V19: adds the units a transport carries
	virtual bool Frame(int32_t /*unit*/, UnitFrame& /*frame*/) { return false; }   // false: gone, or not known
	virtual int32_t AllyTeam(int32_t unit) = 0;
	// an ally team and a unit are on one side; the engine also asks for alliances between different ally teams
	virtual bool SameSide(int32_t ally, int32_t unit) { return ally == AllyTeam(unit); }
	virtual bool TeamsAllied(int32_t unitA, int32_t unitB) = 0;       // Spring.AreTeamsAllied of the units' teams
	virtual float ArmourMult(const std::string& armour, const std::string& dtype) = 0;   // CV().mult or the fixture's
};

// an area hit (CMB-010 v6 R4, R8)
struct Blast {
	float x = 0, y = 0, z = 0, r = 0;   // elmos
	float amount = 0;
	std::string dtype;
	int32_t ally = NONE;           // NONE: no army (every bubble is "not enemy": Enemy needs an ally)
	int32_t attacker = NONE;
	int32_t step = 0;
	float vsStructure = -1, vsCommand = -1;   // PARITY:D18 overcharge's fixed amounts on a structure's or commander's shield; < 0: the amount
	float AmountOn(const ShieldDef& d) const { return d.structure && vsStructure >= 0 ? vsStructure : d.command && vsCommand >= 0 ? vsCommand : amount; }
	std::vector<std::pair<int32_t, float>> got;       // bubble unit -> absorbed, ascending unit
	std::vector<std::pair<int32_t, bool>> outside;    // bubble unit -> reached from outside, ascending unit
	bool hasOutside = false;
	int32_t weapon = NONE;         // the look of its hits only; not saved
	bool Got(int32_t unit, float* value = nullptr) const;
	void SetGot(int32_t unit, float value);
};

// what the gadget appended to GG.Shields.log or sent to the unsynced side (look only), in call order; the adapter hands them on
enum class NoteKind : uint8_t { Down, Hit, Spill, Full, TopUpFull, Decay, DecayEnd, Up, MsgHit, MsgState, MsgGone };
struct Note {
	NoteKind kind = NoteKind::Down;
	int32_t unit = NONE;
	int32_t step = 0;
	float health = 0;
	float amount = 0;              // Hit, Spill, MsgHit; MsgState: the health step / 20
	bool direct = false;           // Hit; MsgState: up
	bool hasDirect = false;        // the gadget's entry has the field (a bubble's hit)
	bool hasPoint = false;
	float p[3] = {0, 0, 0};
	Reason reason = Reason::None;
	int32_t weapon = NONE;         // MsgHit
	int32_t def = NONE;            // MsgState, MsgGone: the unit def
};

struct ShieldState {
	std::vector<ShieldDef> defs;       // by unit def id; kind Other and max 0 when the def has no shield
	std::vector<bool> hasDef;          // by unit def id
	std::vector<Shield> shields;       // ascending unit id
	ShieldValues values;
	int32_t stepsPerSecond = 1;   // set from Core::Rate by the adapter (tests set their own)

	std::vector<Note> notes;      // not match state: drained by the adapter after each call
	int32_t msgStep = -1, msgCount = 0;   // the gadget's MSG_CAP per step
	void Log(NoteKind kind, const Shield& s, int32_t step);
	bool MaySend(int32_t step);

	Shield* Find(int32_t unit);
	const Shield* Find(int32_t unit) const;
	void UnitCreated(int32_t unit, int32_t unitDef, bool building = false);
	void UnitDestroyed(int32_t unit, int32_t step);
	int32_t Steps(float seconds) const;                // floor(seconds x rate + 0.5), as the Lua
	float DecayTime(const ShieldDef& d) const;
};

// DS-000104: the units whose hit area is their personal bubble's sphere (an up personal bubble with a radius), ascending. The
// engine saves that sphere as the unit's own volume, so a loaded game must give these units their own volume back first
std::vector<int32_t> SphereWearers(const ShieldState& state);

// DS-000188: the drawn shields are not saved, so after a load every shield is sent again: without it a full, unhurt dome stays
// unseen until its state changes
void Reannounce(ShieldState& state);

// the bubble's sphere centre: the unit's position raised by its height
bool Centre(const ShieldState& state, const Shield& s, ShieldWorld& world, float (&c)[3]);
bool Inside(const ShieldState& state, int32_t unit, float x, float y, float z, ShieldWorld& world);
// PARITY: lua/shield.lua OnCollisionCheck (:736-745) asks a falling aircraft's collider before it looks at the armies, so a bubble of any side,
// the aircraft's own too, is struck. The unit of the first up bubble whose surface the step prev to pos enters, or NONE; surface: the point there,
// normal: outward. A step that starts inside a bubble does not enter it
int32_t CrashCrossing(const ShieldState& state, int32_t unit, const float (&prev)[3], const float (&pos)[3], ShieldWorld& world,
	float (&surface)[3], float (&normal)[3]);
bool Overlap(const ShieldState& state, int32_t a, int32_t b, ShieldWorld& world);

float Mult(const ShieldDef& def, const std::string& dtype, ShieldWorld& world);

void Collapse(ShieldState& state, Shield& s, int32_t step);
void Down(ShieldState& state, Shield& s, int32_t step, Reason reason);

struct AbsorbResult {
	float passed = 0;              // what reaches beneath (a direct hit: 0)
	float lost = 0;                // min(health before, amount x m)
	float take = 0;                // amount x m
	bool absorbed = false;         // the shield was up
};
// one hit of amount (before multipliers) on shield s (CMB-010 R2, R3, R5, R6)
AbsorbResult Absorb(ShieldState& state, Shield& s, float amount, const std::string& dtype, int32_t step, bool direct,
	int32_t attacker, ShieldWorld& world, const float* point = nullptr, int32_t weapon = NONE);   // point, weapon: look only
// CMB-010 R5, R6: a direct hit's spill to allied up bubbles overlapping b, ascending unit
// DS-000040 (parity: FAF shield.lua overspill applies its spill as its own damage type 'ShieldSpill', so a neighbour
// takes it through its absorb table or its owner's armour for that type, 1 when unlisted, never the incoming type's)
inline const char* const SPILL_DTYPE = "shieldspill";

void Spill(ShieldState& state, Shield& b, float amount, const std::string& dtype, int32_t step, int32_t attacker,
	ShieldWorld& world);
// GG.Shields.Hit: Absorb, then a bubble's spill when direct; returns what passed
float Hit(ShieldState& state, int32_t unit, float amount, const std::string& dtype, bool direct, int32_t attacker,
	int32_t step, ShieldWorld& world, const float* point = nullptr, int32_t weapon = NONE);

// a blast bursts: every up enemy bubble it reaches takes it once (R4, R8) and spills to the allied bubbles overlapping it that the blast
// does not reach; one reached from outside spares what is under it by what it took, one that holds the blast's centre spares nothing
void BlastAbsorb(ShieldState& state, Blast& b, int32_t step, ShieldWorld& world);
// one ring of a slow strategic warhead, from `inner` to b.r. PARITY: DamageRing (lua/sim/NukeDamage.lua:48-51; moho/sim/CDamage.cpp:788-836): the
// bubbles it reaches from outside shelter what is under them, but are not charged for that as by an area hit (:894-908); as a unit in the
// ring's band (:728-776) a bubble takes what is more than it can stop, so a warhead's core breaks it at first touch
void RingAbsorb(ShieldState& state, Blast& b, float inner, int32_t step, ShieldWorld& world);
// what unit u takes of blast b whose full hit is damage (R8)
float Shelter(const ShieldState& state, const Blast& b, int32_t unit, float damage, ShieldWorld& world);
// the same for what stands at a point: a wreck or a prop. PARITY: no test for the kind of target (moho/sim/CDamage.cpp:702-718, 888)
float ShelterAt(const ShieldState& state, const Blast& b, const float (&p)[3], float damage, ShieldWorld& world);

// the room left in an up shield below full; false otherwise
bool Room(const ShieldState& state, int32_t unit, float& room, float& max);
float TopUp(ShieldState& state, int32_t unit, float amount, int32_t step);   // what it added

// a personal shield's hit at UnitPreDamaged (CMB-011 R1, R2): returns the overkill that reaches the owner
float PersonalHit(ShieldState& state, Shield& s, float amount, const std::string& dtype, int32_t step, int32_t attacker,
	ShieldWorld& world, const float* mid = nullptr);

// a czar shield's impact: the top or bottom mesh when the impact vector's y passes 1 in magnitude, else the side mesh
enum class CzarImpact : uint8_t { Side, Top, Bottom };
CzarImpact CzarImpactOf(float dirY);

// commander-shields-rest: run s on its tier's def while tierOn (the gate upgrade installed), else on its base def; health is
// kept but capped at the new max (the original rebuilds the shield on the enhancement; regeneration fills the rest). true: changed
bool SetTier(ShieldState& state, Shield& s, bool tierOn);
// the tier def slot made from the base def at baseId: kind, radius, height, absorb and the rest kept, the given values replaced
int32_t AddTier(ShieldState& state, int32_t baseId, const std::string& gate, float max, float regen, float regenDelay,
	float recharge, float drainRecharge, float upkeep, float radius);
// deputy-enhancements: the same with the tier's own kind and centre height (UEL0301 ShieldGeneratorField: the personal shield
// becomes a bubble); every shield rule reads the kind of the def the shield is on, so a tier switch switches the kind
int32_t AddTier(ShieldState& state, int32_t baseId, const std::string& gate, float max, float regen, float regenDelay,
	float recharge, float drainRecharge, float upkeep, float radius, Kind kind, float height);

// one step of a shield's state (CMB-009 R2, R4, R6, R7, R8, R10), from GameFrame's walk
struct StepInputs {
	bool active = true;            // Spring.GetUnitIsActive ~= false
	bool carried = false;
	bool upkeepRequested = false;  // the upkeep was requested (upkeep > 0 and the economy is there)
	float powerFraction = 1;       // GG.Eco.PowerFraction (1 when the economy gives none)
	bool returnLevel = true;       // ReturnLevel(team), read only when the Lua reads it
	bool depleted = false;         // the army's energy store is empty (original: EnergyDepleted at stored ratio 0, shield.lua OnEnergyDepleted)
};
// V19: a unit that has left the transport is protected again if it boards later (XEA0306_script.lua:76-79)
class ShieldWorld;
void PruneOpened(Shield& s, ShieldWorld& world);
// the look-only state message (shield_state), after StepShield: when up or the 5 % health step changed, at most every 5 steps
void SendState(ShieldState& state, Shield& s, int32_t step);
// what StepShield did
enum class StepEvent : uint8_t { None = 0, Down = 1, DecayStart = 2, DecayEnd = 4, Up = 8, Full = 16 };
uint8_t StepShield(ShieldState& state, Shield& s, int32_t step, const StepInputs& in);
// whether StepShield will read ReturnLevel this step (the adapter reads the team's store only then)
bool NeedsReturnLevel(const Shield& s, const StepInputs& in);

} // namespace KT1::Core::Shields

#endif
