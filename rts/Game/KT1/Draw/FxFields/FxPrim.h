/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the plain GL shapes of the missile looks (fixed matrices loaded, no program bound).

#ifndef KT1_FX_PRIM_H
#define KT1_FX_PRIM_H

#include <deque>
#include <string>

#include "Game/KT1/Core/FxEvents/FxTypes.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/FxCommon/FxParticles.h"
#include "Game/KT1/Draw/FxFields/FlightPlume.h"
#include "Game/KT1/Draw/FxFields/Strategic.h"

namespace KT1::FxFields {

using Core::Fx::Vec3;
using KT1::FxDraw::Rgba;

struct TrailPoint { Vec3 at; float time = 0.0f; };
using TrailLine = std::deque<TrailPoint>;

// blending: additive (SRC_ALPHA, ONE), else alpha
void Blend(bool additive);
// a camera-facing disc fading to its edge, drawn over everything
void Glow(const CameraFacts& cam, const Vec3& at, float radius, const Rgba& colour, int segments);
// a line through the points, each faded by its age over `life`
void Trail(const TrailLine& points, float now, float life, const Rgba& colour);
// the triangles of a missile's trail or flame
void Mesh(const PlumeMesh& mesh);
// a disc that follows the ground, alpha `edge` at its rim
void GroundDisc(const GroundAt& ground, float x, float z, float radius, const Rgba& colour, float edge, float lift);
void GroundRing(const GroundAt& ground, float x, float z, float radius, float width, const Rgba& colour, float lift);
// a lat-long ellipsoid mesh body (port 21-037, our own primitive): half axes rx across and ry up, its upper half only if `hemi`;
// brighter where it faces up, fading to its silhouette
void MeshBody(const Vec3& at, float rx, float ry, const Rgba& colour, bool hemi);
// a see-through ellipsoid shell in a repeating texture that has moved over it by `shift` (0 to 1): only the side towards the camera,
// thicker towards its outline; nothing from inside it
void ShellBody(const CameraFacts& cam, const Vec3& at, float rx, float ry, const Rgba& colour, const std::string& texture, float shift);
void MiniCircle(float x, float y, float radius, const Rgba& colour);
// a slim hull with nose and fins, nose along `dir`, and the exhaust behind it
void MissileBody(const Vec3& at, const Vec3& dir, float length, float width, float exhaust);

} // namespace KT1::FxFields

#endif
