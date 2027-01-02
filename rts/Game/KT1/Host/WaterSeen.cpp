/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "WaterSeen.h"

#include "Game/Camera.h"
#include "Map/ReadMap.h"
#include "Rendering/GL/SceneTarget.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Config/ConfigHandler.h"
#include "System/Rectangle.h"

CONFIG(bool, KT1WaterSeen).defaultValue(true).description("Copy the picture and draw the reflection for the water only where water can be seen, and not at all when none is in the picture. Same picture either way.");

namespace KT1::WaterSeen {

namespace {
Core::DrawHost::WaterCells cells;
}

void Reset() { cells.Clear(); }

void HeightsChanged(const SRectangle& r) {
	if (cells.Empty()) return;   // made whole at its first use
	cells.Update(readMap->GetCornerHeightMapUnsynced(), r.x1, r.y1, r.x2, r.y2);
}

Core::DrawHost::WaterWindow Now() {
	const auto view = sceneTarget.DrawRect();
	const int width = view[2], height = view[3];
	if (!configHandler->GetBool("KT1WaterSeen")) return {true, 0, 0, width, height};
	if (cells.Empty()) cells.Build(readMap->GetCornerHeightMapUnsynced(), mapDims.mapx, mapDims.mapy);
	return cells.Window(camera->GetViewProjectionMatrix(), width, height, SQUARE_SIZE);
}

} // namespace KT1::WaterSeen
