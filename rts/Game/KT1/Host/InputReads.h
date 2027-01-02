/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 input family: what the input panels read of the pointer, the world under it and the camera, and the local actions they
// take (orders, camera, markers, session settings), with the Spring call-outs' own disclosure. Points x, y are GL pixels from
// the view's bottom left, as Spring.GetMouseState gives them.

#ifndef KT1_HOST_INPUT_READS_H
#define KT1_HOST_INPUT_READS_H

#include "HudMatchReads.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "HudUnitReads.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Input {

using HudUnits::Spot;

// DESIGN: the engine's ids (static_assert in the .cpp)
constexpr int STOP = 0, INSERT = 1, REMOVE = 2, MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, AREA_ATTACK = 21, GUARD = 25, REPAIR = 40, LOAD = 75, RECLAIM = 90, MANUALFIRE = 105, CAPTURE = 130, SELFD = 65;
constexpr unsigned char ALT = 128, CTRL = 64, SHIFT = 32, META = 4;                    // DESIGN: the engine's option bits
constexpr int LEFT_BUTTON = 1, RIGHT_BUTTON = 3;                            // DESIGN: the engine's mouse buttons

struct Pointer { float x = 0, y = 0; bool left = false, middle = false, right = false; };
Pointer Mouse();
enum class Hit { None, Unit, Feature, Ground };
struct Trace { Hit kind = Hit::None; int id = -1; Spot at; };
Trace TraceAt(float x, float y);                                            // Spring.TraceScreenRay(x, y)
std::optional<Spot> GroundAt(float x, float y, bool minimap = false);       // Spring.TraceScreenRay(x, y, true, minimap)
struct Minimap {
	float x = 0, y = 0, width = 0, height = 0;
	bool minimized = false;
	int turns = 0;
	bool Contains(float px, float py) const {
		return !minimized && px >= x && px < x + width && py >= y && py < y + height;
	}
};
std::optional<Minimap> MinimapBox();                                        // viewport-local, like Mouse()
bool AboveMinimap(float x, float y);                                        // Spring.IsAboveMiniMap
float WindowWidth();                                                        // Spring.GetWindowGeometry
Spot MapSize();                                                             // x, z: elmos
int MaxUnits();                                                             // Game.maxUnits

bool Dead(int unit);
bool SameAllyTeam(int unit);                                                // Spring.GetUnitAllyTeam is mine
bool IsProp(int feature);                                                   // a feature with a prop_class
bool Allied(int unit);                                                      // Spring.AreTeamsAllied with my team
bool Own(int unit);                                                         // the unit is on my team
bool InCategory(int unit, const char* category);                            // the unit def has the category (false when unknown)
std::vector<int> UnitsNear(lua_State* L, float x, float z, float radius);   // Spring.GetUnitsInCylinder
struct Sight { bool los = false, radar = false; };
Sight SightOf(int unit);                                                    // Spring.GetUnitLosState for my ally team
bool PosInLos(lua_State* L, float x, float y, float z);                     // the reader sees the ground there (IntelCoverage)
bool CanStand(lua_State* L, int def, const Spot& at, bool centreOnly);      // Spring.TestMoveOrder(def, x, y, z, 0, 0, 0, true, false, centreOnly)
std::optional<Spot> FeaturePlace(lua_State* L, int feature);                // Spring.GetFeaturePosition
// port 10-081: the build order that puts back the structure whose wreck this is, as this builder can give it; none: the
// wreck is not seen, or not exactly one structure in the builder's list leaves it
struct Rebuild { int def = 0; Spot at; int facing = 0; };
std::optional<Rebuild> RebuildOf(lua_State* L, int feature, int builder);
// port 10-013, 10-014: a structure's place and half footprint; none: no such unit, or it can move
struct Base { Spot at; float halfX = 0, halfZ = 0; };
std::optional<Base> StructureBase(int unit);
// the lowest-tier unit in the builder's list whose code names this kind ("PGEN" in T1-PGEN-A), and its half footprint; onlyTier: of that tier alone
struct Piece { int def = 0; float halfX = 0, halfZ = 0; };
std::optional<Piece> PieceOf(int builder, Core::Ident::Role role, int onlyTier = 0);

std::optional<int> DefaultCommand();                                        // Spring.GetDefaultCommand's id
std::optional<int> DefaultCommandOn(int unit);                              // the same for a given unit, wherever the pointer is
void Disarm();                                                              // Spring.SetActiveCommand(-1)
std::vector<float> Params(lua_State* L, int from, int count);
void Give(lua_State* L, const std::vector<int>& units, int id, const std::vector<float>& params, unsigned char options = 0);
// one order at each of several points, in turn, to all the units, in as few messages as they fit
void GiveAt(lua_State* L, const std::vector<int>& units, int id, const std::vector<std::vector<float>>& points, unsigned char options = 0);
// UI-139: an order the native input gives with Give, which no CommandNotify sees; the one listener (InputView) or null
using GivenFn = void (*)(unsigned char options);
void OnGiven(GivenFn fn);
void NoteGiven(unsigned char options);   // another native sender's order (HudUnitReads Give), options in this file's bits
std::optional<float> TeamParam(lua_State* L, const char* key);              // of my team, a number

using State = std::map<std::string, float>;
void SetCamera(const State& state, float seconds = 0.0f);                   // Spring.SetCameraState
struct Screen { float x = 0, y = 0; };
std::optional<Screen> ToScreen(const Spot& at);                             // Spring.WorldToScreenCoords, nothing behind the far plane
int XSize(int def);                                                         // UnitDefs[def].xsize
bool CanAssist(int def);                                                    // UnitDefs[def].canAssist
struct At { float x = 0, y = 0, z = 0; };
At CameraPosition();
float FarPlane();                                                           // gl.GetViewRange(0): the player camera's
void Warp(float x, float y);                                                // Spring.WarpMouse
void SetInt(const char* key, int value);                                    // Spring.SetConfigInt(key, value, true): this session
void SetFloat(const char* key, float value);
void SetText(const char* key, const std::string& value);
int ConfigInt(const char* key, int def);

} // namespace KT1::Input

#endif
