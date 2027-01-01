/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "Game/KT1/Host/FarShots.h"

#include "Game/KT1/Core/ShotFollower/FarShots.h"
#include "Game/KT1/Draw/Decals/DecalSystem.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Rendering/SupComZoomLevel.h"

namespace KT1::FarShots {
namespace { bool drawable = false; }

void SetReady(bool ready) { drawable = ready; }

float Width() {
	const float factor = ZoomGates::DetailFactor("icons");   // as StrategicIcons/IconSet.cpp ReadParams
	return SupComZoomLevel::ViewWidth() * (factor > 0.0f ? 1.0f / factor : 1.0f);
}

bool On() { return drawable && Core::FarShots::On(Width(), SupComZoomLevel::MaxViewWidth()); }

bool SnowMap() { return Core::FarShots::Snow(KT1::FxDecals::Engine::MapBiome()); }

} // namespace KT1::FarShots
