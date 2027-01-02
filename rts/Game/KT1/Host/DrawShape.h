/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a unit def's model drawn by draw code (what gl.UnitShape does for an unsynced gadget). Draw/ includes no Sim/
// header, so the def is looked up here. No Sim/ include in this header.

#ifndef KT1_HOST_DRAWSHAPE_H
#define KT1_HOST_DRAWSHAPE_H

#include <array>

namespace KT1::DrawShape {

// The def's static model at the current modelview matrix, which must hold the camera's view and the model's place (the
// matrix mode must be modelview). rawState: only the geometry, in the caller's GL state and colour; else the engine's
// full state with the team's colour. opaque: the opaque or the alpha path. false: no such def or no model.
bool UnitDef(int defId, int team, bool rawState, bool opaque);
// Many copies in the caller's state and colour (UnitDef with rawState): the models' buffers stay bound from first to last, so nothing
// else is drawn while one lives.
class Copies {
public:
	Copies();
	~Copies();
	Copies(const Copies&) = delete;
	Copies& operator=(const Copies&) = delete;
	void Draw(int defId) const;
};
bool FeatureDef(int defId, int team, bool rawState, bool opaque);   // gl.FeatureShape

// For rawState draws after it: one colour under the map's sun as on units (ambient + diffuse, no texture or shadow). Call it with
// the camera's view alone on the modelview matrix, inside the caller's glPushAttrib with GL_ENABLE_BIT and GL_LIGHTING_BIT.
void SunLit(const std::array<float, 3>& colour, float alpha);

// What a placement copy of the unit stands above the ground or water, elmos: its height, and its flying height or, below 0, a
// submarine's depth.
struct Rise { float sizeY = 0.0f, elevation = 0.0f; };
Rise RiseOf(int defId);
// The view is too wide there for the unit's model to be drawn: its own mesh cut-off, as for the unit itself.
bool PastCutoff(int unitId, float x, float y, float z);

} // namespace KT1::DrawShape

#endif
