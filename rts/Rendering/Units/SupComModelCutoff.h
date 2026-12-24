/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// PARITY (icons I-10, Planning/docs/plans/parity/PARITY-PLAN-1-UNIT-ICONS.md): a unit's model stays drawn under its
// strategic icon until the view width at the unit's own depth (map units) passes the def's model cutoff, then the
// engine treats it as an icon (no model). Replaces the stock "model smaller than its icon" test while on.
// Switch: springsetting SupComModelCutoff (default 1); 0: the stock test. Presentation only (unsynced).
#pragma once

class CFeature;
class CUnit;
class float3;
struct S3DModel;

namespace SupComModelCutoff {
	bool Enabled();                     // read once per drawn frame by Update
	void Update();                      // per drawn frame: the switches and the view's width row
	void Reset();                       // CWorldDrawer::Kill: forgets what was read from this match's defs and models
	bool HideModel(const CUnit* unit);  // the view width at the unit is past its def cutoff
	bool HideModel(const CUnit* unit, const float3& at);   // the same for a copy of its model drawn at another place
	// PARITY (20-037, ren_MeshDissolve / ren_MeshDissolveCutoff): the model dissolves out over a band below its cutoff
	// instead of popping. 1 fully drawn .. 0 gone (HideModel). Springsettings SupComMeshDissolve (0/1),
	// SupComMeshDissolveBand (map units). Worker-thread safe.
	float DissolveAlpha(const CUnit* unit);
	// 20-037: the dissolve amount (1 - DissolveAlpha) into the unit's model uniforms, userDefined[8] (v[6].x in
	// ModelVertProgGL4.glsl), where the GL4 model shaders dither the model out. Per drawn frame, the drawer's update.
	constexpr int DISSOLVE_SLOT = 8;
	void WriteDissolve(const CUnit* unit);
	// PARITY (shlod-lod-meshes): the def's LOD mesh chain (customParams lod_models "a.s3o|b.s3o", meshes 1.., and
	// lod_cutoffs "100|215", the original's LODCutoff per mesh, map units, against the same width at the unit). The mesh
	// index buffer the draw and the shadow pass submit for the unit; its own model when it has no chain, the switch
	// SupComModelLod is 0, or a LOD mesh's piece count differs (the unit's piece matrices drive every mesh).
	// Worker-thread safe; chains load on the main thread in Update.
	const S3DModel* LodModel(const CUnit* unit);
	const S3DModel* LodModel(const CFeature* feature);   // RND-003 R5, R11: wrecks and props, from their feature def
	int LodMesh(const CUnit* unit);                      // the index in that chain; 0 without one
	int LodMesh(const CFeature* feature);
}
