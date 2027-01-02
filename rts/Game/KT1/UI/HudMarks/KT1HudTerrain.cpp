/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudTerrain (UI-SPEC 6.7, 5.10). Shore and contour lines on the overview map, and on the ground when the camera
// is zoomed out to the strategic view.
//
// Replaces:   code/LuaUI/Widgets/hud_terrain.lua
// Switch:     mod option kt1_hudterrain. Unsynced
// Reads:      the map's ground and its pack's levels, the camera's distance
// Lua:        none

#include "Game/KT1/Core/HudMarks/MapLayers.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudTerrainLines.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

constexpr float STRATEGIC = 2400.0f;              // PLACEHOLDER: the camera's distance from which the ground lines show, elmos

class HudTerrain final: public HudKit::Panel {
public:
	HudTerrain(): Panel(PanelInfo("HudTerrain", "LuaUI/Widgets/hud_terrain.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {Core::HudMarks::MAP_LINES_LAYER, {
			{"start", "", "build"},
			{"callin", "DrawInMiniMap", "map"},
			{"callin", "DrawWorldPreUnit", "ground"},
			{"shutdown", "", "free"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "build") {
			LOG("[HUD] %s", HudTerrainLines::Build().c_str());
		} else if (name == "map") HudTerrainLines::OnMap();
		else if (name == "free") HudTerrainLines::Free();
		else if (DrawPhases::Facts().ZoomDist() >= STRATEGIC) HudTerrainLines::OnGround();
		return 0;
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudTerrain, 8100, HudTerrain)

} // namespace KT1
