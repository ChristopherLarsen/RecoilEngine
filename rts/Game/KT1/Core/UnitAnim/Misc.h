/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: more parts of scripts/pm/work.lua Tick, stepped where the Lua's Work.Tick ran (LUA-FREE S36). No engine include.
//   Upgrade (ANM-003 R6): the upgrade piece rises with the upgrade's progress; probe upgrade.progress.
//   Sensor (ANM-004): the sensor spins or sweeps while the parts run; probe sensor.spin ("on" / "off").
//   Spinners: the other spinners run while the parts run, issued on a change only.
//   PartsRun: what stops a unit's moving parts, by what the unit is.
//   Cranes (T1-AIRPAD-A): one crane per pad slot turns out over a busy slot and weaves.
// The adapter reads the sim and passes the sines it computes with the engine's Lua maths (math::sin), so the poses are the Lua's.

#ifndef KT1_CORE_UNITANIM_MISC_H
#define KT1_CORE_UNITANIM_MISC_H

#include <cstdint>
#include <vector>

namespace KT1::Core::UnitAnim {

enum MiscOp { MSC_MOVE, MSC_TURN, MSC_SPIN, MSC_STOP_SPIN };

struct MiscCall {
	MiscOp op;
	int32_t piece;   // engine piece number
	int axis = 0;    // 0 x, 1 y, 2 z
	float dest = 0;  // MSC_MOVE, MSC_TURN: the target; MSC_SPIN: the speed (rad/s)
	float speed = 0; // MSC_MOVE, MSC_TURN: the speed; MSC_SPIN, MSC_STOP_SPIN: the acceleration
};

namespace Misc {
	constexpr float UPG_SHARE = 0.5f;    // PARITY: work.lua, the upgrade piece rises progress * h * 0.5
	constexpr float UPG_SPEED = 8;       // PARITY: work.lua Move speed
	constexpr float SPIN_ACCEL = 2;      // PARITY: work.lua Spin / StopSpin acceleration of the sensor and the spinners
	constexpr float SWEEP_SPEED = 3;     // PARITY: work.lua sweep Turn speed
	constexpr int N_CRANE = 4;           // DESIGN: work.lua dock cranes arm_yaw1..4
	// KT1 lint: allow frame-literal a turn speed in degrees per second (work.lua rad(30)), not a frame count
	constexpr float CRANE_YAW_SPEED_DEG = 24, CRANE_ARM_SPEED_DEG = 30;   // PARITY: work.lua rad(24), rad(30)
	constexpr float CRANE_OUT_DEG = -48, CRANE_WEAVE_DEG = 6, CRANE_DROOP_DEG = 12;   // PARITY: work.lua rad(-48), rad(6), rad(12)

	// upgrade: Move(upg, y, prog * h * 0.5, 8)
	// 22-006: ordinary factory products do not advance their producer's upgrade.
	inline float UpgradeProgress(bool underConstruction, float ownBuild, float upgrade) {
		return underConstruction ? ownBuild : upgrade;
	}

	inline void Upgrade(int32_t upg, float prog, float h, std::vector<MiscCall>& out) {
		if (upg >= 0) out.push_back({MSC_MOVE, upg, 1, prog * h * UPG_SHARE, UPG_SPEED});
	}

	// What stops a unit's moving parts. Plain: built, switched on and its upkeep paid (a mass fabricator too: the original
	// pauses it when energy runs out). The others are structures:
	//   Extractor: the production switch alone, an energy stall leaves it running; some factions' also stop to upgrade.
	//     PARITY: lua/sim/units/MassCollectionUnit.lua, UEB1103, UAB1103, XSB1103 OnStartBuild (CMassCollectionUnit has none)
	//   Shield: while the shield is up (a collapse stops it too). PARITY: the shield structures' OnShieldDisabled
	//   Intel: its switch, and energy (a depleted store too). PARITY: lua/defaultcomponents.lua:63 OnEnergyDepleted
	enum class Parts : uint8_t { Plain, Extractor, Shield, Intel };
	struct PartsFacts {
		bool built = true, activated = true;
		bool operating = true;    // Plain
		bool switchedOn = true;   // Extractor, Intel
		bool upgrading = false;   // Extractor
		bool shieldUp = false;    // Shield
		bool starved = false;     // Intel: no upkeep share, or the store depleted
	};
	inline bool PartsRun(Parts kind, const PartsFacts& f, bool stopsInUpgrade) {
		if (!f.built) return false;
		switch (kind) {
			case Parts::Extractor: return f.activated && f.switchedOn && !(stopsInUpgrade && f.upgrading);
			case Parts::Shield: return f.shieldUp;
			case Parts::Intel: return f.activated && f.switchedOn && !f.starved;
			default: return f.operating;
		}
	}

