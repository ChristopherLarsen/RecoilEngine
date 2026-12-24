/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the work block of scripts/pm/work.lua Tick (ANM-003): the work state (active while the target's progress moves,
// paused while held and still, idle with none), the arm facing the work (or the fixed arm's weave, or back to rest), the pad build's
// product (visible fraction, turn, release) and the work-cycle spin, stepped where the Lua's Work.Tick ran (LUA-FREE S36). No engine
// include: the adapter answers what the sim holds and passes the angles it computes with the engine's Lua maths.

#ifndef KT1_CORE_UNITANIM_WORK_H
#define KT1_CORE_UNITANIM_WORK_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::UnitAnim {

enum WorkStateKind { WK_IDLE, WK_ACTIVE, WK_PAUSED };
constexpr int N_WORK_STATE = 3;   // DESIGN: idle, active, paused

// what the Lua kept on X between ticks for the work block
struct WorkTrack {
	bool hasKey = false;      // X.lastKey ~= nil
	float key = 0;            // a unit or feature id, or an area order's x (a float, as the Lua keeps it)
	bool hasVal = false;      // X.lastVal ~= nil
	float val = 0;
	bool hasChange = false;   // X.lastChange ~= nil
	float lastChange = 0;
	bool armWas = false;      // X.armWas
	bool hasProduct = false;  // X.lastProduct ~= nil
	int32_t product = 0;
	bool hasRel = false;      // X.relT0 ~= nil
	float relT0 = 0;          // a frame (from the frame or the anm_release rules param)
	bool hasLastRel = false;  // X.lastRel ~= nil
	float lastRel = 0;
	float prodYaw = 0;        // X.prodYaw (radians)
	// probes
	int32_t state = WK_IDLE;
	bool hasTarget = false;
	int32_t target = 0;
	float visible = 0;        // product.visible_fraction
	float yawDeg = 0;         // product.yaw
};

namespace Work {
	constexpr float ACTIVE_S = 0.35f;     // PARITY: work.lua, progress within this many seconds counts as active
	constexpr float NO_CHANGE = -10;      // PARITY: work.lua (X.lastChange or -10)
	constexpr float BUILD_POWER_EPS = 0.001f;   // PARITY: work.lua, build power above this counts as moving

	// work.lua WorkState after the holding test: holding (a target held), key (its id), hasVal/val (its progress value), bp (the build
	// power, read when the value is unknown), now (X.t)
	// keyNil: the held key is nil (a capture or repair order without a target), equal to a nil last key as in the Lua
	inline int Step(WorkTrack& w, bool holding, bool keyNil, float key, bool hasVal, float val, float bp, float now) {
		if (!holding) { w.hasKey = false; w.hasVal = false; w.hasChange = false; return WK_IDLE; }
		const bool same = keyNil ? !w.hasKey : (w.hasKey && w.key == key);
		if (!same) {
			w.hasKey = !keyNil; w.key = key; w.hasVal = hasVal; w.val = val; w.hasChange = true; w.lastChange = now;   // a new target counts as moving
		} else if (hasVal) {
			// A queued repair can initially supply an id but no progress.
			// Sample the first reading without counting it as a change.
			if (w.hasVal && val != w.val) { w.hasChange = true; w.lastChange = now; }
			w.hasVal = true; w.val = val;
		} else {
			w.hasVal = false;
			if (bp > BUILD_POWER_EPS) { w.hasChange = true; w.lastChange = now; }
		}
		return (now - (w.hasChange ? w.lastChange : NO_CHANGE) < ACTIVE_S) ? WK_ACTIVE : WK_PAUSED;
	}

	constexpr float PSPIN_DEG_S = 50;       // PARITY: work.lua rad(50) per second, the product's turn
	constexpr float RELEASE_ARM = -0.9f;    // PARITY: work.lua, the arm's release angle
	inline bool ReleaseActive(WorkTrack& w, float frame, float hold) {
		if (w.hasProduct || frame >= w.relT0 + hold) w.hasRel = false;
		return w.hasRel;
	}
	constexpr float RELEASE_ARM_SPEED = 4;  // PARITY: work.lua
	// Aim both arms at the work, sweeping in opposite phases when the cycle is active.
	struct ArmAngles { float yaw, pitch, secondYaw, secondPitch; };
	constexpr float ARM_PI = 3.14159265358979f;
	constexpr float AIM_TOLERANCE = ARM_PI / 36;   // ANM-003 R2: five degrees
	constexpr float TRACK_WEAVE_DEG = 4;          // plus half as much lift remains within the cone
	struct ArmLimits { float yaw = ARM_PI, pitch = ARM_PI * 0.5f; };
	// DESIGN: both mechanical stops on the Hatchery crane are five degrees
	// from the authored pose. Keep a tighter configured stop if one is present.
	inline ArmLimits HatcheryLimits(ArmLimits configured = {}) {
		constexpr float stop = 5.0f * ARM_PI / 180.0f;
		return {std::min(configured.yaw, stop), std::min(configured.pitch, stop)};
	}
	// an arm with narrow stops keeps room for its sweep: aimed past a stop (the pad's centre lies in no direction), it would stand still
	inline float SweepBase(float v, float sweep, float stop) {
		const float room = std::max(0.0f, stop - sweep);
		return std::clamp(v, -room, room);
	}
	inline ArmAngles ArmPose(float yaw, float pitch, float sweep, float lift, ArmLimits limit = {}) {
		const auto turn = [limit](float v) {
			if (limit.yaw >= ARM_PI) return v;   // continuous rotation across the rear seam
			return std::clamp(v, -limit.yaw, limit.yaw);
		};
		return {turn(yaw + sweep), std::clamp(pitch + lift, -limit.pitch, limit.pitch),
			turn(yaw - sweep), std::clamp(pitch - lift, -limit.pitch, limit.pitch)};
	}
	inline bool ArmAligned(float yawError, float pitchError) {
		return yawError * yawError + pitchError * pitchError < AIM_TOLERANCE * AIM_TOLERANCE;
	}
	constexpr float ARM_SPEED = 6;          // PARITY: work.lua, the arm's Turn speed toward the work
	constexpr float ARM_REST_SPEED = 2;     // PARITY: work.lua, back to rest
	constexpr float ARM_FIX_SPEED = 1;      // PARITY: work.lua, the fixed arm
	constexpr float ARM_TOP = 0.7f;         // PARITY: work.lua, the arm's pivot at oy + h * 0.7
	constexpr float WEAVE_RATE = 0.05f;     // PARITY: work.lua sin(frame * 0.05), radians a step of 30 a second
	constexpr float WEAVE_DEG = 8, FIX_NEUTRAL_DEG = -45;   // PARITY: work.lua rad(8), rad(-45)
	constexpr float WCYC_SPEED = 3, WCYC_ACCEL = 4, WCYC_STOP = 3;   // PARITY: work.lua Spin(act, y, 3, 4) / StopSpin(act, y, 3)
	// anim-open-clips: a unit's own build cycle in seconds (descriptor a_build_s, its build clip's length); 0: the shared rates
	inline float WeaveRate(float buildS, float fps) { return buildS > 0 ? 2 * ARM_PI / (buildS * fps) : PerStep::Speed(WEAVE_RATE, static_cast<int32_t>(fps)); }   // DESIGN: a full turn
	inline float CycleSpeed(float buildS) { return buildS > 0 ? 2 * ARM_PI / buildS : WCYC_SPEED; }                      // DESIGN: a full turn
} // namespace Work

// what the saved game keeps of one unit's work block: its pieces (-1: none), its descriptor parts and the track
enum WorkKind { WKD_NONE, WKD_DOCK, WKD_PAD, WKD_OTHER };   // work.lua D.a_work: none, dock_service, pad_build, any other
struct WorkSaved {
	int32_t armYaw = -1, arm = -1, act = -1;
	int32_t kind = WKD_NONE;
	bool armfix = false, prel = false, pspin = false, wcyc = false;
	float h = 0;
	WorkTrack w;
};

} // namespace KT1::Core::UnitAnim

#endif
