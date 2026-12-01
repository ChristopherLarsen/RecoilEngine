/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The final geometric predicate of Spring.GetUnitsInSphere. The host supplies a readable midpoint.

#ifndef KT1_CORE_UNIT_SPHERE_H
#define KT1_CORE_UNIT_SPHERE_H

namespace KT1 {

template<typename Point>
bool WithinUnitSphere(const Point& centre, const Point& midpoint, float radiusSquared) {
	const float dx = midpoint.x - centre.x;
	const float dy = midpoint.y - centre.y;
	const float dz = midpoint.z - centre.z;
	return dx * dx + dy * dy + dz * dz <= radiusSquared;
}

} // namespace KT1

#endif
