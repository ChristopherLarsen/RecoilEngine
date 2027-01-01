/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the function-state parts of scripts/pm/work.lua Tick (ANM-004): door, activation, deploy, lights, cargo door,
// carried pose and landing gear, stepped where the Lua's Work.Tick ran: inside the unit's anim Loop tick (LUA-FREE S36). No engine
// include. The adapter reads the sim (built, operating, rules params, command, transporter) and the Lua passes what only it holds
// (the tick length, work active, a weapon aimed in the last 45 frames, the height above ground).
// Probes: door[1].open, activate.state, deploy.state, lights.on, cargo_door.open, unit.carried_pose, gear.down.

#ifndef KT1_CORE_UNITANIM_FUNCTION_H
#define KT1_CORE_UNITANIM_FUNCTION_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace KT1::Core::UnitAnim {

enum FuncPiece { FP_DOOR, FP_ACT, FP_DEP, FP_LAMP, FP_CDOOR, FP_GEAR1, FP_GEAR2 };
constexpr int N_FUNC_PIECE = 7;   // DESIGN: door1, act1, dep1, lamp1, cdoor, gear1, gear2
constexpr int N_FUNC_GEAR = 2;    // DESIGN: work.lua gear1, gear2
enum FuncOp { FUNC_MOVE, FUNC_TURN, FUNC_SHOW, FUNC_HIDE };
enum FuncOpen { FN_OPEN_NONE, FN_OPEN_ONCE, FN_OPEN_FUNCTION };   // work.lua a_open: none, opens_once, anything else

struct FuncCall {
	FuncOp op;
	int piece;        // FuncPiece
	int axis = 0;     // 0 x, 1 y, 2 z
	float dest = 0;
	float speed = 0;
};

// the descriptor's parts this unit has (work.lua D.a_*), fixed at Add
struct FuncSpec {
	int32_t open = FN_OPEN_NONE;
	bool actv = false, depl = false, lights = false, dock = false, wcyc = false, carrier = false, cpose = false, gear = false;
	float h = 0;   // the unit's height (X.h)
	float openS = 0;   // anim-open-clips: the unit's own seconds to open its door (descriptor a_open_s); 0: DOOR_S
};

// one tick's inputs
struct FuncIn {
	float dt = 0;
	bool built = false, operating = false;
	bool workActive = false, fnParam = false, aimed = false;   // the door's function test
	bool deployed = false, cargoOp = false, carried = false;
	float agl = 0;
	// 21-025: where the lamp is in its blink (0 to 1) and the share of each blink it is lit; 0 and 1 hold it steady
	float blinkAt = 0, blinkLit = 1;
};

struct FuncState {
	float doorOpen = 0, actv = 0, depl = 0;
	bool lights = false;
	int32_t cargo = 0, carried = 0, gearDown = 0;
};

namespace Function {
	constexpr float DOOR_S = 0.5f;      // PARITY: work.lua, seconds to open the door
	constexpr float ACTV_S = 0.6f;      // PARITY: work.lua, seconds to activate
	constexpr float DEPL_S = 0.8f;      // PARITY: work.lua, seconds to deploy
	constexpr float DOOR_LIFT = 0.3f;   // PARITY: work.lua, the door's travel as a share of the height (at least 1)
	constexpr float DOOR_SPEED = 8;     // PARITY: work.lua Move speed
	constexpr float ACT_TRAVEL = 1.2f;  // PARITY: work.lua act1 travel
	constexpr float ACT_SPEED = 4;      // PARITY: work.lua Move speed
	constexpr float DEP_ANGLE = 1.2f;   // PARITY: work.lua dep1 angle, radians
	constexpr float TURN_SPEED = 3;     // PARITY: work.lua dep1, cdoor and gear Turn speed
	constexpr float CDOOR_ANGLE = -1.3f;   // PARITY: work.lua cdoor angle, radians
	constexpr float GEAR_UP = -1.5f;    // PARITY: work.lua gear angle when up, radians
	constexpr float GEAR_TURN = 1.5f;   // DESIGN: the turn of a folding leg, radians: a model rises in the time its legs take
	constexpr float GEAR_LOW = 14;      // DESIGN: work.lua GEAR_LOW, the height below which the gear is down (elmos)

	// 22-029: the world indicator and the HUD light both require a finished
	// store whose team resources the viewer can read.
	inline bool ShowStorage(bool readAsAlly, bool beingBuilt, float progress) {
		return readAsAlly && !beingBuilt && progress >= 1.0f;
	}

	// PARITY: FactoryUnit and StorageManagerBrainComponent. Either resource strictly below 10%.
	// Only consume authorized, normalized samples. Invalid samples also reject NaN.
	inline bool FactoryStockLow(float mass, float power) {
		constexpr float LOW = 0.10f; // PARITY: low stock boundary
		return mass >= 0.0f && mass <= 1.0f && power >= 0.0f && power <= 1.0f && (mass < LOW || power < LOW);
	}

