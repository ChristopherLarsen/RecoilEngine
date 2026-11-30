/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the adapter's rule class, shared by KT1Placement.cpp (defs, the check, Lua, passes) and
// PlacementSteps.cpp (the Allow call-ins, units and props on a site, the per-frame watch). KT1Placement.cpp's header
// comment describes the rule.
#ifndef KT1_RULES_PLACEMENT_ADAPTER_H
#define KT1_RULES_PLACEMENT_ADAPTER_H

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Placement/PlacementConfig.h"
#include "Game/KT1/Core/Placement/PlacementKinds.h"
#include "Game/KT1/Core/Placement/PlacementSite.h"
#include "Game/KT1/KT1Rule.h"

class CUnit;
class CFeature;
class CSolidObject;
struct Command;
struct UnitDef;
struct lua_State;

namespace KT1::PlacementImpl {

namespace P = Core::Placement;

constexpr const char* NAME = "Placement";
constexpr const char* PASS = "Structure place (KT1)";   // DESIGN: sorts with game_placement's "Structure placement" at its layer
constexpr double LAYER = -15;                            // KT1 lint: allow double a Lua gadget layer is a Lua number (game_placement.lua's)
constexpr const char* PROPS_PASS = "Map prop (KT1)";     // DESIGN: sorts just before map_props' "Map props" at its layer (S28 step 7)
constexpr double PROPS_LAYER = 5;                        // KT1 lint: allow double a Lua gadget layer is a Lua number (map_props.lua's)
constexpr float MARGIN = 64;                             // DESIGN: game_placement's search margin around a rectangle (elmos)
constexpr float SAME = 1;                                // DESIGN: elmos within which a frame is "at the site" (the Lua's 1)
constexpr float SNAP_EPS = 0.01f;                        // DESIGN: the Lua's tolerance between our snap and the engine's
constexpr float ROUND = 0.5f;                            // DESIGN: seconds to whole steps, rounded (game_placement Every)
constexpr int CMD_UPGRADE = 39300;                       // DESIGN: eco_upgrade.lua's command (ECO-011)
constexpr int CMD_MOVE_ALT = 39404;                      // DESIGN: the game's own move command, counted as moving
constexpr int LET_HALF_CAP = 8;                          // DESIGN: the creation match is within min(8, half footprint) elmos
constexpr int HALF_PER_SQUARE = 4;                       // DESIGN: elmos per half engine square
constexpr unsigned PARAM_X = 0;                          // DESIGN: a build order's parameters x, y, z, facing
constexpr unsigned PARAM_Y = 1;                          // DESIGN
constexpr unsigned PARAM_Z = 2;                          // DESIGN
constexpr unsigned PARAM_FACING = 3;                     // DESIGN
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
	bool hasPlace = false;
	float placeX = 0, placeZ = 0;
	int upgradeTo = -1;
	float buildDistance = 0;
};

// a build order's site: a builder's front order (Front) or a watched one
struct Site {
	int def = 0;
	float x = 0, z = 0;
	int facing = 0;
	unsigned tag = 0;
	bool refused = false;
	int building = -1;
};

struct ClearSite {
	int builder = 0, team = 0, def = 0;
	float x = 0, z = 0;
	int facing = 0;
};

// Spring.GetUnitBlocking's values, to put back
struct Blocking {
	bool blocking = true, solid = true, projectiles = true, rays = true, crushable = false, enemyPush = false, heights = false;
};
Blocking ReadBlocking(const CSolidObject& o);
void WriteBlocking(CSolidObject& o, const Blocking& b);   // as Spring.SetUnitBlocking(u, unpack(state))

struct LetThrough {
	P::Rect site;
	std::vector<int> units;
	Blocking state;
};

struct PassStart {
	int def = 0;
	float x = 0, z = 0;
	P::Rect site;
	std::vector<int> units;
};

struct Cleared {
	std::vector<P::SiteUnit> units;
	P::Blockers b;
	std::vector<P::Planned> plan;
};

// one GG.Placement list record (refusals, moved, cleared, passed), handed to the gadget by Drain (S28 step 6)
struct ListRecord {
	char kind = 'r';                                    // r refusals, m moved, c cleared, p passed
	int team = -1, unit = -1, def = -1, builder = -1, frame = 0;
	float x = 0, z = 0;
	std::string text;                                   // the refusal reason, or the cleared feature's def name
};

