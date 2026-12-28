/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: draws one live unit's model again with the caller's GL state (for effects that re-draw a unit).

#ifndef KT1_HOST_SCENEDRAW_H
#define KT1_HOST_SCENEDRAW_H

namespace KT1::SceneDraw {

// false: no such unit. The caller has checked that the viewer may see it.
bool UnitModel(int unitId);
// View ray for a selected model. Ignores radar contacts and water.
bool Obscured(int unitId, float clearance);

// what one unit made and used per second over the last second; false: no such unit
struct Flow { float massMade = 0, massUsed = 0, energyMade = 0, energyUsed = 0; };
bool Economy(int unitId, Flow& out);

// Check the live model and viewer before sampling private team resources.
bool StockModelVisible(int unitId, int defId, int team);

// Pure stores have a fill block. Factories instead tint an existing visible model piece.
struct Store { bool mass = false, energy = false, factoryLamp = false; };
void DrawFactoryLamp(int unitId, int defId, int team);
Store StoreOf(int defId);

} // namespace KT1::SceneDraw

#endif
