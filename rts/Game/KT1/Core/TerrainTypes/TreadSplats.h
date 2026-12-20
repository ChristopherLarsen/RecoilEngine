/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 tread splats (tread-splats): the original lays one oriented splat per tread bone every TreadMarksInterval seconds while the unit
// moves (interval in ticks: max(1, 10 x interval), at 10 ticks a second), each TreadMarksSizeX across by TreadMarksSizeZ along, at
// TreadOffset from the unit. Ours drew one continuous strip. Pure maths; the engine hook is in GroundDecalHandler::AddTrack.
#ifndef KT1_CORE_TREAD_SPLATS_H
#define KT1_CORE_TREAD_SPLATS_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::TerrainTypes {

struct SplatV2 { float x, z; };

// sim frames between splats at `gameSpeed` frames a second; the original counts whole ticks of a tenth of a second
inline int SplatIntervalFrames(float intervalSeconds, int gameSpeed = 30) {
	const int ticks = std::max(1, static_cast<int>(std::lround(10.0f * intervalSeconds)));
	return std::max(1, ticks * gameSpeed / 10);
}

// a splat is due on the first moving frame, then every interval; lastFrame < 0: none laid yet
inline bool SplatDue(int lastFrame, int frame, int intervalFrames) {
	return lastFrame < 0 || frame - lastFrame >= intervalFrames;
}

// the splat's corners TL, TR, BR, BL around `centre`: sizeX across along `right`, sizeZ along `front` (both unit, ground plane)
inline void SplatCorners(SplatV2 centre, SplatV2 front, SplatV2 right, float sizeX, float sizeZ, SplatV2 out[4]) {
	const SplatV2 hx = {right.x * sizeX * 0.5f, right.z * sizeX * 0.5f};
	const SplatV2 hz = {front.x * sizeZ * 0.5f, front.z * sizeZ * 0.5f};
	out[0] = {centre.x - hx.x + hz.x, centre.z - hx.z + hz.z};
	out[1] = {centre.x + hx.x + hz.x, centre.z + hx.z + hz.z};
	out[2] = {centre.x + hx.x - hz.x, centre.z + hx.z - hz.z};
	out[3] = {centre.x - hx.x - hz.x, centre.z - hx.z - hz.z};
}

} // namespace KT1::Core::TerrainTypes

#endif
