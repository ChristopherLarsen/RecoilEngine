/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// Projectile meshes named by shot recipes (Core/ShotFollower/ShotMesh.h), by weapon def id. Bound and cleared on the
// main thread by the shot follower; read by the projectile drawer.
#pragma once

#include <string>

struct S3DModel;

namespace KT1::ShotFollower::Mesh {
	void Clear();
	// loads the model; false (and the slug stays) when it does not load
	bool Bind(int weaponDefId, const std::string& model, float scale, float cutoff);
	bool Has(int weaponDefId);
	S3DModel* ModelOf(int weaponDefId);          // nullptr: none bound
	float ScaleAt(int weaponDefId, float depth); // 0: past the cut-off or none bound
}
