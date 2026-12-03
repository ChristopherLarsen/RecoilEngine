/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a unit def's model drawn by draw code (what gl.UnitShape does for an unsynced gadget). Draw/ includes no Sim/
// header, so the def is looked up here. No Sim/ include in this header.

#ifndef KT1_HOST_DRAWSHAPE_H
#define KT1_HOST_DRAWSHAPE_H

namespace KT1::DrawShape {

// The def's static model at the current modelview matrix, which must hold the camera's view and the model's place (the
// matrix mode must be modelview). rawState: only the geometry, in the caller's GL state and colour; else the engine's
// full state with the team's colour. opaque: the opaque or the alpha path. false: no such def or no model.
bool UnitDef(int defId, int team, bool rawState, bool opaque);
bool FeatureDef(int defId, int team, bool rawState, bool opaque);   // gl.FeatureShape

} // namespace KT1::DrawShape

#endif
