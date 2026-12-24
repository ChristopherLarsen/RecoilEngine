/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: what the feature drawer keeps of a feature that went where the viewer has no vision (Core/DrawHost/GoneFeatures.h).
// The feature's object is freed at once and its address used again: nothing here points at it.

#ifndef KT1_DRAW_WORLDLOOKS_GONEFEATUREPICTURES_H
#define KT1_DRAW_WORLDLOOKS_GONEFEATUREPICTURES_H

#include <array>
#include <cstddef>
#include <cstdint>

#include "Game/KT1/Core/DrawHost/GoneFeatures.h"
#include "Game/KT1/Core/ViewSettings/ViewCullState.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/ModelsMemStorage.h"
#include "System/float3.h"

namespace KT1 {

struct GoneFeaturePicture {
	const S3DModel* model = nullptr;
	int texture = 0;
	ScopedTransformMemAlloc transforms;     // the feature's own: its place and its pose
	size_t uniforms = 0;                    // its own slot: a wreck's tint and layer
	uint16_t palette = 0;
	uint8_t drawFlag = 0;                   // of this drawn frame
	bool fades = false;
	bool inWater = false;                   // drawn in the refraction pass too
	float radius = 0.0f;
	float3 pos, midPos;
	Core::View::FeatureGate gate;
};

struct GoneFeatureLists {
	std::array<Core::DrawHost::GoneFeatures<GoneFeaturePicture>, MODELTYPE_CNT> of;   // by model type
	int step = -1, viewer = -1;             // of the last look at who sees the spots
};

} // namespace KT1

#endif
