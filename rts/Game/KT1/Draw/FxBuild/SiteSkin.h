/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: points on the open surface of a model, where a build beam may touch it. A hit point made of a piece and a
// random stray missed the building in three of ten cases, on a shipyard in seven of ten (playtest 1290). Drawing only.
// Engine-free.

#ifndef KT1_SITE_SKIN_H
#define KT1_SITE_SKIN_H

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"

namespace KT1::FxBuild {

// How far the model reaches out from its middle line at each height and bearing, for a beam that runs along the edge being built.
struct Rim {
	static constexpr int32_t HIGH = 32, ROUND = 64;   // DESIGN: cells from foot to top, and around
	std::vector<float> reach;                         // HIGH rows of ROUND; empty: no model
	float top = 0.0f, halfX = 0.0f, halfZ = 0.0f;     // elmos in the model's own axes; the foot is 0, where it meets the ground

	// bearing 0 looks along +z, a quarter turn on along +x
	float At(float y, float bearing) const;
	Core::Fx::Vec3 Point(float y, float bearing) const;
};
// `corners` holds three to a triangle
Rim MakeRim(std::span<const Core::Fx::Vec3> corners);

struct SkinPoint { Core::Fx::Vec3 at, out; };   // in the model's own axes: the point and the way its face looks

// one model's points and where it is drawn this frame
struct Skin {
	std::span<const SkinPoint> points;
	Core::Fx::Vec3 origin{}, x{}, y{}, z{};
	const Rim* rim = nullptr;
};

// at most `most` points spread over the faces that lie open to the air; `corners` holds three to a triangle
std::vector<SkinPoint> MakeSkin(std::span<const Core::Fx::Vec3> corners, int32_t most);

// what a builder looks for on the surface
struct SkinAsk {
	Core::Fx::Vec3 nozzle{}, middle{};
	const Core::Fx::Vec3* last = nullptr;       // where the beam is now; none: a new target
	float base = 0.0f, top = 0.0f, radius = 1.0f;   // world heights of the built part, the target's radius
};

Core::Fx::Vec3 PlacedOn(const Skin& skin, const Core::Fx::Vec3& inModel);

// a point of the built part that faces the nozzle; under an arm that hangs over the target one beside the arm's own head
Core::Fx::Vec3 PickSkin(const Skin& skin, const SkinAsk& ask, KT1::FxDraw::Random& random);

// `raw` while the model lies under or over it (near enough for the target's radius), else the nearest point of the built part
Core::Fx::Vec3 OntoSkin(const Skin& skin, const Core::Fx::Vec3& raw, float top, float radius);

} // namespace KT1::FxBuild

#endif
