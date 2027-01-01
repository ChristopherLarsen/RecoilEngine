/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: the tread scroll between sim beats (port row 20-015). The original's user-side entity draws its
// texture scroll interpolated between the last two sim ticks, as it does the transform. The scroller (Scroller.h) keeps
// two lanes, start (beat start) and end (beat end); the model shader mixes them by the draw frame's offset into the beat
// (timeInfo.w, the same fraction the piece transforms use). A thread scroller scrolls only the pieces the definition
// names as tread (field scroll_tread); with none named it scrolls the whole model, as before. No engine include.

#ifndef KT1_CORE_UNITSCRIPT_TREADSCROLL_H
#define KT1_CORE_UNITSCRIPT_TREADSCROLL_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace KT1::Core::UnitScript {

constexpr int TREAD_MAX_PIECE = 24;      // DESIGN: the mask rides in one float slot, exact to 24 bits
constexpr float SCROLL_ALL = 1.0f;       // DESIGN: slot 4 value: the whole model scrolls
constexpr float SCROLL_BELTS = 3.0f;     // DESIGN: slot 4 value: slot 5 has the belts on the -x side, slot 6 those on the +x side; each takes its own lane, along u only
constexpr float SCROLL_TREADS = 2.0f;    // DESIGN: slot 4 value: only the pieces in the slot 5 mask scroll

// the offset drawn at `frac` (0: beat start, 1: beat end) of the beat; frac is clamped, as the shader's mix
inline float Interp(float start, float end, float frac) {
	const float f = std::clamp(frac, 0.0f, 1.0f);
	return start + (end - start) * f;
}

// the piece mask for the tread pieces; an index outside 0..TREAD_MAX_PIECE-1 is left out (count it with Dropped)
inline uint32_t TreadMask(const std::vector<int>& pieces) {
	uint32_t m = 0;
	for (const int p : pieces) if (p >= 0 && p < TREAD_MAX_PIECE) m |= (1u << p);
	return m;
}
inline int Dropped(const std::vector<int>& pieces) {
	return static_cast<int>(std::count_if(pieces.begin(), pieces.end(), [](int p) { return p < 0 || p >= TREAD_MAX_PIECE; }));
}

// does piece `piece` scroll under (mode slot, mask slot), as the shader decides
inline bool PieceScrolls(float mode, float mask, int piece) {
	if (mode <= 0.5f) return false;
	if (mode < 1.5f) return true;
	if (piece < 0 || piece >= TREAD_MAX_PIECE) return false;
	return ((static_cast<uint32_t>(mask) >> piece) & 1u) != 0;
}

// what is added to u of a belt piece at `frac` of the beat, as the shader works it out. u rises to the rear along the lower run, which goes
// to the rear while the unit drives forward: the picture moves that way, so u goes down. Lane 0 is the -x side's way, lane 1 the +x side's
inline float BeltShift(const float start[2], const float end[2], uint32_t right, uint32_t left, int piece, float frac) {
	if (PieceScrolls(SCROLL_TREADS, static_cast<float>(right), piece)) return -Interp(start[0], end[0], frac);
	if (PieceScrolls(SCROLL_TREADS, static_cast<float>(left), piece)) return -Interp(start[1], end[1], frac);
	return 0.0f;
}

// the comma (or space) separated piece names of the field
inline std::vector<std::string> SplitNames(const std::string& s) {
	std::vector<std::string> out;
	std::string cur;
	for (const char c : s) {
		if (c == ',' || c == ' ' || c == '\t') { if (!cur.empty()) out.push_back(cur); cur.clear(); }
		else cur.push_back(c);
	}
	if (!cur.empty()) out.push_back(cur);
	return out;
}

} // namespace KT1::Core::UnitScript

#endif
