/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the rocket flames of the commanders' carrier ships and their light on the ground. Engine-free: it makes triangles.
// Every number is DESIGN.

#ifndef KT1_CARRIER_FLAMES_H
#define KT1_CARRIER_FLAMES_H

#include <string>

#include "Game/KT1/Core/Commander/Carrier.h"
#include "Game/KT1/Draw/FxFields/FlightPlume.h"

namespace KT1::FxFields {

struct Nozzle { Core::Fx::Vec3 at, way; };   // its mouth, and the unit direction it blows

struct CarrierLook { float flame[3]; float length, heat; };   // length: flame lengths a width; heat: of the ground's own glow
// colour: the ship's own "r,g,b", 0 to 1; empty or not readable: its race's
CarrierLook CarrierLookOf(Core::Fx::Faction faction, const std::string& colour = {});
// one engine's flame: a bright core in a wide soft one, cut short where it meets the ground, where it spreads. width: of the nozzle
void CarrierFlame(const Nozzle& nozzle, float width, float thrust, float groundY, float now, const Core::Fx::Vec3& eye, const CarrierLook& look,
	PlumeMesh& hot);
// a soft round light that faces the viewer, behind what stands before it
void SoftDisc(const Core::Fx::Vec3& at, float radius, const float (&rgb)[3], float alpha, const Core::Fx::Vec3& eye, PlumeMesh& hot);

} // namespace KT1::FxFields

#endif
