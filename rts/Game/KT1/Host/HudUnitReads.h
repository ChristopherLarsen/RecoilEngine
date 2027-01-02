/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: units, orders and unit definitions for the native HUD panels, with the Spring call-outs' own disclosure, and the
// local input they act on (selection, orders, modifier keys, the mouse).

#ifndef KT1_HOST_HUD_UNIT_READS_H
#define KT1_HOST_HUD_UNIT_READS_H

#include "Game/KT1/Core/HudKit/UnitText.h"
#include "HudKit.h"
#include <functional>
#include <optional>

struct WeaponDef;

namespace KT1::HudUnits {

using Def = Core::HudKit::Def;

int DisplaySalvo(const WeaponDef& def);                 // number shown on the build card, details and overlays

const Def* Find(int def);                               // UnitDefs[id]; null: none. The reference lives for the match
const Def* Named(const std::string& name);
// True if a new support conversion lacks its HQ, false if this gate passes, no answer otherwise.
std::optional<bool> SupportNeedsHQ(lua_State* L, int unit, int target);
bool ProductionLocked(int unit);
std::vector<int> BuildOptions(int def);                 // UnitDefs[id].buildOptions
int Count();                                            // UnitDefs' highest id
bool KnownFake(int unit);                               // an intel fake whose kind this client sees: its own army, allies, the full view
bool Selectable(int unit);
bool CanSelectTeam(int team);   // includes full-select observers ; of the armies a player commands only the one in view
bool Commands(int team);        // also an army out of view, whose units stay in the control groups
bool Valid(int unit);                                   // Spring.ValidUnitID and not dead
const Def* Of(lua_State* L, int unit);                  // the definition of an allied unit
std::vector<int> OfTeam(int team);
// the team's units of the definitions the quick strip counts, by definition; nothing: the team is not read as an ally, look at OfTeam
std::optional<std::vector<int>> OfTeamForStrip(lua_State* L, int team);
bool SeenAsCommander(int unit);                         // Find(Seen(unit).def)->CommandUnit(), without the rest of Seen
HudKit::Value Param(lua_State* L, int unit, const std::string& key);   // an allied unit's rules param

int Facing(lua_State* L, int unit);                     // Spring.GetUnitBuildFacing of an allied unit, else 0
std::optional<float> Rule(int unit, const char* name);  // Spring.GetUnitRulesParam of any seen unit, a number
struct Facts {                                          // what the viewer sees of a unit
	bool valid = false, beingBuilt = false, hasBuild = false;
	int def = 0, team = 0;                              // def 0: unknown
	float health = 0, maxHealth = 0, build = 0;
};
Facts Seen(int unit);
struct Flows { float metalMade = 0, metalUsed = 0, energyMade = 0, energyUsed = 0; };
std::optional<Flows> Resources(lua_State* L, int unit); // Spring.GetUnitResources
std::optional<Flows> ResourcesSeen(lua_State* L, int unit); // any unit in sight (the hover card); nothing: out of sight
std::optional<int> Target(lua_State* L, int unit);      // the unit its first weapon aims at (Spring.GetUnitWeaponTarget)
struct Feature { std::string name; bool reclaimable = false; float metal = 0, energy = 0; };
std::optional<Feature> FeatureOf(lua_State* L, int feature);

struct Order { int id = 0; unsigned tag = 0; std::vector<float> params; bool internal = false; unsigned char options = 0; };
bool CanReadOrders(lua_State* L, int unit);                               // Orders access only, independent of queue contents
std::vector<Order> Orders(lua_State* L, int unit, int most = -1);          // Spring.GetUnitCommands
struct OrderView { int id; unsigned tag; unsigned char options; const float* params; size_t count; };
void EachOrder(lua_State* L, int unit, const std::function<void(size_t, const OrderView&)>& see);   // Orders without a copy; the view ends with the call
std::vector<Order> ShownOrders(lua_State* L, int unit, int most = -1);     // without an armed builder's hidden steps (hidden_steps.lua)
std::vector<Order> FactoryOrders(lua_State* L, int unit, int most = -1);   // Spring.GetFactoryCommands
std::optional<int> Building(lua_State* L, int unit);                       // Spring.GetUnitIsBuilding
std::optional<float> BuildProgress(lua_State* L, int unit);                // progress of the unit being built, none when idle (DS-000249)
bool Repeating(lua_State* L, int unit);
struct Button { int index = 0, id = 0; bool disabled = false; std::string name, tooltip; int type = 0; std::string action; std::vector<std::string> params; };   // index from 1
std::vector<Button> ActiveButtons(bool visibleOnly = false);                    // Spring.GetActiveCmdDescs
std::vector<Button> Buttons(int unit);                  // Spring.GetUnitCmdDescs of a unit of mine
std::optional<int> ActiveId();                          // the armed order's id
std::optional<float> ButtonState(lua_State* L, int unit, int id);   // the first parameter of an allied unit's own button
bool HasButton(lua_State* L, int unit, int id);
bool EnabledButton(lua_State* L, int unit, int id);
std::string CommandName(int id);                        // Lua's CMD[id]; empty: none
bool ActiveCommand();                                   // an order is armed
void Arm(int index);                                    // Spring.SetActiveCommand(index)

enum OrderKey: unsigned char { NONE = 0, RIGHT = 1, SHIFT = 2, CTRL = 4 };   // DESIGN: the option names the panels use
void QueueProducts(lua_State* L, const std::vector<int>& units, const std::vector<int>& products);
void Give(lua_State* L, const std::vector<int>& units, int id, const std::vector<float>& params = {}, unsigned char options = NONE);
void Select(lua_State* L, const std::vector<int>& units, bool add = false);   // Spring.SelectUnitArray
bool Selected(int unit);
bool OnScreen(lua_State* L, int unit);                      // Spring.IsUnitVisible(unit)
bool LabelVisible(lua_State* L, int unit, bool showAttached);   // visible models or icons, never stowed cargo
struct Spot { float x = 0, y = 0, z = 0; };
float Height(float x, float z);                             // Spring.GetGroundHeight
bool Stunned(int unit);                                      // an allied unit that is stunned
bool AsIcon(int unit);                                       // drawn as a strategic icon, not as its model
std::string TextParam(int unit, const char* key);            // a text rules param: an allied unit's, or one shown to whoever has the unit in sight
std::string GivenName(int unit);                            // the name a player gave an allied unit; empty: none
bool HasGivenName(int unit);                                // !GivenName(unit).empty(), for looks through many units
int TeamOf(int unit);                                       // -1: none
int MadeAt(int unit);                                       // the frame it was created in, its building site for a structure; -1: none
struct Known { int id = 0; float x = 0, z = 0; };
std::vector<Known> KnownOfTeam(lua_State* L, int team);     // its finished units I see or have on radar, where I know them to be
std::optional<int> Transporter(int unit);                   // of a unit of mine
std::vector<int> Carried(lua_State* L, int unit);            // the kinds an allied transport carries
std::vector<int> CarriedIds(lua_State* L, int unit);         // the units, in the same order
std::vector<int> Aboard(lua_State* L, int unit);             // those, and the aircraft stored in a carrier
struct Lift { int transport = 0, rider = 0; };
std::vector<Lift> Lifts(lua_State* L, const std::vector<int>& units);
// port 11-118 smart load: the selection's riders spread over its empty flying transports, or, with none selected, over the
// team's idle empty ones near the riders; by room class (Cargo::Spread). The plain Lifts when the room data is not read.
std::vector<Lift> SmartLifts(lua_State* L, const std::vector<int>& units, bool nearby = true);   // which empty flying transport of these takes which other; nearby: with none selected, call idle ones near the riders
bool Drawn(int unit);                                       // a unit of mine Spring.GetVisibleUnits lists
std::optional<int> UnitAt(int x, int y);                    // Spring.TraceScreenRay's unit at a window point from the top left
std::vector<int> InRectangle(lua_State* L, float x1, float y1, float x2, float y2);   // selectable armies, Spring.GetUnitsInScreenRectangle
std::optional<Spot> Ground(int x, int y);                   // Spring.TraceScreenRay(x, y, true) of a window point from the top left

struct Pressed { bool alt = false, ctrl = false, shift = false; };
Pressed Keys();                                         // Spring.GetModKeyState
void DragThresholds(float selection, float reclaim);
void PickSquare(float half);                              // the pick square's half side in px, set by HudSelect; 0: the bare ray
std::optional<int> UnitNear(lua_State* L, int x, int y);  // the unit hovered and clicked at a window point from the top left (OR11)
void BoxPreview(std::vector<int> units);                  // what a box being dragged would take, for its brackets (OR11)
const std::vector<int>& BoxPreview();
void HoldPress(bool held);                                // HudSelect has a press whose release it has not answered yet
bool PressHeld();
void ClaimLeftOrder();   // the armed command consumed this press before disarming
struct MouseAt { float x = 0, y = 0; bool left = false, right = false; float pressX = 0, pressY = 0; bool leftOrder = false; };   // x, y from the view's top left
MouseAt Mouse();
bool FileExists(const std::string& path);               // VFS.FileExists
struct Flow { float current = 0, pull = 0, expense = 0; };
std::optional<Flow> Spending(lua_State* L, int team, bool metal);   // Spring.GetTeamResources: cur, pull, expense

constexpr int CMD_STOP_ID = 0, CMD_WAIT_ID = 5, CMD_REPEAT_ID = 115, CMD_REMOVE_ID = 2, CMD_GUARD_ID = 25, CMD_REPAIR_ID = 40, CMD_ATTACK_ID = 20, CMD_AMOVE_ID = 39404;   // DESIGN: the engine's ids (static_assert in the .cpp)

} // namespace KT1::HudUnits

#endif
