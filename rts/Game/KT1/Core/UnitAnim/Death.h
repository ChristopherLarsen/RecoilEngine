/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the animation part of scripts/pm/death.lua Killed (ANM-005): the spins stop, M.Play poses the death by its
// class and variant over the death delay, and M.Throw throws a ground unit's pieces (LUA-FREE S36). No engine include.
// A native death throws none of its own pieces: loose chunks fly instead (Draw/FxBuild/Chunks.h).
// The Lua keeps the rest of Killed (the delay, the variant from the synced random, GG.DeathPose for the wreck, the wreck probe, the
// combat Killed and its Sleep) and hands this part the piece list in its own pairs order, the pieces to throw and the SFX flags.

#ifndef KT1_CORE_UNITANIM_DEATH_H
#define KT1_CORE_UNITANIM_DEATH_H

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace KT1::Core::UnitAnim {

enum DeathClass { DC_BURST, DC_CRASH, DC_TOPPLE, DC_COLLAPSE, DC_SINK };   // death.lua a_dclass (anything else plays as sink)
enum DeathOp { DTH_STOP_SPIN, DTH_EXPLODE, DTH_HIDE, DTH_TURN, DTH_MOVE };

struct DeathCall {
	DeathOp op;
	int32_t piece;     // engine piece number
	int axis = 0;      // 0 x, 1 y, 2 z
	float dest = 0;
	float speed = 0;   // DTH_STOP_SPIN: the deceleration
	int32_t flags = 0;   // DTH_EXPLODE
};

struct DeathIn {
	std::vector<int32_t> pieces;   // every piece, in the Lua's pairs(X.map) order
	std::vector<int32_t> thrown;   // M.Throw's pieces, in its order (empty when it does not run)
	int32_t cls = DC_BURST;
	int32_t variant = 0;
	float delay = 0;
	int32_t base = -1;   // X.base (-1: none)
	float h = 0;
	bool crit = true;    // CRIT_ON: the criteria effects are on (no shatter)
	int32_t shatterFlags = 0, throwFlags = 0;
	std::array<float, 3> down = {0, -1, 0};   // the world's down along the model's axes (ModelDown): a shot down aircraft has tumbled
	float depth = 0;     // sink over water: the drop to the sea floor below the unit, elmos (0: none, the pose drops SINK_DROP * h)
	int32_t attachedFlag = 0;
};

namespace Death {
	constexpr float STOP_DECEL = 5;      // PARITY: death.lua StopSpin deceleration
	constexpr float TOPPLE = 1.4f;       // PARITY: death.lua topple angle, radians
	constexpr float TOPPLE_DROP = 0.2f;  // PARITY: death.lua topple drop, share of the height
	constexpr float COLLAPSE_DROP = 0.7f;   // PARITY: death.lua collapse drop
	constexpr float COLLAPSE_TILT = 0.08f;  // PARITY: death.lua collapse tilt, radians
	constexpr float COLLAPSE_TILT_SPEED = 0.1f;   // PARITY: death.lua
	constexpr float SINK_TILT = 0.5f;    // PARITY: death.lua sink tilt, radians
	constexpr float SINK_DROP = 1.2f;    // PARITY: death.lua sink drop, share of the height
	constexpr float SINK_PER_SCALE_S = 4.0f;   // near the original: a sinking unit takes about 4 s per unit of scale
	constexpr float SINK_SCALE_MIN = 2.0f, SINK_SCALE_MAX = 7.0f;   // near the original: scale clamp, so 8-28 s
	constexpr float SCALE_PER_HEIGHT = 0.125f;   // DESIGN: scale from the unit's height in elmos (8 elmos per scale step)
	constexpr int ODD_VARIANT = 2;       // DESIGN: death.lua, even variants turn +, odd -
	constexpr int Z_VARIANT = 2;         // DESIGN: death.lua, variants from 2 turn about z

	// The engine's piece projectile flags (Sim/Projectiles/PieceProjectile.h; the script checks that they match)
	constexpr int32_t SHATTER = 1, FALL = 4, NO_TRAIL = 64, NO_HEAT = 128;
	constexpr int32_t SHATTER_FLAGS = SHATTER | NO_HEAT;
	constexpr int32_t THROW_FLAGS = FALL | NO_HEAT | NO_TRAIL;

	// how long the death plays: a sinking unit over water takes at least SINK_WATER_S
	// (02-077) the water sink scales with the unit: 4 s * clamp(scale, 2, 7)
	inline float SinkSeconds(float height) {
		const float s = height * SCALE_PER_HEIGHT;
		return SINK_PER_SCALE_S * (s < SINK_SCALE_MIN ? SINK_SCALE_MIN : (s > SINK_SCALE_MAX ? SINK_SCALE_MAX : s));
	}
	inline float Duration(int32_t cls, bool overWater, float delay, float height) {
		const float sink = SinkSeconds(height);
		return (cls == DC_SINK && overWater && delay < sink) ? sink : delay;
	}

	// (recheck 02-082 #2) PARITY: Unit.lua sinks every mobile non-structure unit that dies on the water layer, and AirUnit.lua a
	// plane that falls into it, so there it plays the sink whatever its own class
	inline int32_t ClassNow(int32_t cls, bool overWater, bool mobile) {
		return (overWater && mobile) ? static_cast<int32_t>(DC_SINK) : cls;
	}
	// (recheck 02-082 #1) PARITY: Unit.lua's sink runs until the hull reaches the sea floor, so over water the pose drops to
	// the floor; on land (no depth) it keeps death.lua's SINK_DROP share of the height
	inline float SinkDrop(float h, float depth) {
		return depth > 0 ? depth : h * SINK_DROP;
	}

	// the world's down along the model's own x, y and z, from the heights of the unit's right, up and front vectors. The model's x is
	// the unit's left (CSolidObject::ComposeMatrix)
	inline std::array<float, 3> ModelDown(float rightY, float upY, float frontY) { return {rightY, -upY, -frontY}; }

	inline void Play(const DeathIn& in, std::vector<DeathCall>& out) {
		for (const int32_t p : in.pieces) out.push_back({DTH_STOP_SPIN, p, 1, 0, STOP_DECEL});
		const float sign = (in.variant % ODD_VARIANT == 0) ? 1.0f : -1.0f;
		const int axis = (in.variant >= Z_VARIANT) ? 2 : 0;
		const int32_t b = in.base;
		const float h = in.h, delay = in.delay;
		switch (in.cls) {
			case DC_BURST: case DC_CRASH:
				for (const int32_t p : in.pieces) {
					if (!in.crit) out.push_back({DTH_EXPLODE, p, 0, 0, 0, in.shatterFlags});
					out.push_back({DTH_HIDE, p});
				}
				break;
			case DC_TOPPLE:
				if (b >= 0) { out.push_back({DTH_TURN, b, axis, sign * TOPPLE, TOPPLE / delay}); out.push_back({DTH_MOVE, b, 1, -h * TOPPLE_DROP, h * TOPPLE_DROP / delay}); }
				break;
			case DC_COLLAPSE:
				if (b >= 0) { out.push_back({DTH_MOVE, b, 1, -h * COLLAPSE_DROP, h * COLLAPSE_DROP / delay}); out.push_back({DTH_TURN, b, 2, sign * COLLAPSE_TILT, COLLAPSE_TILT_SPEED}); }
				break;
			default: {   // sink
				const float drop = SinkDrop(h, in.depth);
				if (b >= 0) { out.push_back({DTH_TURN, b, 2, sign * SINK_TILT, SINK_TILT / delay}); }
				for (int k = 0; b >= 0 && k < 3; ++k) {   // DESIGN: three axes
					const float way = in.down[k] * drop;
					if (way != 0) out.push_back({DTH_MOVE, b, k, way, std::fabs(way) / delay});
				}
				break;
			}
		}
		for (const int32_t p : in.thrown) {
			// Keep the scheduled pose visible for the death delay. The projectile
			// is still created in its original order, but never draws a second body.
			const bool attached = b >= 0 && p == b && (in.cls == DC_TOPPLE || in.cls == DC_COLLAPSE);
			out.push_back({DTH_EXPLODE, p, 0, 0, 0, in.throwFlags | (attached ? in.attachedFlag : 0)});
			if (!attached) out.push_back({DTH_HIDE, p});
		}
	}
} // namespace Death

} // namespace KT1::Core::UnitAnim

#endif
