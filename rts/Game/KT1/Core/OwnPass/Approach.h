/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass, 03-024. One moving candidate from this frame's walk.

#pragma once

namespace KT1::Core::OwnPass {

struct Mover {
	int id, team;
	float mass, size, x, z, vx, vz;
	int mclass;

	bool Approaches(float lightX, float lightZ, float lightSize, float ahead, float margin) const
	{
		const float dx = lightX - x, dz = lightZ - z;
		if (vx * dx + vz * dz <= 0.0f)
			return false;
		const float dd = dx * dx + dz * dz;
		const float reach = size + lightSize + ahead;
		const float search = size + ahead + margin;
		return dd <= search * search && dd <= reach * reach;
	}
};

} // namespace KT1::Core::OwnPass
