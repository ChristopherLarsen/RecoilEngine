/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_UNIT_MATERIAL_WORLD_POSE_H
#define KT1_CORE_UNIT_MATERIAL_WORLD_POSE_H

#include <type_traits>

namespace KT1::Core::UnitMaterial {

// CSolidObject::UpdatePrevFrameTransform saves a unit's rotation and position with
// scale one. Its axes need not have exact length one. Decomposing the next frame
// would turn their rounding error into a scale change even on a stationary unit.
// ScaleWorld still applies the model scale to both samples. Features can have
// genuine matrix scale, so retain the full decomposition for them.
template<typename Unit, typename Object>
inline auto CurrentWorldPose(const Object* object) {
	using Pose = decltype(object->preFrameTra);
	if constexpr (std::is_same_v<Object, Unit>) {
		using Rotation = decltype(Pose::r);
		return Pose{Rotation::MakeFrom(object->GetTransformMatrix(true)), object->pos};
	} else {
		return Pose::FromMatrix(object->GetTransformMatrix(true));
	}
}

} // namespace KT1::Core::UnitMaterial
#endif
