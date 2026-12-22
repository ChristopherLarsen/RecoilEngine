/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 tread splats (tread-splats): the original lays one oriented splat per tread bone every TreadMarksInterval seconds while the unit
// moves (interval in ticks: max(1, 10 x interval), at 10 ticks a second), each TreadMarksSizeX across by TreadMarksSizeZ along, at
// TreadOffset from the unit. Ours drew one continuous strip. Pure maths; the engine hook is in GroundDecalHandler::AddTrack.
#ifndef KT1_CORE_TREAD_SPLATS_H
#define KT1_CORE_TREAD_SPLATS_H

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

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

// one tread mark, map units: size across and along, offset ahead of and beside the unit's centre
struct SplatMark { float sizeX, sizeZ, offsetZ, offsetX; };

// PARITY: the original lays every entry of TreadMarks (defaultcomponents.lua CreateTreads). The entries past the first come as
// "sizeX,sizeZ,offsetZ,offsetX;..." (customParam tread_more); a short or empty entry ends the list
inline std::vector<SplatMark> ParseSplatMarks(const char* s) {
	std::vector<SplatMark> out;
	while (*s != '\0') {
		float v[4];
		for (int i = 0; i < 4; ++i) {
			char* end = nullptr;
			v[i] = std::strtof(s, &end);
			if (end == s) return out;
			s = end;
			if (i < 3) { if (*s != ',') return out; ++s; }
		}
		if (v[0] > 0.0f && v[1] > 0.0f) out.push_back({v[0], v[1], v[2], v[3]});
		if (*s != ';') break;
		++s;
	}
	return out;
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
