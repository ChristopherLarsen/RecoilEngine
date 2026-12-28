/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the reclaim stream's rules beyond ReclaimStream.h (LUA-FREE D15). Header gap of ReclaimStream.h: it keeps
// no nozzle, so a particle whose builder stopped could not fly on to the last known one; the system keeps them here. The
// forms of ReclaimStream.h forward with an empty memory: such a particle is then dropped at once. Engine-free.

#ifndef KT1_RECLAIM_LOGIC_H
#define KT1_RECLAIM_LOGIC_H

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Draw/FxBuild/ReclaimStream.h"

namespace KT1::FxBuild {

// numbers of gfx_reclaim_particles.lua that ReclaimStream.h has no config field for
namespace Stream {
constexpr float TURN = 6.28318530717958647692f;  // DESIGN: a full turn
constexpr float TINY = 0.000001f;            // DESIGN: keeps a length from zero
constexpr float CONE_DEPTH = 0.6f;           // DESIGN: depth along the path, of the radius times the spread
constexpr float CONE_LIFT = 0.2f;            // DESIGN: the cone's base sits this share of the radius up (the ribbon's too)
constexpr float TUMBLE = 14.0f;              // DESIGN: radians per second, either way by half
constexpr float GREY_LOW = 0.02f;            // DESIGN: a dust mote's grey, deep black ...
constexpr float GREY_SPAN = 0.73f;           // DESIGN: ... to light grey
constexpr float GREY_BIAS = 1.4f;            // DESIGN
constexpr float GREY_BLUE = 0.97f;           // DESIGN
constexpr float BALL_INNER = 0.35f;          // DESIGN: the cloud's inner share of its radius ...
constexpr float BALL_OUTER = 0.65f;          // DESIGN: ... and the rest at random
constexpr float BALL_TILT = 0.3f;            // DESIGN: more points above than below
constexpr float BALL_SQUASH = 0.7f;          // DESIGN
constexpr float BALL_LIFT = 0.15f;           // DESIGN: of the target radius
constexpr float BALL_FLOOR = 0.3f;           // DESIGN: never lower than this share of the radius under the target
constexpr float SHADE_LOW = 0.85f;           // DESIGN: a flake's shade ...
constexpr float SHADE_SPAN = 0.3f;           // DESIGN
constexpr float ASPECT_LOW = 0.45f;          // DESIGN: a flake's height over its width ...
constexpr float ASPECT_SPAN = 0.55f;         // DESIGN
constexpr float BOW = 4.0f;                  // DESIGN: the bend's bow, 4 s (1 - s)
constexpr float BOW_UP = 0.4f;               // DESIGN: its upward share at least ...
constexpr float BOW_UP_SPAN = 0.6f;          // DESIGN
constexpr float VORTEX_RADIUS = 8.0f;        // DESIGN: elmos ...
constexpr float VORTEX_RADIUS_SPAN = 10.0f;  // DESIGN
constexpr float FADE_IN = 0.15f;             // DESIGN: share of the life
constexpr float SHRINK = 0.2f;               // DESIGN: share of the life at the end
constexpr float SIZE_FLOOR = 0.01f;          // DESIGN: smaller is not drawn
constexpr float AHEAD_S = 0.01f;             // DESIGN: a mote points to where it is this much later
constexpr float DIAGONAL = 0.707f;           // DESIGN
// the flake's four corners: factors of the half width and half height axes
constexpr float CHUNK_A[4] = {-1.1f, 0.7f, 1.0f, -0.5f};     // DESIGN
constexpr float CHUNK_B[4] = {-0.6f, -1.0f, 0.8f, 1.0f};     // DESIGN
constexpr int32_t CHUNK_VERTICES = 6;        // DESIGN: one quad as two triangles
constexpr int32_t MOTE_VERTICES = 18;        // DESIGN: three quads
// the vortex's faint ribbon along each stream
constexpr float RIBBON_RGB[3] = {0.10f, 0.08f, 0.06f};       // DESIGN
constexpr float RIBBON_ALPHA_FAR = 0.05f;    // DESIGN: at the target
constexpr float RIBBON_ALPHA_NEAR = 0.35f;   // DESIGN: at the nozzle
constexpr float RIBBON_WIDTH = 3.0f;         // DESIGN: pixels
}

struct Nozzle { int32_t builder = -1; Core::Fx::Vec3 pos; int32_t slot = 0; };
struct ReclaimMemory { std::vector<Nozzle> nozzles; };     // last position of each nozzle with particles

void InitReclaim(ReclaimState& s, const ReclaimConfig& c);
// pairs: the reclaiming builders, nearest first; version 1 .. 3 (any other: the stream is emptied)
void StepReclaim(ReclaimState& s, const ReclaimConfig& c, int32_t version, std::span<const ReclaimPair> pairs, float delta,
	ReclaimMemory& memory);
// the particles as triangles, facing the camera
void BuildVertices(ReclaimState& s, const ReclaimConfig& c, int32_t version, const ReclaimMemory& memory,
	const Core::Fx::Vec3& cameraRight, const Core::Fx::Vec3& cameraUp);
// the vortex's ribbons as line ends (two a stream); empty for a version that does not spin. `lines` is cleared first.
void VortexLines(const ReclaimConfig& c, int32_t version, std::span<const ReclaimPair> pairs,
	std::vector<ReclaimVertex>& lines);

} // namespace KT1::FxBuild

#endif
