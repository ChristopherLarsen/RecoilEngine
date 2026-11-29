/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Water by zoom (RND-004 reflections, the far cut, the mode and texture guards) and the ground look by camera height.

#include "ViewWorld.h"

#include <string>
#include <utility>

#include "Map/BaseGroundDrawer.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/IWater.h"
#include "Rendering/Env/MapRendering.h"
#include "Rendering/Env/WaterRendering.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

namespace KT1::ViewSet {

namespace View = Core::View;

namespace {

constexpr float FOV_NO_ZOOM = 45.0f;   // DESIGN: degrees, as gfx_zoomswitch took for a camera without a zoom distance

int WaterMode() { return static_cast<int>(IWater::GetWater()->GetID()); }

// a changed water parameter takes effect by building the renderer again, as Spring.SetWaterParams did
void ReloadWater() {
	const int mode = WaterMode();
	IWater::KillWater();
	IWater::SetWater(mode);
	waterRendering->SetUpdated();
}

bool Exists(const std::string& path) { return CFileHandler::FileExists(path, SPRING_VFS_ALL); }

} // namespace

// a missing water texture is logged and swapped for the engine's base one, so the water never turns a flat colour
void ViewWorld::CheckWaterTextures() {   // water_guard=0 turns off the mode guard only, as the widgets read it
	const View::WaterConfig& w = Shared().config.water;
	const std::pair<std::string*, const std::string*> textures[] = {
		{&waterRendering->normalTexture, &w.base_normal},
		{&waterRendering->foamTexture, &w.base_foam},
		{&waterRendering->texture, &w.base_ocean},
	};
	int missing = 0, swapped = 0;
	for (const auto& [name, base] : textures) {
		if (!Exists(*base)) {
			LOG("[WATER] missing %s", base->c_str());
			++missing;
		}
		if (name->empty() || Exists(*name) || Exists("maps/" + *name)) continue;
		LOG("[WATER] missing %s", name->c_str());
		*name = *base;
		++missing;
		++swapped;
	}
	if (missing == 0) LOG("[WATER] ok: water textures found");
	if (swapped > 0) {
		ReloadWater();
		LOG("[WATER] base textures used for the missing ones");
	}
}

void ViewWorld::SetReflection(float s) {
	// the fresnel terms carry the fade; reflectionStrength lets the engine skip the pass at 0
	if (haveWaterBase) {
		waterRendering->fresnelMin = fresnelMin * s;
		waterRendering->fresnelMax = fresnelMax * s;
	}
	waterRendering->reflectionStrength = s;
	ReloadWater();
}

void ViewWorld::UpdateReflection(const ViewNow& now) {
	if (!haveWaterBase) {
		haveWaterBase = true;
		fresnelMin = waterRendering->fresnelMin;
		fresnelMax = waterRendering->fresnelMax;
	}
	const View::ZoomSwitchConfig& z = Shared().config.zoom_switch;
	const float value = configHandler->IsSet(z.setting) ? static_cast<float>(configHandler->GetInt(z.setting)) : z.default_level;
	const float fov = now.zoomDist >= 0.0f ? now.fov : FOV_NO_ZOOM;
	const float s = View::ReflectionStrength(z, now.dist, View::ZoomSwitchLevel(z, value), now.viewH, fov);
	if (s == Shared().scene.reflection) return;
	// a change builds the water renderer again: at most one in step_s, as the widget's passes; a later frame takes it up
	const spring_time t = spring_gettime();
	if (reflected && (t - reflectedAt).toSecsf() < z.step_s) return;
	reflected = true;
	reflectedAt = t;
	Shared().scene.reflection = s;
	SetReflection(s);
}

void ViewWorld::UpdateWater() {
	const View::WaterConfig& w = Shared().config.water;
	// dynamic water hangs the engine when the camera is far out: checked every frame, whoever chose it
	const int safe = opt.waterGuard ? View::GuardWaterMode(w, WaterMode()) : View::NO_WATER_MODE;
	if (safe != View::NO_WATER_MODE) {
		IWater::SetWater(safe);
		if (configHandler->IsSet(w.safe_setting) && configHandler->GetString(w.safe_setting) == std::to_string(w.dynamic_mode))
			configHandler->SetString(w.safe_setting, std::to_string(safe));
		LOG("[WATER] mode %d switched to %d (dynamic water can hang the engine)", w.dynamic_mode, safe);
	}
	if (opt.frontend || !(w.far_cut || opt.waterFar)) return;
	const int level = Shared().view.level;
	const int mode = View::FarWaterMode(Shared().scene, w, level, WaterMode());
	if (mode == View::NO_WATER_MODE) return;
	LOG("[WATER] far cut: mode %d to %d at L%d", WaterMode(), mode, level);
	IWater::SetWater(mode);
}

void ViewWorld::RestoreWater() {
	View::SceneState& scene = Shared().scene;
	if (scene.wantedWater != View::NO_WATER_MODE && WaterMode() == Shared().config.water.basic_mode)
		IWater::SetWater(scene.wantedWater);
	scene.wantedWater = View::NO_WATER_MODE;
	scene.waterFar = false;
}

void ViewWorld::EndGame() {
	View::SceneState& scene = Shared().scene;
	if (scene.reflection != 1.0f) {          // a global the next game's water would start from; no renderer is rebuilt here
		if (haveWaterBase) {
			waterRendering->fresnelMin = fresnelMin;
			waterRendering->fresnelMax = fresnelMax;
		}
		waterRendering->reflectionStrength = 1.0f;
		scene.reflection = 1.0f;
	}
	// the far cut wrote the basic mode into the player's setting
	if (scene.wantedWater != View::NO_WATER_MODE) configHandler->Set("Water", scene.wantedWater);
	scene.wantedWater = View::NO_WATER_MODE;
}

void ViewWorld::WriteLook(float far, float near) {
	const View::GroundLook l = View::ApplyLook(Shared().config.ground_look, lookBase, far, near);
	mapRendering->splatTexMults = float4(l.splat[0], l.splat[1], l.splat[2], l.splat[3]);
	readMap->GetGroundDrawer()->UpdateRenderState();
	// the sun is not written: the widget never could (it read it through a call the engine lacks), so a later sun
	// change stays
}

void ViewWorld::UpdateLook(const ViewNow& now) {
	const View::GroundLookConfig& c = Shared().config.ground_look;
	if (!haveLookBase) {
		haveLookBase = true;
		// as the Lua behaved: it asked for the map's strengths through a call the engine lacks, so it always wrote these
		for (int i = 0; i < 4; ++i) lookBase.splat[i] = c.splat_default[i];   // DESIGN: four detail layers
	}
	View::SceneState& scene = Shared().scene;
	const float far = View::LookFar(c, now.lookHeight), near = View::LookNear(c, now.lookHeight);
	if (!View::LookMoved(scene, c, far, near)) return;
	scene.lookFar = far;
	scene.lookNear = near;
	WriteLook(far, near);
}

} // namespace KT1::ViewSet
