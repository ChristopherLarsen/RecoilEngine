/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "ShadowCull.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Core/DrawHost/ShadowReach.h"
#include "Game/KT1/Host/AsyncView.h"
#include "Game/KT1/Host/PictureCuts.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/IWater.h"
#include "Rendering/Env/SkyLight.h"
#include "System/Config/ConfigHandler.h"
#include "System/float3.h"
#include "System/float4.h"

CONFIG(bool, KT1ShadowCull).defaultValue(true).description("Keep units and features out of the shadow map when their shadow can't fall into the picture.");
CONFIG(bool, KT1ShadowCullNear).defaultValue(false).description("With KT1ShadowCull: follow a shadow down to the lowest ground on its way, not of the whole map, so more of those that fall beside the picture are left out.");

namespace KT1::ShadowCull {

namespace {

// DESIGN: elmos around the view that still count. The shadow's soft edge, a reflection camera that is one frame old and the
// in-between pictures of a moving camera look past the exact view.
constexpr float MARGIN = 128.0f;
constexpr float GROUND_MARGIN = 16.0f;   // DESIGN: elmos; ground drawn coarser than its height data, and craters of this step

using Planes = std::array<std::array<float, 4>, CCamera::FRUSTUM_PLANE_CNT>;   // DESIGN: a normal and its offset

struct Frame {
	bool on = false, reflection = false, nearby = false, moving = false;
	Core::DrawHost::ShadowSweep sweep;
	Planes view{}, mirror{}, ahead{};   // ahead: where the display thread's pictures take the camera before the next shadow map
} frame;

// AutoCut: what is too small on screen casts no shadow
constexpr float LINES = 1080.0f;   // DESIGN: the picture height PictureCuts' sizes are given for
struct TooSmall {
	float share = 0.0f;   // radius over distance
	float3 eye;
} tooSmall;

Planes PlanesOf(const CCamera* cam) {
	Planes out{};
	for (uint32_t i = 0; i < out.size(); ++i) {
		const float4& p = cam->GetFrustumPlane(i);
		out[i] = {p.x, p.y, p.z, p.w};
	}
	return out;
}

bool Reaches(const Planes& planes, const float3& mid, float radius, float length) {
	return frame.sweep.Reaches(planes, static_cast<int>(planes.size()), mid.x, mid.y, mid.z, radius, length);
}

// no higher than the ground anywhere in the box; ground past the map's edge is as low as the edge's own patches
float LowestIn(float x0, float z0, float x1, float z1) {
	constexpr float PATCH = CReadMap::PATCH_SIZE * SQUARE_SIZE;
	const int wide = mapDims.mapx / CReadMap::PATCH_SIZE, deep = mapDims.mapy / CReadMap::PATCH_SIZE;
	const auto patch = [](float at, int count) { return static_cast<int>(std::clamp(at / PATCH, 0.0f, count - 1.0f)); };
	float lowest = readMap->GetCurrMaxHeight();
	for (int z = patch(z0, deep); z <= patch(z1, deep); ++z)
		for (int x = patch(x0, wide); x <= patch(x1, wide); ++x)
			lowest = std::min(lowest, readMap->GetUnsyncedHeightInfo(x, z).x);
	return lowest;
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
	frame.view = PlanesOf(CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER));
	frame.reflection = IWater::GetWater() != nullptr && IWater::GetWater()->CanDrawReflectionPass();
	if (frame.reflection) frame.mirror = PlanesOf(CCameraHandler::GetCamera(CCamera::CAMTYPE_UWREFL));
	const CCamera* ahead = AsyncView::Ahead();
	frame.moving = ahead != nullptr;
	if (frame.moving) frame.ahead = PlanesOf(ahead);
	frame.nearby = configHandler->GetBool("KT1ShadowCullNear");
	frame.on = true;
}

bool Skip(const float3& mid, float radius) {
	if (tooSmall.share > 0.0f && radius < tooSmall.share * mid.distance(tooSmall.eye)) return true;
	if (!frame.on) return false;
	const float wide = radius + MARGIN;
	// nearby: the margin widens the view, not the sweep as well
	const float length = frame.nearby ? frame.sweep.LengthOver(mid.x, mid.y, mid.z, radius + GROUND_MARGIN, LowestIn) : frame.sweep.Length(mid.y, wide);
	return !Reaches(frame.view, mid, wide, length) && !(frame.reflection && Reaches(frame.mirror, mid, wide, length)) &&
		!(frame.moving && Reaches(frame.ahead, mid, wide, length));
}

} // namespace KT1::ShadowCull
