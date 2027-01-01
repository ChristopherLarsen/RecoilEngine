/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: each race's work light (owner 2026-12-31, items 9 and 39). Building: a cutting beam that runs along the part being built,
// with burning bits, a little grey smoke and a few sparks: red Human, amber Arachnid, teal Grey, orange Hadean. Reclaiming: the target
// dissolves into fine light (Human light blue, Arachnid amber) or melts and runs to the builder (Grey teal, Hadean orange).
// Repair, capture and every other work keep their looks (BuildBeams.h). Engine-free: triangles and beam instances.

#ifndef KT1_RACE_WORK_H
#define KT1_RACE_WORK_H

#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Draw/FxBuild/BuildBeams.h"
#include "Game/KT1/Draw/FxBuild/ReclaimStream.h"

namespace KT1::FxBuild {

struct WorkView { Vec3 eye, right, up; bool limiting = false; float now = 0.0f; };

// the frame's triangles: veil covers what is behind it (smoke, the beam's colour), light adds to it
struct RaceWorkDraw {
	std::vector<ReclaimVertex> veil, light;
	uint32_t cuts = 0, melts = 0, dissolves = 0;     // drawn this frame
	void Clear() { veil.clear(), light.clear(), cuts = melts = dissolves = 0; }
};

// the share of small parts a worker shows: 1 close by and alone, less far out, in a crowd and while the frame rate guard limits.
// Never nothing: the beam, the streams and the light at the target do not ask it
float WorkDetail(const CrowdLook& look, float distance, int32_t workers, bool limiting);
void DrawCuts(const BeamsState& s, const BeamsConfig& c, const WorkView& view, RaceWorkDraw& out);
bool Melts(Core::Fx::Faction faction);
// pairs: the reclaimers in view, nearest first. Motes and glows go into the beams' instance list, streams into `out`
void DrawReclaims(BeamsState& s, const RaceReclaim& c, const CrowdLook& crowd, std::span<const ReclaimPair> pairs, const WorkView& view, RaceWorkDraw& out);
// what the model shader needs to eat a wreck from the top: -(1 + what is left), -(3 + what is left) in amber. 0: whole
float EatenLayer(const RaceReclaim& c, Core::Fx::Faction faction, float left);

} // namespace KT1::FxBuild

#endif
