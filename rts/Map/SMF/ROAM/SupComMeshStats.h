/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* KT1 (RND-006 v4 R12 reads): the ground triangles the ROAM mesh drew per patch in the last normal (non-shadow) pass, so a test can
 * compare flat and relief ground (Spring.KT1.Ground.MeshStats). Written by CRoamMeshDrawer::DrawMesh. Draw only. */
#ifndef SUPCOM_MESH_STATS_H
#define SUPCOM_MESH_STATS_H

#include <cstdint>
#include <vector>

namespace SupComMeshStats {
	inline std::vector<uint32_t> tris;   // by patch, z * numX + x; 0: not drawn
	inline int numX = 0, numZ = 0;
	inline int patchElmos = 0;           // a patch's side, elmos
	inline uint32_t passes = 0;          // normal passes counted

	inline void Begin(int nx, int nz, int side) {
		numX = nx;
		numZ = nz;
		patchElmos = side;
		tris.assign(static_cast<size_t>(nx) * static_cast<size_t>(nz), 0u);
		++passes;
	}
	inline void Add(size_t patch, size_t count) {
		if (patch < tris.size()) tris[patch] = static_cast<uint32_t>(count);
	}
}

#endif
