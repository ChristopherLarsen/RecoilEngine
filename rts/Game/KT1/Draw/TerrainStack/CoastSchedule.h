/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/Common/Rate.h"

namespace WaterCoast {

enum class Task { Idle, Upload, Apply };

struct Schedule {
	int nextFrame = 0;

	// Rendering may skip simulation frames or repeat one. Never replace an atlas
	// awaiting its blur pass. Space uploads and applications five frames of 30 apart.
	Task Next(int frame, bool atlasPending, bool terrainChanged) {
		if (frame < nextFrame || !(atlasPending || terrainChanged)) return Task::Idle;
		nextFrame = frame + KT1::Core::Rate::Of30(5);
		return atlasPending ? Task::Apply : Task::Upload;
	}
};

} // namespace WaterCoast
