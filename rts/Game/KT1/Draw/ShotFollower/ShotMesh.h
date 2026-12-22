/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// Projectile meshes named by shot recipes (Core/ShotFollower/ShotMesh.h), by weapon def id. Bound and cleared on the
// main thread by the shot follower; read by the projectile drawer.
#pragma once

#include <string>
#include <vector>

struct S3DModel;

namespace KT1::ShotFollower::Mesh {
	void Clear();
	// loads the model; false (and the slug stays, with one warning a file) when there is no such file
	bool Bind(int weaponDefId, const std::string& model, float scale, float cutoff, float minPx, float maxGrow);
	// the weapons with a bound mesh, header-only so engine-free code (ShotTrack) can ask
	inline std::vector<bool> bound;
	inline bool Has(int weaponDefId) {
		return weaponDefId >= 0 && static_cast<size_t>(weaponDefId) < bound.size() && bound[weaponDefId];
	}
	S3DModel* ModelOf(int weaponDefId);          // nullptr: none bound
	// refPixel: Core::ShotFollower::ReferencePixel of the camera that sees it. 0: past the cut-off or none bound
	float ScaleAt(int weaponDefId, float depth, float refPixel);
}
