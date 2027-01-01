/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the adapter's rule class, shared by KT1Placement.cpp (defs, the check, Lua, passes) and
// PlacementSteps.cpp (the Allow call-ins, units and props on a site, the per-frame watch). KT1Placement.cpp's header
// comment describes the rule.
#ifndef KT1_RULES_PLACEMENT_ADAPTER_H
#define KT1_RULES_PLACEMENT_ADAPTER_H

#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Placement/PlacementConfig.h"
#include "Game/KT1/Core/Placement/PlacementKinds.h"
#include "Game/KT1/Core/Placement/PlacementSite.h"
#include "Game/KT1/Core/Placement/PlacementState.h"
#include "Game/KT1/KT1Rule.h"

class CUnit;
class CFeature;
class CSolidObject;
struct Command;
struct UnitDef;
struct lua_State;

namespace KT1::Placement { bool SiteSkirt(int def, float x, float z, int facing, float& x1, float& z1, float& x2, float& z2); }

namespace KT1::PlacementImpl {

namespace P = Core::Placement;

constexpr const char* NAME = "Placement";
constexpr const char* PASS = "Structure place (KT1)";   // DESIGN: sorts with game_placement's "Structure placement" at its layer
constexpr double LAYER = -15;                            // KT1 lint: allow double a Lua gadget layer is a Lua number (game_placement.lua's)
constexpr const char* PROPS_PASS = "Map prop (KT1)";     // DESIGN: sorts just before map_props' "Map props" at its layer (S28 step 7)
constexpr double PROPS_LAYER = 5;                        // KT1 lint: allow double a Lua gadget layer is a Lua number (map_props.lua's)
constexpr float MARGIN = 64;                             // DESIGN: game_placement's search margin around a rectangle (elmos)
constexpr float SNAP_EPS = 0.01f;                        // DESIGN: the Lua's tolerance between our snap and the engine's
constexpr float ROUND = 0.5f;                            // DESIGN: seconds to whole steps, rounded (game_placement Every)
constexpr int CMD_UPGRADE = 39300;                       // DESIGN: eco_upgrade.lua's command (ECO-011)
constexpr int CMD_MOVE_ALT = 39404;                      // DESIGN: the game's attack-move
constexpr int HALF_PER_SQUARE = 4;                       // DESIGN: elmos per half engine square
constexpr unsigned PARAM_X = 0;                          // DESIGN: a build order's parameters x, y, z, facing
constexpr unsigned PARAM_Y = 1;                          // DESIGN
constexpr unsigned PARAM_Z = 2;                          // DESIGN
constexpr unsigned PARAM_FACING = 3;                     // DESIGN
constexpr int RECLAIM_TRIES = 20;                        // DESIGN: reclaim orders for one prop before it is just removed
constexpr unsigned BUILD_PARAMS = 3;                     // DESIGN: a build order with a position (the Lua's params[3])
// the Lua stack offsets of a call-in's arguments from the first one
constexpr int ARG_TEAM = 2;                              // DESIGN: AllowCommand teamID, AllowUnitCreation builderTeam
constexpr int ARG_CMD = 3;                               // DESIGN: AllowCommand cmdID; AllowUnitCreation x
constexpr int ARG_PARAMS = 4;                            // DESIGN: AllowCommand cmdParams; AllowFeatureBuildStep part
constexpr int ARG_OPTS = 5;                              // DESIGN: AllowCommand cmdOptions; AllowUnitCreation z
constexpr int ARG_FACING = 6;                            // DESIGN: AllowUnitCreation facing

// a structure kind's facts (game_placement.lua's per-kind tables)
struct DefRow {
	P::Kind kind;
	bool canFly = false;
	bool mobileBuild = false;   // customParams.need_mobile_build == "1": a structure kind that is mobile when finished
	bool hasPlace = false;
	float placeX = 0, placeZ = 0;
	int upgradeTo = -1;
	float buildDistance = 0;
};

using P::Blocking;
using P::ClearSite;
using P::ListRecord;
using P::PassStart;
using P::Site;

void WriteBlocking(CSolidObject& o, const Blocking& b);   // as Spring.SetUnitBlocking(u, unpack(state))

struct Cleared {
	std::vector<P::SiteUnit> units;
	P::Blockers b;
	std::vector<P::Planned> plan;
};

class PlacementRule : public Rule {
public:
	PlacementRule();

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;
	void ConfigValues(Data::Values& v) const override;
	void Start() override;
	uint32_t SaveVersion() const override;
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void PushLua(lua_State* L) override;

