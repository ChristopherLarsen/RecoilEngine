/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawView, the only door from draw code to the simulation (game-build docs/engine/LUA-FREE-PLAN.md 2.2
// principle 7; SIM-DRAW-PARALLEL.md 13.8). Draw/, UI/ and Audio/ code is handed a const DrawView and includes no Sim/
// header: it gets values and ids, never a pointer to a live object.
//
// What it gives: the draw-side id table (Alive), a copy of a unit's drawn state (Unit), the mirror of the live unit ids
// (UnitIds), the screen ray (Trace) and the snapshots sim systems publish (Snapshots<T>).
//
// And the reads a widget makes, under the viewer's fog of war (DrawReads.h): units, rules params, defs, teams, the
// ground and features. Alive, Unit and UnitIds are the engine's draw view of EVERY live unit, at its true position: what
// is shown to the player comes from Status (or is filtered by Unit's inLos and inRadar).
//
// Today it reads the live engine (NEW-ENGINE-PLAN agreement: the draw copy, mirrors and id table behind this interface
// are New Engine's to supply, phase 4; until then they are read live, behind the same const interface).
// A missing id means dead: look an id up each frame, never keep what a unit was.

#ifndef KT1_HOST_DRAWVIEW_H
#define KT1_HOST_DRAWVIEW_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/DrawHost/IdBits.h"
#include "Game/KT1/Core/HudMarks/MarkSize.h"
#include "Game/KT1/Host/DrawReads.h"
#include "Game/KT1/Host/Snapshot.h"
#include "System/float3.h"

namespace KT1 {

struct UnitView {
	int id = -1;
	int defId = 0;
	int team = 0;
	int allyTeam = 0;
	float3 drawPos;          // where the engine draws it this frame
	float3 drawMidPos;
	float3 axisX, axisY, axisZ;   // its model's unit axes: across, up, ahead
	float radius = 0.0f;
	float drawRadius = 0.0f;
	bool inLos = false;      // the local view sees it (always, with a full view)
	bool inRadar = false;
	bool hidden = false;     // not to be drawn: noDraw, or out of the world (transported inside)
	bool noMinimap = false;  // kept off the minimap (Spring.SetUnitNoMinimap)
	bool icon = false;       // the engine draws its icon in place of the model
};

// what a ray from a screen pixel meets, the rules of Spring.TraceScreenRay
struct RayHit {
	enum Kind : uint8_t { None, Sky, Ground, Unit, Feature };
	Kind kind = None;
	int unitId = -1;
	int featureId = -1;
	bool hasGround = false;
	float3 ground;           // where the ray meets the ground or water (also under a unit or feature)
};

class VisibleUnitOrder;

class DrawView {
public:
	// host: once per drawn frame, and at game end
	void BeginFrame(uint32_t drawFrame);
	void Reset();

	int UnitCapacity() const;                       // unit ids are 0 .. capacity - 1
	bool Alive(int id) const;
	bool Unit(int id, UnitView& out) const;         // false: dead or unknown
	const std::vector<int>& UnitIds() const;        // every live unit, ascending, as of this drawn frame
	int Step() const;                               // the sim step the view shows

	// view pixel (x from the left, y from the BOTTOM, as Spring.GetMouseState gives them); None: outside the view
	RayHit Trace(int x, int y) const;

	template<typename T> const Snapshot<T>* Snapshots() const { return SnapshotBoard::Get().Find<T>(); }

	// the viewer, teams and the ground (DrawViewUnits.cpp)
	ViewerView Viewer() const;
	int TeamCount() const;                                   // team ids are 0 .. count - 1
	int TeamAllyTeam(int team) const;                        // -1: no such team
	bool TeamsAllied(int a, int b) const;                    // AreTeamsAllied; false: no such team
	bool TeamColour(int team, float (&rgba)[4]) const;       // GetTeamColor; false: no such team
	// GetTeamUnits of an allied team (or any, with a full view), in the engine's order (not sorted); false: not readable
	bool TeamUnits(int team, std::vector<int>& out) const;
	// the share of an allied team's (or any, with a full view) mass or energy storage in use; false: not readable
	bool TeamStorageFill(int team, bool energy, float& out) const;
	float GroundHeight(float x, float z) const;              // GetGroundHeight, the unsynced height
	float GroundTop() const;                                 // no GroundHeight is above it
	// Unscoped LuaRules GetUnitsInSphere: true midpoints, all ally teams, excluding fake contacts and the supplied id.
	bool HasLuaRulesUnitInSphere(const float3& centre, float radius, int excluded) const;

	// units, as the viewer may read them (DrawViewUnits.cpp)
	// GetVisibleUnits(-1, nil, true) for the hosted bars. Preserve quad order and the caller's read permissions.
	void ReadVisibleUnitsInQuadOrder(int readAllyTeam, bool fullRead, VisibleUnitOrder& out) const;
	bool Visible(int id) const;                              // ValidUnitID: lives and the viewer sees it
	bool Exists(int id) const;                               // the id is in use, by a unit seen or not (no fact of it is given)
	// a live unit aboard a transporter (GetUnitTransporter); holderMoves: a carrier or a transport, not a landing pad
	bool Carried(int id, bool& holderMoves) const;
	bool Carried(int id) const { bool moves = false; return Carried(id, moves); }
	float Heading(int id) const;                             // a seen unit's GetUnitHeading in degrees; else 0
	bool Status(int id, UnitStatus& out) const;              // false: dead or not seen
	bool SeenLiveModel(int id, int defId) const;            // in sight, alive and not posing as another definition
	bool SeenDefId(int id, int& defId) const;                // Status's result and its defId alone, without the other reads
	bool UnitDrawState(int id, ObjectDrawState& out) const;
	// PARITY:06-018: an allied unit with a weapon whose def has customParams.render_fire_clock, reloading: the share done
	bool FireClock(int id, float& done) const;  // false: dead or not seen
	// GetUnitRulesParam: false when the unit is not seen, the name is unset, the viewer may not read it, or the value is
	// of the other kind. A boolean reads as 0 or 1.
	bool UnitRulesParam(int id, const std::string& name, float& out) const;
	bool UnitRulesParamText(int id, const std::string& name, std::string& out) const;
	// GetUnitCommands(id, max): the first max queued orders (a factory: the orders for its new units; max < 0: all);
	// false when the unit is not seen or not read as an ally (out left empty)
	bool UnitCommands(int id, int max, std::vector<CommandView>& out) const;

	// defs (DrawViewObjects.cpp). Ids are 1 .. count.
	int UnitDefCount() const;
	bool UnitDefInfo(int defId, UnitDefView& out) const;
	bool UnitDefParam(int defId, const std::string& key, std::string_view& out) const;   // false: no such def or key
	Core::HudMarks::Drawn UnitDefDrawn(int defId) const;     // the model's reach at rest; all 0: none
	float UnitDefModelHeight(int defId) const;               // loads the model the first time; 0: none
	float UnitDefModelRadius(int defId) const;               // UnitDefs[].radius: loads the model the first time; 0: none
	int FeatureDefCount() const;
	bool FeatureDefInfo(int defId, FeatureDefView& out) const;
	bool FeatureDefParam(int defId, const std::string& key, std::string_view& out) const;
	float FeatureDefModelRadius(int defId) const;            // loads the model the first time; 0: none

	// features (DrawViewObjects.cpp)
	int FeatureCapacity() const;                             // feature ids are 0 .. capacity - 1
	bool FeatureAlive(int id) const;                         // ValidFeatureID: lives AND the viewer sees it
	void FeatureIds(std::vector<int>& out) const;            // GetAllFeatures: those the viewer sees, ascending
	bool Feature(int id, FeatureView& out) const;            // false: dead or not seen
	bool FeatureModelSpan(int id, float& low, float& high) const;   // its model's lowest and highest y; false: no model, or not seen
	// any live feature, seen or not (GetFeatureEngineDrawMask): the draw state is this client's own
	bool FeatureDrawState(int id, ObjectDrawState& out) const;

	// Per-object GetVisibleProjectiles tests for a synced weapon; the caller supplies the candidate IDs.
	bool VisibleWeaponProjectile(int id) const;

private:
	mutable IdBits idBits;
	mutable std::vector<int> unitIds;
	mutable uint32_t idsFrame = 0;
	mutable bool idsValid = false;
	uint32_t frame = 0;
};

} // namespace KT1

#endif