	// 21-025: at the slowest wake there are only three samples per blink.
	// Preserve a leading wink and, from half stock, a second lit sample.
	// A boundary at the previous wake was already sampled there.
	inline void CatchStorageWink(FuncIn& in, int phase, int elapsed, int period) {
		constexpr float HALF = 0.5f;   // DESIGN: protect the middle sample at half capacity
		const int edge = in.blinkLit >= HALF ? period / 3 : 0;   // DESIGN: first or second third
		if (phase - elapsed < edge) in.blinkAt = 0.0f;
	}

	// The indicator's top follows the fill level. Hide bars below the bottom of the gauge.
	struct Gauge { int visible; float offset; };
	inline Gauge StorageGauge(int count, float span, float stored, float capacity) {
		if (count <= 0 || capacity <= 0 || stored <= 0) return {0, -span};
		const float fraction = std::min(1.0f, stored / capacity);
		return {1 + static_cast<int>(fraction * (count - 1)), (fraction - 1.0f) * span};
	}

	// anim-open-clips: the door opens over the unit's own time (its open clip's length), else the shared default
	inline float OpenSeconds(const FuncSpec& d) { return d.openS > 0 ? d.openS : DOOR_S; }
	// the door's move speed: fast enough that the travel keeps up with the open time
	inline float DoorSpeed(float travel, float secs) { return std::max(DOOR_SPEED, travel / secs); }

	inline float Approach(float v, float target, float dt, float secs) {
		const float step = dt / secs;
		if (v < target) return std::min(target, v + step);
		return std::max(target, v - step);
	}

	// Required presentation preserves the shield call between these two parts of the Lua tick.
	inline void BeforeShield(FuncState& s, const FuncSpec& d, const FuncIn& in, std::vector<FuncCall>& out) {
		if (d.open != FN_OPEN_NONE) {
			float want = 0;
			if (d.open == FN_OPEN_ONCE) want = in.built ? 1 : 0;
			else want = (in.workActive || in.fnParam || in.aimed) ? 1 : 0;
			const float secs = OpenSeconds(d), travel = std::max(1.0f, d.h * DOOR_LIFT);
			s.doorOpen = Approach(s.doorOpen, want, in.dt, secs);
			out.push_back({FUNC_MOVE, FP_DOOR, 1, s.doorOpen * travel, DoorSpeed(travel, secs)});
		}
		if (d.actv) {
			s.actv = Approach(s.actv, in.operating ? 1 : 0, in.dt, ACTV_S);
			if (!d.wcyc) out.push_back({FUNC_MOVE, FP_ACT, 1, s.actv * ACT_TRAVEL, ACT_SPEED});
		}
		if (d.depl) {
			s.depl = Approach(s.depl, in.deployed ? 1 : 0, in.dt, DEPL_S);
			out.push_back({FUNC_TURN, FP_DEP, 0, -s.depl * DEP_ANGLE, TURN_SPEED});
		}
	}

	inline void AfterShield(FuncState& s, const FuncSpec& d, const FuncIn& in, std::vector<FuncCall>& out) {
		if (d.lights) {
			s.lights = in.built && (in.operating || d.dock);
			out.push_back({s.lights && in.blinkAt < in.blinkLit ? FUNC_SHOW : FUNC_HIDE, FP_LAMP});
		}
		if (d.carrier) {
			s.cargo = in.cargoOp ? 1 : 0;
			out.push_back({FUNC_TURN, FP_CDOOR, 0, in.cargoOp ? CDOOR_ANGLE : 0.0f, TURN_SPEED});
		}
		if (d.cpose) s.carried = in.carried ? 1 : 0;
		if (d.gear) {
			const bool down = in.agl < GEAR_LOW;
			s.gearDown = down ? 1 : 0;
			for (int k = 0; k < N_FUNC_GEAR; ++k) out.push_back({FUNC_TURN, FP_GEAR1 + k, 0, down ? 0.0f : GEAR_UP, TURN_SPEED});
		}
	}

	// The earlier optional Lua adapter invokes both parts together after its shield call.
	inline void Tick(FuncState& s, const FuncSpec& d, const FuncIn& in, std::vector<FuncCall>& out) {
		BeforeShield(s, d, in, out);
		AfterShield(s, d, in, out);
	}
} // namespace Function

// what the saved game keeps of one unit's function parts
struct FuncSaved {
	int32_t pieces[N_FUNC_PIECE] = {-1, -1, -1, -1, -1, -1, -1};
	FuncSpec d;
	FuncState s;
};

} // namespace KT1::Core::UnitAnim

#endif
