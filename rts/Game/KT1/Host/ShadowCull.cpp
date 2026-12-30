/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "ShadowCull.h"

#include <array>
#include <cstdint>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Core/DrawHost/ShadowReach.h"
#include "Game/KT1/Host/PictureCuts.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/IWater.h"
#include "Rendering/Env/SkyLight.h"
#include "System/Config/ConfigHandler.h"
#include "System/float3.h"
#include "System/float4.h"

CONFIG(bool, KT1ShadowCull).defaultValue(true).description("Keep units and features out of the shadow map when their shadow can't fall into the picture.");

namespace KT1::ShadowCull {

namespace {

// DESIGN: elmos around the view that still count. The shadow's soft edge, a reflection camera that is one frame old and the
// in-between pictures of a moving camera look past the exact view.
constexpr float MARGIN = 128.0f;

using Planes = std::array<std::array<float, 4>, CCamera::FRUSTUM_PLANE_CNT>;   // DESIGN: a normal and its offset

struct Frame {
	bool on = false, reflection = false;
	Core::DrawHost::ShadowSweep sweep;
	Planes view{}, mirror{};
} frame;

// AutoCut: what is too small on screen casts no shadow
constexpr float LINES = 1080.0f;   // DESIGN: the picture height PictureCuts' sizes are given for
struct TooSmall {
	float share = 0.0f;   // radius over distance
	float3 eye;
} tooSmall;

Planes PlanesOf(uint32_t cameraType) {
	const CCamera* cam = CCameraHandler::GetCamera(cameraType);
	Planes out{};
	for (uint32_t i = 0; i < out.size(); ++i) {
		const float4& p = cam->GetFrustumPlane(i);
		out[i] = {p.x, p.y, p.z, p.w};
	}
	return out;
}

bool Reaches(const Planes& planes, const float3& mid, float radius) {
	return frame.sweep.Reaches(planes, static_cast<int>(planes.size()), mid.x, mid.y, mid.z, radius);
}

} // namespace

void Begin() {
	frame = Frame{};
	const CCamera* player = CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER);
	// a radius r at distance d is r / (d * tanHalfFov) of the picture's height wide
	tooSmall.share = PictureCuts::Now().shadowMinPx / LINES * player->GetTanHalfFov();
	tooSmall.eye = player->GetPos();
	if (!configHandler->GetBool("KT1ShadowCull") || readMap == nullptr) return;
	const auto& sky = ISky::GetSky();
	if (sky == nullptr || sky->GetLight() == nullptr) return;
	const float4& sun = sky->GetLight()->GetLightDir();   // to the sun
	frame.sweep.dir[0] = -sun.x;
	frame.sweep.dir[1] = -sun.y;
	frame.sweep.dir[2] = -sun.z;
	frame.sweep.lowest = readMap->GetCurrMinHeight() - MARGIN;
	frame.sweep.farthest = readMap->GetBoundingRadius() * 2.0f;   // DESIGN: across the map
	frame.view = PlanesOf(CCamera::CAMTYPE_PLAYER);
	frame.reflection = IWater::GetWater() != nullptr && IWater::GetWater()->CanDrawReflectionPass();
	if (frame.reflection) frame.mirror = PlanesOf(CCamera::CAMTYPE_UWREFL);
	frame.on = true;
}

bool Skip(const float3& mid, float radius) {
	if (tooSmall.share > 0.0f && radius < tooSmall.share * mid.distance(tooSmall.eye)) return true;
	if (!frame.on) return false;
	const float wide = radius + MARGIN;
	return !Reaches(frame.view, mid, wide) && !(frame.reflection && Reaches(frame.mirror, mid, wide));
}

} // namespace KT1::ShadowCull
