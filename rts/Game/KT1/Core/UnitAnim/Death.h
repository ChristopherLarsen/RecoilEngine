/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the animation part of scripts/pm/death.lua Killed (ANM-005): the spins stop, M.Play poses the death by its
// class and variant over the death delay, and M.Throw throws a ground unit's pieces (LUA-FREE S36). No engine include.
// The Lua keeps the rest of Killed (the delay, the variant from the synced random, GG.DeathPose for the wreck, the wreck probe, the
// combat Killed and its Sleep) and hands this part the piece list in its own pairs order, the pieces to throw and the SFX flags.

#ifndef KT1_CORE_UNITANIM_DEATH_H
#define KT1_CORE_UNITANIM_DEATH_H

#include <algorithm>
#include <cstdint>
#include <string>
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

	// DESIGN: docs/fx/UNIT-FX.md, how many pieces a ground unit's death throws, by its longest side in elmos
	inline int ThrowCount(float side) {
		constexpr float SMALL = 10, MEDIUM = 22, LARGE = 44;
		return side < SMALL ? 1 : (side < MEDIUM ? 2 : (side < LARGE ? 3 : 5));
	}
	// (DS-000141) the pieces a death throws: turret and barrel pieces first, then legs and arms, then any other, each kind by
	// name; never the base. Only a unit that topples or collapses throws: a burst or a crash shatters, a sinking one stays whole.
	// `names` is indexed by piece number.
	inline std::vector<int32_t> Thrown(int32_t cls, const std::vector<std::string>& names, int32_t base, float side) {
		static constexpr const char* ORDER[] = {"turret", "barrel", "gun", "leg", "arm", "sole", "foot", "track", "wheel"};
		constexpr int KINDS = sizeof(ORDER) / sizeof(ORDER[0]);
		std::vector<int32_t> out;
		if (cls != DC_TOPPLE && cls != DC_COLLAPSE) return out;
		const auto rank = [&names](int32_t p) {
			std::string lower = names[p];
			for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
			int kind = 0;
			while (kind < KINDS && lower.find(ORDER[kind]) == std::string::npos) ++kind;
			return kind;
		};
		for (int32_t p = 0; p < static_cast<int32_t>(names.size()); ++p) {
			if (p != base && names[p] != "base") out.push_back(p);
		}
		std::sort(out.begin(), out.end(), [&](int32_t a, int32_t b) {
			const int ra = rank(a), rb = rank(b);
			if (ra != rb) return ra < rb;
			return names[a] != names[b] ? names[a] < names[b] : a < b;
		});
		const size_t most = static_cast<size_t>(ThrowCount(side));
		if (out.size() > most) out.resize(most);
		return out;
	}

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

	// (recheck 02-082 #2) PARITY: Unit.lua sinks every mobile non-structure unit that dies on the water layer, and a hover or
	// floating-amphibious unit takes that layer over water, so over water it plays the sink whatever its own class
	inline int32_t ClassNow(int32_t cls, bool overWater, bool floats) {
		return (overWater && floats) ? static_cast<int32_t>(DC_SINK) : cls;
	}
	// (recheck 02-082 #1) PARITY: Unit.lua's sink runs until the hull reaches the sea floor, so over water the pose drops to
	// the floor; on land (no depth) it keeps death.lua's SINK_DROP share of the height
	inline float SinkDrop(float h, float depth) {
		return depth > 0 ? depth : h * SINK_DROP;
	}
	// (recheck 02-082 #1) the hull is held until its wreck is due on the sea floor (Unit.lua makes the wreck as the sinking
	// hull is removed, never after it)
	inline float HoldSeconds(float wait, bool sinksOverWater, float wreckDue) {
		return (sinksOverWater && wreckDue > wait) ? wreckDue : wait;
	}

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
				if (b >= 0) { out.push_back({DTH_TURN, b, 2, sign * SINK_TILT, SINK_TILT / delay}); out.push_back({DTH_MOVE, b, 1, -drop, drop / delay}); }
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
