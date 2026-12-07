/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
/* SupCom: a change stamp of the synced heightmap per region, for the keys of exact reuse (SupComExactVerify.h): the water line
 * step of SupComGroundMoveType reads the heights under a unit's footprint and is reused only while none of them changed.
 * CReadMap::SetHeight, the one writer of the synced heights after the map's load (crater steps, terraform, flattening under a
 * new building, Lua, a Lua-format load), calls Touch() for every vertex whose value changes: its region's stamp becomes the next
 * counter value. Reset() (CReadMap::UpdateHeightMapSynced over the whole map, as at the map's load) stamps every region anew.
 * Latest() is the largest stamp of the regions an area's height reads can touch, so a result recorded at Now() from heights in
 * that area is still exact while Latest() <= that value. Not saved and free to differ between clients: it decides only whether
 * to compute again, never what the result is. Touch and Reset run in the synced single-threaded parts; Latest only reads. */
#ifndef SUPCOM_HEIGHT_STAMP_H
#define SUPCOM_HEIGHT_STAMP_H

#include <cstdint>

namespace SupComHeightStamp {
	/// the synced height at vertex idx changed
	void Touch(int idx);
	/// the whole map changed or was loaded: every region newer than any record
	void Reset();
	/// the stamp a result recorded now carries
	std::uint64_t Now();
	/// the newest stamp of the vertices the height reads at points in [x1, x2] x [z1, z2] (elmos) can touch
	std::uint64_t Latest(float x1, float z1, float x2, float z2);
}

#endif
