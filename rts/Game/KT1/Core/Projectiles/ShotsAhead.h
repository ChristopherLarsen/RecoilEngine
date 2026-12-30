/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 shot test cost: which shots have nothing to hit this step is found on all threads before the shots take their turns. A hit
// may put something new in a later shot's way, so while the turns run, each solid or shield that is moved, turned, reshaped or
// filed is noted here, and a shot near one of them is tested again in its turn. Engine-free.

#ifndef KT1_CORE_PROJECTILES_SHOTS_AHEAD_H
#define KT1_CORE_PROJECTILES_SHOTS_AHEAD_H

#include <vector>

namespace KT1::Core::Projectiles {

class PlacedNear {
public:
	static constexpr size_t MOST = 64;   // DESIGN: with more changes than this every shot is tested in its turn

	void Begin() { placed.clear(); all = false; shuffled = false; watching = true; }
	void End() { watching = false; }
	bool Watching() const { return watching; }

	// something whose parts all lie within reach of (x, z) was put there
	void Note(float x, float z, float reach) {
		if (!watching || all)
			return;
		// the hits of a step often change one thing several times
		if (!placed.empty() && placed.back().x == x && placed.back().z == z && placed.back().reach >= reach)
			return;
		if (placed.size() >= MOST) {
			all = true;
			return;
		}
		placed.push_back({x, z, reach});
	}

	// something was taken out of the field: what was listed as near a shot may be gone, or listed in another order
	void Shuffled() { if (watching) shuffled = true; }
	bool ListsHold() const { return !shuffled; }

	// may anything noted be within radius of (x, z)? DESIGN: 1e-3 of the reach and 2 elmos more, as HullFar
	bool Any(float x, float z, float radius) const {
		if (all)
			return true;
		for (const Circle& c : placed) {
			const float reach = (radius + c.reach) * 1.001f + 2.0f, dx = x - c.x, dz = z - c.z;
			if (!(dx * dx + dz * dz >= reach * reach))
				return true;
		}
		return false;
	}

private:
	struct Circle { float x, z, reach; };
	std::vector<Circle> placed;
	bool all = false;
	bool shuffled = false;
	bool watching = false;
};

inline PlacedNear placedNear;   // the shots' turns are serial: nothing is noted from another thread while it watches

} // namespace KT1::Core::Projectiles

#endif
