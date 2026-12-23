/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: what the rule (Rules/UnitAnim/KT1UnitAnim.cpp) keeps per registered unit between its ticks. No engine
// include. The rule's own unit record adds only the CUnit it belongs to; the saved game keeps the rest (UnitAnimSave.h).
//
// The fields mirror the Lua unit script framework's per-unit state (scripts/pm/anim.lua, pm/loco.lua, pm/aim.lua, pm/work.lua):
// the descriptor Spring.KT1.UnitAnim.Add parsed (fixed for the unit's life) and the tick state that each tick reads and writes.

#ifndef KT1_CORE_UNITANIM_UNITANIMSTATE_H
#define KT1_CORE_UNITANIM_UNITANIMSTATE_H

#include <cstddef>
#include <vector>

namespace KT1::Core::UnitAnim {

enum Loco { L_FIXED, L_TREADS, L_WHEELS, L_LEGS, L_ROTOR, L_JET, L_HOVER, L_WAKE };
constexpr int N_LOCO = 8;   // DESIGN: number of loco kinds
// trail kinds (pm/loco.lua Trails): a bit each, in the order the descriptor lists them is irrelevant (a set)
enum Trail { T_DUST = 1, T_TREADS = 2, T_FEET = 4, T_CONTRAIL = 8, T_EXHAUST = 16, T_GLOW = 32, T_SPRAY = 64, T_SILT = 128, T_BUBBLES = 256 };   // DESIGN: trail kind bits
constexpr int N_TRAIL = 9;   // DESIGN: number of trail kinds
enum Body { B_STATIC, B_TERRAIN, B_BANK, B_ROCK };
constexpr int N_BODY = 4;   // DESIGN: number of body kinds
// anim.lua Sense: the layer the Lua names ("air", "land", "water surface", "under water", "sea floor")
enum Layer { Y_AIR, Y_LAND, Y_SURFACE, Y_UNDER, Y_FLOOR };
constexpr int N_LAYER = 5;   // DESIGN: number of layers

// effect events waiting for Spring.KT1.UnitAnim.Events: 5 numbers each (code, unitID, x, y, z); beyond this between pulls
// they are dropped (look only)
constexpr int EVENT_SIZE = 5;   // DESIGN: numbers per event
constexpr size_t MAX_EVENTS = 5 * 4096;   // DESIGN: event numbers held between pulls

struct Weapon {
	int yaw = -1, pit = -1;                    // aim pieces (script numbers, 0-based; -1 none)
	int turret = -1, barrel = -1, barrelb = -1; // rest pieces
	float rest = 0, yawRate = 0, pitchRate = 0, tol = 0;
	int aimFrame = -9999;   // DESIGN: never-aimed sentinel
	bool rested = false;
	float restDelayS = 0;      // anim-rest-delay: the weapon's target check interval (customParams scan_interval); 0: the unit-wide delay
	int glow = -1;             // charge glow piece (pm/aim.lua: shown while charging)
	bool charging = false;     // pm/aim.lua w.cstart set (BlockShot) and not yet cleared (FireWeapon): Lua sends it with Charge
};

struct UnitState {
	int loco = L_FIXED, locoWater = L_FIXED, body = B_STATIC;   // locoWater: the folded pose's locomotion (a_loco_water, else loco)
	bool spin = false, dust = false, quiet = false, canIdle = true, slowIdle = false;
	bool air = false, pfwd = false, wings = false;   // air: the unit can fly (pm/anim.lua landedOnly idle; layer "air" above 3 elmos)
	int trails = 0, trailOn = 0;                     // kinds the descriptor lists; kinds active at the last tick (probe trail.active)
	std::vector<int> rotors, jets;
	bool gear = false, gearDown = false;   // pm/work.lua a_gear: the landing gear (S02)
	std::vector<int> gears;                 // gear1, gear2 up to the first missing one (work.lua walks them with ipairs)
	std::vector<float> rotSpun, jetSpun; std::vector<char> rotSet, jetSet;   // loco.lua SpinTo: the last target per piece
	int wingL = -1, wingR = -1;
	float vmax = 0, washAgl = 0;
	std::vector<int> fans; std::vector<float> fanSpun; std::vector<char> fanSet;   // hover lift fans (loco.lua R5)
	int prop = -1, wakeP = -1;                        // ship propeller and wake piece (loco.lua R7)
	float propSpun = 0; char propSet = 0;
	float rockAmp = 0, hoverH = 0.5f;                 // ROCK[band] degrees; hover_h (PLACEHOLDER: loco.lua default 0.5)
	bool walksBack = false;   // the walk runs backwards when the unit backs up; from the definition, not saved
	bool transWant = false; float transP = 0, transDeg = 0, transTime = 4.2f;   // DESIGN: the transform pose's shared duration (Transform::DEFAULT_TIME); wanted folded, progress [0,1], fold degrees
	bool tilt = false; float tiltWant = 0, tiltDeg = 0; bool tiltDegSet = false, tiltStill = true;   // descriptor tilt=x:<deg>
	int layer = Y_LAND, wakes = 0, bubbles = 0;      // probes trail.wakes, trail.bubbles
	int base = -1;
	std::vector<int> wheels, legs, knees, feet;
	float plantFall = 0;   // descriptor plant_fall, elmos (derived like legs, not saved: re-read from the definition)
	std::vector<float> wside, wang, legOff, legAng, plantHip, kneeAng;   // plantHip/kneeAng: accumulated foot-plant rolls per leg
	float stride = 1, wr = 1, swing = 0, lift = 0, bob = 0, h = 4, bobMul = 1, cap = 0, bankRate = 1;   // PLACEHOLDER: value for a descriptor that gives none
	std::vector<Weapon> W;                     // by weapon number (1-based in Lua; index n-1)
	// state
	int lastFrame = 0, wakeAt = 0, idleTicks = 0, wakeTick = 0;
	bool first = true, sensed = false, sleeping = false, rollSentSet = false;
	float px = 0, py = 0, pz = 0, hd = 0, vs = 0, speed = 0, turn = 0, gh = 0, dt = 0.1f, t = 0;   // PLACEHOLDER: state before the first tick (dt: one 100 ms tick)
	bool ghSet = false, land = true, inAir = false;
	float vsPrev = 0, acc = 0, agl = 0, liftSpin = 0;
	float trailTk[N_TRAIL] = {-1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f};   // DESIGN: no trail yet
	float phase = 0, cycle = 0, rate = 0, sl = 0, sr = 0, pitch = 0, roll = 0, rollSent = 0, pitchSent = 0;
	bool tiltSet = false; float tiltX = 0, tiltZ = 0, tiltH = 0, tiltP = 0, tiltR = 0;
};

} // namespace KT1::Core::UnitAnim

#endif
