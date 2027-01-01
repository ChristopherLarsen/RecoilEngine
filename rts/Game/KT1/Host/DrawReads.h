/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the values DrawView's reads give (DrawView.h). Plain values: no Sim/ include, no pointer to a live object.
// The string views point into unit and feature defs, which live for the whole game (a def's icon type: until it is set
// again, DrawWrites.h).
//
// Fog of war: "the viewer" is the local player's view as LuaUI reads it (a full view, else the local ally team). A value
// the viewer may not read keeps its default and, where it has one, its "has" flag is false: what the matching Spring.*
// call gives a widget.

#ifndef KT1_HOST_DRAWREADS_H
#define KT1_HOST_DRAWREADS_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <cstdint>
#include <string_view>

#include "System/float3.h"

namespace KT1 {

// Spring.GetMyTeamID, GetMyAllyTeamID, GetSpectatingState. It can change mid-game: compare it each frame.
struct ViewerView {
	int team = 0;
	int allyTeam = 0;
	bool spectating = false;
	bool fullView = false;
	bool fullSelect = false;
	bool globalLos = false;    // GetGlobalLos of the local ally team (lobby fog None)
};

// a unit the viewer sees: allied, in sight or on radar, a structure seen before, or any with a full view
struct UnitStatus {
	int id = -1;
	int defId = 0;             // GetUnitDefID: the type as far as known (an enemy decoy: its decoy type); 0: unknown
	int team = 0;
	int allyTeam = 0;
	int uniformSlot = 0;       // its place in the engine's per-object uniform block (VBO:InstanceDataFromUnitIDs)
	// GetUnitLosState; a full view has all three
	bool readAsAlly = false;   // allied, or the view is full: everything below is readable
	bool inLos = false;
	bool inRadar = false;
	bool dead = false;         // killed; it stays until its death (a fall, a sinking, an animation) has run
	bool immobile = false;     // a structure; known of any contact (PARITY 19-049: its generic shape tells it from a mobile unit)
	bool seenBefore = false;   // the previous-sight bit; given only while the type is still known (both "previous" bits, or a structure)
	// GetUnitPosition: a unit not read as an ally carries the radar error
	float3 pos;
	float3 midPos;
	float3 drawPos;            // the engine's drawn position of this frame, with the same error
	// in sight (GetUnitHealth, GetUnitIsBeingBuilt, GetUnitDirection)
	bool hasFront = false;
	float3 front;
	bool hasBuild = false;
	float buildProgress = 0.0f;
	bool beingBuilt = false;
	bool hasHealth = false;    // false too for an enemy whose type hides its damage
	float health = 0.0f;
	float maxHealth = 0.0f;
	// read as an ally (GetUnitIsCloaked, GetUnitIsBuilding, GetUnitCommands)
	bool hasOrders = false;
	bool cloaked = false;
	bool active = false;       // GetUnitIsActive: switched on
	bool building = false;     // a builder or factory with something under construction
	int buildTarget = -1;      // that unit
	int commandCount = 0;      // the queue's size (a factory: the orders for its new units)
	bool idle = false;         // finished, and the queue is empty (whether the type can move is the def's)
	// in sight
	bool stunned = false;      // IsStunned: paralysed (PARITY icons I-7)
};

// one queued order as Spring.GetUnitCommands gives it: its id, its params (the first PARAMS of nParams) and options
struct CommandView {
	static constexpr int PARAMS = 8;
	int id = 0;
	int nParams = 0;           // the true count (#params), may exceed PARAMS
	float params[PARAMS] = {};
	uint8_t options = 0;       // the command's option bits (CMD.OPT_*)
};

// the local draw state of a unit or feature
struct ObjectDrawState {
	uint8_t drawMask = 0xff;   // DESIGN: the engine's default, every pass (GetUnitEngineDrawMask)
	uint8_t drawFlag = 0;      // GetUnitDrawFlag
	bool noDraw = false;
	bool inVoid = false;       // out of the world (transported inside)
	bool icon = false;         // units: the engine draws the icon in place of the model (IsUnitIcon)
};

struct UnitDefView {
	int id = 0;
	Core::Ident::Unit ident;
	std::string_view name;
	std::string_view modelName;
	std::string_view iconType;   // the engine icon type now (DrawWrite::SetUnitDefIcon changes it)
	int xsize = 0, zsize = 0;    // footprint, map squares
	bool canMove = false;
	float jammerRadius = 0.0f;   // the engine's jamming radius, elmos (UnitDefs[].jammerRadius)
	bool isFactory = false;      // UnitDefs[].isFactory
	bool canFly = false;         // UnitDefs[].canFly
	float speed = 0.0f;          // UnitDefs[].speed, elmos a second
	bool immobile = false;       // UnitDefs[].isImmobile
	float sight = 0.0f;          // UnitDefs[].sightDistance, elmos
	float wantedHeight = 0.0f;   // UnitDefs[].wantedHeight (= cruiseAltitude), elmos
	float buildTime = 0.0f;      // UnitDefs[].buildTime, work units
	float buildSpeed = 0.0f;     // UnitDefs[].buildSpeed, work units a second
	float extractsMetal = 0.0f;  // UnitDefs[].extractsMetal
	float radarRadius = 0.0f;    // UnitDefs[].radarRadius, elmos
	float sizeZ = 0.0f;          // the collision volume's length along the unit's Z, elmos
};

struct FeatureDefView {
	int id = 0;
	std::string_view name;
	std::string_view modelName;
	int xsize = 0, zsize = 0;
};

// a feature the viewer sees (IsInLos for the ally team under the game's feature visibility rule, or a full view)
struct FeatureView {
	int id = -1;
	int defId = 0;
	int team = -1;             // GetFeatureTeam: -1 for no ally team
	int allyTeam = -1;
	float3 pos;
	float3 midPos;
	float radius = 0.0f;
	float heading = 0.0f;      // GetFeatureHeading, degrees
	float3 colVolScales;       // GetFeatureCollisionVolumeData's first three
	bool hidden = false;       // not to be drawn: noDraw (a prop under a building), or out of the world
};

} // namespace KT1

#endif