class PlacementRule : public Rule {
public:
	PlacementRule();

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;
	void ConfigValues(Data::Values& v) const override;
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	void PushLua(lua_State* L) override;

private:
	// KT1Placement.cpp
	void ReadDefs();
	const DefRow* Def(int def) const;
	bool IsStructure(int def) const;
	// a build order's def and snapped site; false: not a structure's order with a position
	bool BuildOrder(const ::Command& c, Site& out) const;
	void Snap(int def, float x, float z, int facing, float& bx, float& bz) const;
	P::Rect Rect(int def, float x, float z, int facing) const;
	P::Rect PlaceRect(int def, float x, float z, int facing) const;
	P::Rect UnitRect(const CUnit& u) const;
	P::Rect UnitPlaceRect(const CUnit& u) const;
	bool Outside(const P::Rect& r) const;
	const CUnit* StructureIn(const P::Rect& r, int except, int knower, int assistDef, float ax, float az) const;
	const CUnit* Occupant(int def, float x, float z, int facing, int knower) const;
	bool OnPoint(float x, float z, float hx, float hz, bool fine) const;
	P::Reason Check(int team, int def, float x, float z, int facing, const CUnit* builder, bool known);
	void Refuse(int team, int builder, int def, P::Reason reason, float x, float z);
	static PlacementRule* Self(lua_State* L);
	static int LPoints(lua_State* L);
	static int LDrain(lua_State* L);
	void Note(ListRecord r);

	// PlacementProps.cpp (S28 step 7): map_props' call-ins and GG.Placement's functions and fields
	bool PropCommand(lua_State* L, int first);
	bool PropStep(lua_State* L, int first);
	static int LSnap(lua_State* L);
	static int LCheck(lua_State* L);
	static int LSiteClearing(lua_State* L);
	static int LWatched(lua_State* L);
	static int LLastOccupant(lua_State* L);
	static int LPaysFeatureEnergy(lua_State* L);
	static int LPropRefusals(lua_State* L);

	// PlacementSteps.cpp
	P::SiteUnit Record(const CUnit& u) const;
	std::vector<P::Rect> QueuedSites(const CUnit* builder) const;
	bool Free(float x, float z, const P::SiteUnit& su, const std::vector<P::Rect>& avoid) const;
	Cleared ClearUnits(int team, int def, float bx, float bz, int facing, const CUnit* builder);
	int ClearProps(int def, const P::Rect& site, int builder);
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
	bool StillOrdered(const ClearSite& s) const;
	const CUnit* Blocker(int builder, const Site& s) const;
	bool AssistFrame(CUnit& u, int def, const CUnit* occ);
	void WatchFrame();
	void LetThroughFrame();
	void Frame(int frame);

	Core::Placement::PlacementConfig config;
	P::SiteValues siteValues;
	std::vector<DefRow> defs;
	int structures = 0;
	int watchEvery = 1;
	int lastOccupant = -1;                              // GG.Placement.lastOccupant: the structure in the way, for the log
	std::vector<P::Deposit> points;
	float pointCell = 16;                               // PLACEHOLDER: game_eco's cell replaces it when Points is called
	bool havePoints = false;

	std::map<int, std::set<int>> ordered;               // builder -> features it was ordered by hand to reclaim
	std::map<int, std::optional<Site>> watched;         // GG.Placement.watched (false: nullopt)
	std::vector<ClearSite> clearNext;                   // sites placed this frame: their units move next frame
	std::vector<std::pair<int, Blocking>> passing;      // own units let through for one frame
	std::map<int, LetThrough> letThrough;               // structure -> the units it lets through
	std::optional<PassStart> passStart;                 // the start being allowed
	std::map<int, int> createdBy;                       // structure -> the builder that started it
	std::map<int, std::string> waiting;                 // builder -> site key, to log a wait once
	std::vector<ListRecord> records;                        // not yet drained into GG.Placement
	bool paysFeatureEnergy = false;                     // GG.Eco.paysFeatureEnergy, handed by game_placement (map_props R2)
	bool propsHanded = false;                           // a game with step 7 handed it: the props pass answers (else map_props does)
	int propFixed = 0, propEnergyOnly = 0;              // GG.MapProps.refusals: fixed, energy_only
};

// Spring.GiveOrderToUnit from synced Lua; nothing in check mode
bool Give(CUnit* u, int id, const std::vector<float>& params, uint8_t options);

} // namespace KT1::PlacementImpl

#endif
