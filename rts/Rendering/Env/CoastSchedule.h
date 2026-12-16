/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once

namespace WaterCoast {

enum class Task { Idle, Upload, Apply };

struct Schedule {
	int nextFrame = 0;

	// Rendering may skip simulation frames or repeat one. Never replace an atlas
	// awaiting its blur pass. Space uploads and applications five frames apart.
	Task Next(int frame, bool atlasPending, bool terrainChanged) {
		if (frame < nextFrame || !(atlasPending || terrainChanged)) return Task::Idle;
		nextFrame = frame + 5;
		return atlasPending ? Task::Apply : Task::Upload;
	}
};

} // namespace WaterCoast
