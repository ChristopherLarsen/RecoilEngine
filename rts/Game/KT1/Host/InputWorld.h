/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 input family: what the cursor, the range rings and the camera read of units and definitions, with the Spring call-outs'
// own disclosure.

#ifndef KT1_HOST_INPUT_WORLD_H
#define KT1_HOST_INPUT_WORLD_H

#include "HudUnitReads.h"
#include "Game/KT1/Core/Input/Rings.h"
#include "Game/KT1/Core/IntelCoverage/FieldReach.h"

namespace KT1::Input {

std::vector<Core::Input::RangeWeapon> RangesOf(int def, int unit = -1); // preview or live allied ranges
Core::Input::CombinedReach ReachOf(int def, int unit);         // for the combined military ring, without the build range
float BuildDistance(int def);                                  // 0: none
float ReachSide(int def);                                      // the side of its body a builder's reach counts, elmos
bool CanAttack(int unit, int target);                          // a weapon of the unit takes the seen target's kind; if it cannot move, in reach
bool NoReclaimInAir(int unit);                                 // a seen finished aircraft in the air (DS-000163)
float SplashRadius(int def);                                   // the widest damage area of its weapons, elmos
enum class Grows { No, Extractor, Radar };                     // what its upgrade makes a better one of
Grows GrowsAs(int def, bool requireUpgrade = true);
float BomberHeight(int def);                                   // the flying height of a bomber; 0: no bomber
bool Switchable(int def);                                      // onOffable
bool Active(int unit);                                         // Spring.GetUnitIsActive
std::optional<Core::IntelCoverage::RingRadii> LiveRadii(int unit); // allied only, map units
std::vector<int> AlliedInView();                               // Spring.GetVisibleUnits(-1, 30, true) of my ally team
struct Sphere { HudUnits::Spot at; float radius = 0; };
std::optional<Sphere> SphereOf(lua_State* L, int unit);        // the mid position and the radius of a unit in sight
float RadiusOf(int unit);                                      // Spring.GetUnitRadius
struct Sizes { int x = 0, z = 0; };
Sizes SizesOf(int def);
bool InView(const HudUnits::Spot& at, float radius);           // Spring.IsSphereInView

bool ShieldUp(lua_State* L, int unit);                         // Spring.GetUnitShieldState
int Carrier(int unit, int hops);                               // the outermost transport, else the unit
bool Carried(int unit);
bool Cloaked(int unit);
bool Icon(int unit);                                           // Spring.IsUnitIcon
bool TargetDef(int def, bool& repairable, bool& reclaimable, bool& capturable);
bool CanLoad(int transport, int def);                          // it is a transport that can take a unit of that kind
bool FeatureReclaimable(int feature);
bool UnitCommand(int type);                                    // a command type that takes a unit
bool KeyDown(int key);                                         // Spring.GetKeyState

} // namespace KT1::Input

#endif
