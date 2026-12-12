/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The unit slug mesh from LuaRules/fx_prim.lua. Dimensions and faction colour come from each shot recipe.

#ifndef KT1_SHOT_PRIM_H
#define KT1_SHOT_PRIM_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>

#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1 {

class FrameFacts;
namespace FxDraw { struct FxGl; }

namespace ShotFollower {

constexpr int PRIM_SIDES = 8;              // DESIGN (fx_prim.lua): sides of the hull
constexpr int PRIM_VERTEX_FLOATS = 4;      // lateral coordinates, axial coordinate, and face shade
constexpr int PRIM_VERTICES_PER_SIDE = 12;  // two hull triangles, one nose triangle and one tail triangle

struct PrimSample {
	Core::Fx::Vec3 position;
	Core::Fx::Vec3 displacement;
	int32_t step = -1;
	uint8_t band = 0;
};

// gfx_shots.lua reads a continued shot on alternating steps, otherwise carrying its last displacement.
inline void SamplePrim(PrimSample& p, int32_t step, int32_t id, const Core::Fx::Vec3& actual,
	const Core::Fx::Vec3& velocity) {
	if (p.step < 0 || p.step != step - 1) {
		p.position = actual;
		p.displacement = velocity;
	} else if ((static_cast<uint32_t>(step) ^ static_cast<uint32_t>(id)) & 1u) {
		p.position = {p.position.x + p.displacement.x, p.position.y + p.displacement.y, p.position.z + p.displacement.z};
	} else {
		p.displacement = {actual.x - p.position.x, actual.y - p.position.y, actual.z - p.position.z};
		p.position = actual;
	}
	p.step = step;
}

struct PrimInstance {
	float centreLength[4];                 // world-space centre, total length
	float directionRadius[4];              // unit drawn forward, radius
	float side[4];                         // unit side vector (cross(fwd, up)); w unused
	float colour[4];
};
static_assert(sizeof(PrimInstance) == 64);

using PrimMesh = std::array<float, PRIM_SIDES * PRIM_VERTICES_PER_SIDE * PRIM_VERTEX_FLOATS>;

inline PrimMesh MakePrimMesh() {
	constexpr float TAU = 6.28318530717958647692f;       // DESIGN: a full turn
	constexpr float TAIL = -0.5f, SHOULDER = 0.2f, NOSE = 0.5f;   // DESIGN (fx_prim.lua): shoulder at 70% of length
	constexpr float TAIL_SHADE = 0.6f;                  // DESIGN (fx_prim.lua)
	PrimMesh mesh{};
	auto at = mesh.begin();
	const auto vertex = [&](float x, float y, float z, float shade) {
		*at++ = x; *at++ = y; *at++ = z; *at++ = shade;
	};
	for (int i = 0; i < PRIM_SIDES; ++i) {
		const float a0 = static_cast<float>(i) / PRIM_SIDES * TAU;
		const float a1 = static_cast<float>(i + 1) / PRIM_SIDES * TAU;
		const float x0 = std::cos(a0), y0 = std::sin(a0), x1 = std::cos(a1), y1 = std::sin(a1);
		const float shade = 0.75f + 0.35f * std::max(0.0f, std::sin((a0 + a1) / 2.0f));  // DESIGN (fx_prim.lua)
		vertex(x0, y0, TAIL, shade); vertex(x1, y1, TAIL, shade); vertex(x1, y1, SHOULDER, shade);
		vertex(x0, y0, TAIL, shade); vertex(x1, y1, SHOULDER, shade); vertex(x0, y0, SHOULDER, shade);
		vertex(x0, y0, SHOULDER, shade); vertex(x1, y1, SHOULDER, shade); vertex(0.0f, 0.0f, NOSE, shade);
		vertex(0.0f, 0.0f, TAIL, TAIL_SHADE); vertex(x1, y1, TAIL, TAIL_SHADE); vertex(x0, y0, TAIL, TAIL_SHADE);
	}
	return mesh;
}

class PrimRenderer {
public:
	PrimRenderer();
	~PrimRenderer();

	bool Init(int32_t capacity);
	void Kill();
	int32_t Draw(std::span<const PrimInstance> instances, const FrameFacts& facts);
private:
	std::unique_ptr<FxDraw::FxGl> gl;
};

} // namespace ShotFollower
} // namespace KT1

#endif