	// sensor: spin mode spins at spinRad while on, stops when off; any other mode sweeps to sweepAngle while on
	inline void Sensor(int32_t sp, bool spinMode, bool on, float spinRad, float sweepAngle, std::vector<MiscCall>& out) {
		if (sp < 0) return;
		if (spinMode) {
			if (on) out.push_back({MSC_SPIN, sp, 1, spinRad, SPIN_ACCEL}); else out.push_back({MSC_STOP_SPIN, sp, 1, 0, SPIN_ACCEL});
		} else if (on) {
			out.push_back({MSC_TURN, sp, 1, sweepAngle, SWEEP_SPEED});
		}
	}

	// spinners: on a change of on (state -1 at first: always), each piece spins at its rate or stops
	inline void Spinners(int32_t& state, bool on, const std::vector<int32_t>& pieces, const std::vector<int32_t>& axes,
	                     const std::vector<float>& rads, std::vector<MiscCall>& out) {
		const int32_t now = on ? 1 : 0;
		if (now == state) return;
		state = now;
		for (size_t i = 0; i < pieces.size(); ++i) {
			if (pieces[i] < 0) continue;
			if (on) out.push_back({MSC_SPIN, pieces[i], axes[i], rads[i], SPIN_ACCEL}); else out.push_back({MSC_STOP_SPIN, pieces[i], axes[i], 0, SPIN_ACCEL});
		}
	}

	// cranes: yaw[k], arm[k] (both present or skipped), busy bit k; rad() values from the adapter (the engine's math.rad)
	struct CraneRad { float out, weaveAmp, droop, yawSpeed, armSpeed; };
	// Where a crane of this model goes: the turn that brings it over its pad, and the axis and sign that lower its arm.
	struct CraneWay { float out; int axis; float down; };
	// (armX, armZ): which way the arm reaches at rest; (padX, padZ): where the pad is, both seen from the crane's own pivot.
	// atan2 is the adapter's. A positive turn about y takes a piece from +z towards +x (CMatrix44f::RotateY of minus
	// the turn), one about x lowers +z, one about z raises +x.
	template<class Atan2>
	CraneWay WayOf(float armX, float armZ, float padX, float padZ, Atan2 atan2) {
		constexpr float PI = 3.14159265f;   // DESIGN: math constant
		float out = atan2(padX, padZ) - atan2(armX, armZ);
		if (out > PI) out -= 2 * PI;
		if (out < -PI) out += 2 * PI;
		const bool across = armX * armX > armZ * armZ;
		return {out, across ? 2 : 0, across ? (armX > 0 ? -1.0f : 1.0f) : (armZ > 0 ? 1.0f : -1.0f)};
	}
	inline void Cranes(const int32_t yaw[N_CRANE], const int32_t arm[N_CRANE], uint32_t busy, float weaveSin, const CraneRad& r,
	                   std::vector<MiscCall>& out, const CraneWay* ways = nullptr) {
		for (int k = 0; k < N_CRANE; ++k) {
			if (yaw[k] < 0 || arm[k] < 0) continue;
			const bool on = (busy >> k) & 1u;
			const float weave = on ? r.weaveAmp * weaveSin : 0.0f;
			out.push_back({MSC_TURN, yaw[k], 1, on ? ((ways != nullptr ? ways[k].out : r.out) + weave) : 0.0f, r.yawSpeed});
			const float droop = on ? r.droop : 0.0f;
			if (ways != nullptr) out.push_back({MSC_TURN, arm[k], ways[k].axis, ways[k].down * droop, r.armSpeed});
			else if (k == 0) out.push_back({MSC_TURN, arm[k], 0, droop, r.armSpeed});
			else if (k == 2) out.push_back({MSC_TURN, arm[k], 0, -droop, r.armSpeed});
			else if (k == 1) out.push_back({MSC_TURN, arm[k], 2, -droop, r.armSpeed});
			else out.push_back({MSC_TURN, arm[k], 2, droop, r.armSpeed});
		}
	}
} // namespace Misc

// one unit's spinner state; not saved: after a load the Lua adds the unit again and the spinners are issued once more
struct MiscSaved {
	int32_t spinState = -1;
};

} // namespace KT1::Core::UnitAnim

#endif
