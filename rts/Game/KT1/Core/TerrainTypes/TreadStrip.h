/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 tread marks: one joined strip from under the unit, as the engine lays it (DESIGN, asked for on 2027-01-02). The original lays a
// separate mark every TreadMarksInterval seconds; at speed those leave gaps. Pure; the hooks are in GroundDecalHandler.
#ifndef KT1_CORE_TREAD_STRIP_H
#define KT1_CORE_TREAD_STRIP_H

#include <cstddef>

namespace KT1::Core::TerrainTypes {

// does the quad begun at `begun` go on growing at `frame`? Past a mark's life its far end is invisible already, and a quad
// that grew on for a whole straight march would be drawn over its full length; the next quad starts where it ends
inline bool StripGoesOn(float begun, float frame, float lifeFrames) { return frame - begun < lifeFrames; }

// runs of changed decals in rising order, handed on as one where at most GAP unchanged ones lie between
struct JoinedRun {
	static constexpr std::size_t GAP = 32;     // DESIGN: a few kilobytes more cost less than another upload call
	std::size_t first = 0, end = 0;            // end == first: none held

	template<class Out> void Add(std::size_t at, std::size_t count, Out&& out) {
		if (end > first && at <= end + GAP) { end = at + count; return; }
		Flush(out);
		first = at;
		end = at + count;
	}
	template<class Out> void Flush(Out&& out) {
		if (end > first) out(first, end - first);
		first = end = 0;
	}
};

} // namespace KT1::Core::TerrainTypes

#endif
