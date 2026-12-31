/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rules: the engine as a ported gadget used it: each function is the Spring.* call of its comment, the same writes in the same order.
// For rules without a check mode (their gadget hands its call-ins over), which ask no Check::MayWrite. Unit lists leave fakes out, as the
// game's gadgets see them (gamedata/fake_units.lua).

#ifndef KT1_RULES_COMMON_DOORS_H
#define KT1_RULES_COMMON_DOORS_H

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "Game/KT1/Host/SimContext.h"
#include "Lua/LuaRulesParams.h"

class CCommandQueue;
class CUnit;
struct lua_State;
struct UnitDef;
struct Command;
struct SCommandDescription;

namespace KT1::Doors {

constexpr int32_t NO_UNIT = -1;   // DESIGN: no such unit, team or weapon
constexpr int32_t ALLIED = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
constexpr int32_t INLOS = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_INLOS;
constexpr int32_t PUBLIC = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_PUBLIC;

SimContext Now();                                                         // a context for an Economy call at this step
CUnit* Unit(int32_t id);                                                  // ValidUnitID: else nullptr
CUnit* Living(int32_t id);                                                // valid and not GetUnitIsDead
std::vector<int32_t> AllUnits();                                          // GetAllUnits
std::vector<int32_t> TeamUnits(int32_t team);                             // GetTeamUnits
std::vector<int32_t> InSphere(float x, float y, float z, float radius);   // GetUnitsInSphere: by mid point
std::vector<int32_t> InCylinder(float x, float z, float radius, int32_t team = NO_UNIT);   // GetUnitsInCylinder(x, z, radius[, team])
// what the sphere at the point reaches with its body (CollisionVolume::GetPointSurfaceDistance), the edge inside; ascending ids
struct Reached { std::vector<int32_t> units, features; };
Reached InBlast(float x, float y, float z, float radius);
// a blast on wrecks and props: each takes the whole damage once. byPosition: by their position, else by the body as the engine's
// explosion; singles: the single plants (prop_class knockable_single) too; shelter: the blast of ShieldsApi whose bubbles spare
// what stands under them, NO_UNIT: none
void DamageFeatures(const float (&pos)[3], float radius, float damage, int32_t weapon, bool byPosition, bool singles, int32_t shelter);
const CCommandQueue& Queue(const CUnit& u);                               // GetUnitCommands' queue
bool Paused(const CUnit& u);                                              // GG.Eco.Paused: a wait in front of any builder's queue
int32_t Building(const CUnit& u);                                         // GetUnitIsBuilding: NO_UNIT: none

void Order(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options = 0);   // GiveOrderToUnit
void OrderList(CUnit& u, int32_t cmd, std::initializer_list<float> params, int32_t options = 0);   // Order with a braced list: no vector built (march-speed, SupComGiveNoAlloc)
void RallyOrder(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options = 0);   // Order, as the player whose factory rally it is (ORD-004 v14 R16)
void Param(CUnit& u, const char* name, float value, int32_t los = 0);     // SetUnitRulesParam; los 0: as it is
void Param(CUnit& u, const char* name, const std::string& value, int32_t los = 0);
void TeamParam(int32_t team, const char* name, float value, int32_t los = 0);   // SetTeamRulesParam
float BuildSeconds(int32_t team);   // God Mode (team rules parameter dev_build_seconds, set by dev_mode.lua): what every build takes; 0: the rules
void GameParam(const std::string& name, float value, int32_t los = 0);    // SetGameRulesParam
void GameParam(const std::string& name, const std::string& value, int32_t los = 0);
float ParamOf(const CUnit& u, const char* name, float none);              // GetUnitRulesParam of a number
void Health(CUnit& u, float value);                                       // SetUnitHealth(u, value)
void HealthAndBuild(CUnit& u, float health, float build);                 // SetUnitHealth(u, { health, build })
CUnit* Create(const UnitDef* def, float x, float y, float z, int32_t facing, int32_t team);   // CreateUnit; nullptr: the unit limit
void Kill(CUnit& u, bool selfDestruct, bool reclaimed, CUnit* attacker = nullptr);            // DestroyUnit
void KillAsHit(CUnit& u, bool selfDestruct = false);                      // Unit::Kill of the original: as a killing hit, so an aircraft in the air or on a pad falls first
void Damage(CUnit& u, float damage, CUnit* attacker, int32_t weapon = NO_UNIT);   // AddUnitDamage(u, damage, 0, attacker, weapon)
void Goal(CUnit& u, float x, float y, float z, float radius);             // SetUnitMoveGoal
void Place(CUnit& u, float x, float z);                                   // SetUnitPosition(u, x, z)
void PlaceAt(CUnit& u, float x, float y, float z);                        // SetUnitPosition(u, x, y, z)
bool Give(CUnit& u, int32_t team, bool given = true);                     // TransferUnit
void Refuse(CUnit& u, const char* reason);                                // a refused order's reason (gamedata/ord_refuse.lua)
bool HasDesc(const CUnit& u, int32_t cmd);                                // FindUnitCmdDesc
void InsertDesc(CUnit& u, SCommandDescription d);                         // InsertUnitCmdDesc(u, d): behind the last
void EditDescParams(CUnit& u, int32_t cmd, const std::vector<std::string>& params);   // EditUnitCmdDesc of the order's button; none: nothing
void EditDescDisabled(CUnit& u, int32_t cmd, bool disabled);

// what a rule leaves for its gadget's Lua to do, taken by Push after each call: { { kind, number... }, ... } or nil
struct Note {
	std::string kind;
	std::vector<float> values;
	std::string text;                                                     // not empty: after the numbers
};
int PushNotes(lua_State* L, std::vector<Note>& notes);

} // namespace KT1::Doors

#endif
