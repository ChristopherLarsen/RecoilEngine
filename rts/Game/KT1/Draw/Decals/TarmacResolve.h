/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <vector>

struct GroundDecal;
namespace Shader { struct IProgramObject; }

namespace KT1::FxDecals {

// Draw-only scratch. No per-decal or saved state. The handler owns the GL lifetime.
class TarmacResolve {
public:
	TarmacResolve() = default;
	TarmacResolve(const TarmacResolve&) = delete;
	TarmacResolve& operator=(const TarmacResolve&) = delete;
	~TarmacResolve();
	void Draw(Shader::IProgramObject& shader, const std::vector<GroundDecal>& decals, int samples);
private:
	void Release();
	bool Prepare(int width, int height, int samples, int channels);
	bool warned = false;
	unsigned int texture = 0, fbo = 0;
	int width = 0, height = 0, samples = 0, channels = 0;
};

}
