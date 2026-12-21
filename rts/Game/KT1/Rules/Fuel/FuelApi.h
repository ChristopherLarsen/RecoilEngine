/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel: the calls the native rule Carry makes (spc_staging.lua's use of Spring.KT1.Fuel). Each does what the Lua door of its name does.

#ifndef KT1_RULES_FUEL_API_H
#define KT1_RULES_FUEL_API_H

#include <cstdint>
#include <vector>

namespace KT1::FuelApi {

bool Active();
bool Get(int unit, float& fuel);          // false: uses no fuel (or no such unit); a unit not seen yet is taken up full
void Set(int unit, float fuel);
bool Short(int unit);                     // uses fuel and its tank is not full (port 10-069)
bool Room(int unit, float& room, float& perSecond);   // DS-000167: seconds missing from the tank and its refuelling speed; false as Get
void Add(int unit, float seconds);        // beside the pad's and the ground's own refuelling, held at a full tank
void Dock(int unit, float multiplier);    // below 0: not docked
void SetLowDefault(float fraction);
void Drive();
void Run();
void Created(int unit);
void Destroyed(int unit);
std::vector<float> TakeEvents();          // (kind, unit, value) since the last pull

} // namespace KT1::FuelApi

#endif
