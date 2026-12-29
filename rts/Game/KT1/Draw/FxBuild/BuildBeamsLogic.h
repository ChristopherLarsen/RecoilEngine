/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: what a frame of the beams needs beyond BuildBeams.h (LUA-FREE D15): the target each zap is on, the reclaim
// work handed to the particle stream and the units under construction that get a band. Header gap of BuildBeams.h: its
// StepBeams cannot say that the stream takes the reclaim work, cannot remember a zap's target and has no band; it forwards
// to the form here with the stream off and no memory (a zap then holds for its life whatever the builder turns to).
// Engine-free.

#ifndef KT1_BUILD_BEAMS_LOGIC_H
#define KT1_BUILD_BEAMS_LOGIC_H

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "Game/KT1/Draw/FxBuild/BuildBeams.h"
#include "Game/KT1/Draw/FxBuild/ReclaimStream.h"
#include "Game/KT1/Draw/FxCommon/CommanderFx.h"

namespace KT1::FxBuild {

// numbers of gfx_build_fx.lua and gamedata/fx_build_logic.lua that BuildBeams.h has no config field for
namespace BeamShape {
constexpr float TARGET_RADIUS = 16.0f;       // DESIGN: Target and NewZap, a target without a radius
constexpr float BACK_SHARE_MAX = 0.5f;       // DESIGN: L.SurfaceEnd, never past half the beam
constexpr float SHORT_BEAM = 0.000001f;      // DESIGN: L.SurfaceEnd, no direction below this length
constexpr float WELD_Y_JITTER = 0.5f;        // DESIGN: L.WeldPoint, the height strays half as far
constexpr float ZAP_FADE_FLOOR = 0.6f;       // DESIGN: the halo's alpha at a zap's end ...
constexpr float ZAP_FADE_SPAN = 0.4f;        // DESIGN: ... and what it has more at its start
constexpr float SPARK_TURN = 6.2832f;        // DESIGN: NewZap, a full turn as written
constexpr float SPARK_SPEED_FLOOR = 0.4f;    // DESIGN: NewZap, share of the spark speed at least ...
constexpr float SPARK_SPEED_SPAN = 0.6f;     // DESIGN: ... and at random on top
constexpr float SPARK_UP_FLOOR = 0.3f;       // DESIGN: NewZap, upward share of the speed at least ...
constexpr float SPARK_UP_SPAN = 0.9f;        // DESIGN: ... and at random on top
constexpr float SPARK_FADE = 0.6f;           // DESIGN: alpha a spark loses over its life
constexpr int32_t PHASE_STEPS = 17;          // DESIGN: Draw, a beam's phase is the builder id modulo this, over this
constexpr float ELMOS_PER_HALF_SQUARE = 4.0f;    // DESIGN: Draw, a footprint's half side per def square
constexpr int32_t DEFAULT_SQUARES = 2;       // DESIGN: Draw, a def without a footprint
constexpr int32_t BAND_EDGES = 4;            // DESIGN: the band runs round the footprint
// the textured look; the form and sprite numbers are the shader's (FxBeamShaders.h)
constexpr float FORM_TEX_BEAM = 5.0f;
constexpr float FORM_TEX_SPARK = 6.0f;
constexpr float FORM_SPRITE = 7.0f;
constexpr float SPRITE_GLOW = 0.0f;
constexpr float SPRITE_RING = 1.0f;
constexpr float SPRITE_PLASMA = 2.0f;
constexpr int32_t CELLS = 4;                 // DESIGN: the variants of a 2x2 sheet
constexpr float LICK_RATE = 8.0f;            // DESIGN: cells a second of the plasma licks
constexpr float RING_S = 0.6f;               // DESIGN: seconds a ring takes to grow
constexpr float MUZZLE_GLOW = 0.5f;          // DESIGN: the muzzle's glow, of the hit point's
constexpr float TEX_SPARK_TRAIL = 2.0f;      // DESIGN: a textured spark's streak, of the plain one
}

// Unit welds and captures use faction forms. Keep feature work and every reclaim backend unchanged.
inline Core::Fx::Faction BeamFaction(const Core::Fx::UnitDefFx& def, const Core::Fx::BuildSample& w)
{
	if (w.targetIsFeature != 0 || !(Welds(w.kind) || w.kind == Core::Fx::BuildWork::Capture)) return def.faction;
	return KT1::FxDraw::CommanderFaction(def);
}

// Bind the named single-arm deck once from static render data. The publisher
// skips failed emitters and spreads large models across frames. Reject skips
// and saturated samples rather than infer a slot from a possible subset.
struct CranePart { std::string_view name, parent; bool mesh; };

inline CraneSlots BindCrane(std::span<const CranePart> parts) {
	if (parts.empty() || parts.size() >= Core::Fx::BUILD_POINTS) return {};
	const auto slot = [parts](std::string_view name, std::string_view parent, bool mesh) -> int8_t {
		int8_t found = -1;
		for (int8_t i = 0; i < static_cast<int8_t>(parts.size()); ++i) {
			const auto& p = parts[i];
			if (p.name != name) continue;
			if (found >= 0 || p.parent != parent || p.mesh != mesh) return -1;
			found = i;
		}
		return found;
	};
	if (slot("base", "", true) < 0 || slot("arm_yaw", "base", true) < 0 || slot("build", "base", false) < 0) return {};
	return {slot("arm", "arm_yaw", true), slot("nano", "arm", false), static_cast<int8_t>(parts.size()),
		slot("base", "", true), slot("upg1", "base", true)};
}

inline bool GreyCraneCandidate(const Core::Fx::BuildSample& w, const Core::Fx::UnitDefFx& def, const Core::Fx::UnitFxSample& unit)
{
	using namespace Core::Fx;
	constexpr uint32_t required = UnitDefFlag::Immobile | UnitDefFlag::Builder;
	return !w.targetIsFeature && w.kind == BuildWork::Build && w.targetBuild < 1.0f &&
		def.faction == Faction::Grey && (def.flags & required) == required && unit.vel == Vec3{};
}

struct ZapTarget { int32_t builder = -1, target = -1; };

struct BeamsMemory {
	std::vector<std::optional<CraneSlots>> cranes;   // by definition, including nonmatches
	std::vector<ZapTarget> targets;      // of the zaps in BeamsState
	uint32_t reclaim = 0;                // reclaimers drawn, as a beam or as a pair of the stream (gadget stat "reclaim")
};

struct BeamsEnv {
	bool limiting = false;               // the frame rate guard limits and the player allows it
	std::vector<ReclaimPair>* stream = nullptr;     // not null: reclaim work goes here (cleared first), not into a beam
	BeamsMemory* memory = nullptr;
};

struct FrameIn {                         // a unit under construction, in view and drawn as a model
	int32_t unit = -1;
	Vec3 pos;                            // where it is drawn
	float height = 0.0f, progress = 0.0f;
	int32_t xsize = 0, zsize = 0;        // def squares; 0: not known
	float dist = 0.0f;                   // camera distance (only the order counts)
	bool shaded = false;                 // the model shader draws the seam on the actual surface
	bool worked = true;                  // a builder works at it now: DS-000073, no band while its only builder is paused
};

// the nearest max_beams builders' beams and welds, then the sparks; the list is rewritten
void StepBeams(BeamsState& s, const BeamsConfig& c, std::span<const BuilderIn> builders, const BeamsEnv& env, float now);
// the band of the nearest max_frames of them, added to the same list; `drawn`: their ids, nearest first (cleared first)
void StepBands(BeamsState& s, const BeamsConfig& c, std::span<const FrameIn> frames, std::vector<int32_t>& drawn);

// DESIGN: at most twelve short boarding lights, after existing work and band allocation.
constexpr int MAX_LIFTS = 12;
bool AddLift(BeamsState& s, const Vec3& from, const Vec3& to);
void AddLiftGlows(BeamsState& s, std::span<const Vec3> sockets);

} // namespace KT1::FxBuild

#endif
