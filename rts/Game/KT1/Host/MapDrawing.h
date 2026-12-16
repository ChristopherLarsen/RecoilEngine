/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Local display policy. No filter and no timed removals until the relevant HUD panel takes ownership.
#ifndef KT1_HOST_MAP_DRAWING_H
#define KT1_HOST_MAP_DRAWING_H

#include <set>
#include <string>

namespace KT1 {

struct MapDrawing {
	static void Mutes(const std::set<std::string>& names);
	static bool Muted(const std::string& name);
	static std::set<std::string> Brush(float x, float z, bool mute);
	static void ResetBrush();
	static unsigned Track(int quad);
	static void Lifetime(float seconds);
};

} // namespace KT1
#endif
