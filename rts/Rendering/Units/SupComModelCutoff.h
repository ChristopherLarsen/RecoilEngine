/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// PARITY (icons I-10, Planning/docs/plans/parity/PARITY-PLAN-1-UNIT-ICONS.md): a unit's model stays drawn under its
// strategic icon until the view's zoom width (SupComZoomLevel::ViewWidth) passes the def's model cutoff, then the
// engine treats it as an icon (no model). Replaces the stock "model smaller than its icon" test while on.
// Switch: springsetting SupComModelCutoff (default 1); 0: the stock test. Presentation only (unsynced).
#pragma once

class CUnit;

namespace SupComModelCutoff {
	bool Enabled();                     // read once per drawn frame by Update
	void Update();                      // per drawn frame: the switch and the zoom width
	bool HideModel(const CUnit* unit);  // the zoom is past this unit's def cutoff
	// PARITY (20-037, ren_MeshDissolve / ren_MeshDissolveCutoff): the model dissolves out over a band below its cutoff
	// instead of popping. 1 fully drawn .. 0 gone (HideModel). Springsettings SupComMeshDissolve (0/1),
	// SupComMeshDissolveBand (map units). Worker-thread safe.
	float DissolveAlpha(const CUnit* unit);
}