	// PlacementApi.h
	static PlacementRule* Live();   // the running rule, else nullptr
	void TakePoints(const std::vector<P::Deposit>& points, float cell);
	void GivePoints(std::vector<P::Deposit>& points, float& cell) const;
	void TakePays(bool on) { placementState.paysFeatureEnergy = on; }
	void StepAside(const CUnit& factory, int def, float x, float z);   // RR-13
	bool PadHeld(const CUnit& factory, int def, float x, float z) const;   // RR-13
	void DropRecords() { placementState.records.clear(); }
	const CUnit* SharedFrame(int def, int team, float x, float z, int facing) const;
	P::Reason Ground(int def, float x, float z, int facing) const;   // Check's part about the map and the ground
	const ::Command* QueuedOver(int def, float x, float z, int facing, int team, const std::function<bool(int)>& skip) const;

private:
	// KT1Placement.cpp
	void ReadDefs();
	const DefRow* Def(int def) const;
	bool IsStructure(int def) const;
	bool StructureOnSite(const CUnit& u) const;
	// a build order's def and snapped site; false: not a structure's order with a position
	bool BuildOrder(const ::Command& c, Site& out) const;
	void Snap(int def, float x, float z, int facing, float& bx, float& bz) const;
	P::Rect Rect(int def, float x, float z, int facing) const;
	P::Rect PlaceRect(int def, float x, float z, int facing) const;
	P::Rect UnitRect(const CUnit& u) const;
	P::Rect UnitPlaceRect(const CUnit& u) const;
	bool Outside(const P::Rect& r) const;
	const CUnit* StructureIn(const P::Rect& r, int except, int knower, int assistDef) const;
	const CUnit* Occupant(int def, float x, float z, int facing, int knower, int queuedTeam = -1, const CUnit** assist = nullptr) const;
	bool OnPoint(float x, float z, float hx, float hz, bool fine) const;
	bool SkirtOnDeposit(float bx, float bz, float hx, float hz) const;   // EC2: any deposit under the skirt round a snapped position
	bool OnHydroSite(const P::Kind& kind, float x, float z, int facing) const;   // DS-000247: by the kind's skirt snap
	std::vector<P::Deposit> hydroPoints;   // map data, read at Start
	friend bool SiteRefused(int def, float x, float z, int facing);   // PlacementApi.h
	friend bool StartBlocked(int def, int builder, int team, float x, float z, int facing);   // PlacementApi.h
	friend bool ClearsSite(int def, int builder, int team, float x, float z, int facing, CFeature*& next);   // PlacementApi.h
	friend bool ::KT1::Placement::SiteSkirt(int def, float x, float z, int facing, float& x1, float& z1, float& x2, float& z2);   // PlacementApi.h
	P::Reason Check(int team, int def, float x, float z, int facing, const CUnit* builder, bool known);
	void Refuse(int team, int builder, int def, P::Reason reason, float x, float z);
	void RefuseStart(int team, int builder, int def, float x, float z, int occupant);
	static PlacementRule* Self(lua_State* L);
	static int LPoints(lua_State* L);
	static int LDrain(lua_State* L);
	void Note(ListRecord r);

	// PlacementProps.cpp (S28 step 7): map_props' call-ins and GG.Placement's functions and fields
	bool PropCommand(lua_State* L, int first);
	bool PropStep(lua_State* L, int first);
	static int LSnap(lua_State* L);
	static int LCheck(lua_State* L);
	static int LHasBlocking(lua_State* L);
	bool HasBlocking(const P::Rect& r) const;
	static int LSiteClearing(lua_State* L);
	static int LWatched(lua_State* L);
	static int LLastOccupant(lua_State* L);
	static int LPaysFeatureEnergy(lua_State* L);
	static int LPropRefusals(lua_State* L);

	// PlacementSteps.cpp
	P::SiteUnit Record(const CUnit& u) const;
	std::vector<P::Rect> QueuedSites(const CUnit* builder) const;
	bool Free(float x, float z, const P::SiteUnit& su, const std::vector<P::Rect>& avoid) const;
	std::vector<P::SiteUnit> UnitsOn(const P::Rect& r) const;
	void MoveOut(const P::Rect& site, int def, const std::vector<P::Rect>& avoid, const std::vector<int>& move, Cleared& c);
	Cleared ClearUnits(int team, int def, float bx, float bz, int facing, const CUnit* builder, bool askBusy);
	int ClearProps(int def, const P::Rect& site, int builder, int onlyFeature = -1, int keep = -1);
	bool Reclaimable(const CFeature& f) const;
	CFeature* NextProp(int def, const P::Rect& site, int builder, int keep);
	bool ReclaimProps(int def, const P::Rect& site, int builder, int keep);
	int KeptWreck(int def, const P::Rect& site, int builder) const;
	void ClearPlants(const CUnit& building, int builder);
	bool SiteClearing(const CUnit& builder, const CFeature& f) const;
	bool AllowFeatureBuildStep(lua_State* L, int first);
	bool AllowCommand(lua_State* L, int first);
	bool Command(int unit, int team, int cmd, const std::vector<float>& params, bool shift, uint8_t coded);
	bool AllowUnitCreation(lua_State* L, int first, bool& drop);
	bool Creation(int def, int builder, int team, float x, float z, int facing, bool& drop);
	void UnitCreated(int unit, int def, int builder);
	void UnitDestroyed(int unit);
	void FeatureDestroyed(int feature);
	std::optional<Site> Front(const CUnit& u) const;
	bool FrontIs(const CUnit& u, int def, float x, float z, int facing) const;
	bool StillOrdered(const ClearSite& s) const;
	const CUnit* Blocker(const CUnit& builder, const Site& s, const CUnit** assist = nullptr) const;
	bool RedirectAssist(CUnit& builder, const Site& s, const CUnit& target, int building);
	void WatchFrame();
	void LetThroughFrame();
	void Frame(int frame);

	Core::Placement::PlacementConfig config;
	P::SiteValues siteValues;
	std::vector<DefRow> defs;
	int structures = 0;
	int watchEvery = 1;
	P::State placementState;
};

// Spring.GiveOrderToUnit from synced Lua; nothing in check mode
bool Give(CUnit* u, int id, const std::vector<float>& params, uint8_t options);

} // namespace KT1::PlacementImpl

#endif
