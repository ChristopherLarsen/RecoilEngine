/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the computer opponent (ai_kardashev.lua; LUA-FREE family AI): its inputs. No engine include.
//
// Every number is float, as the Lua's (DetMath.h), and every expression is in the Lua's order of evaluation. The numbers
// in the code are the Lua's own (its DESIGN constants, named there); every tuning value comes from the game's tables
// through Config (data/kt1/ai.json; gamedata/ai_values, ai_jobs, ai_classes, the design templates).

#ifndef KT1_CORE_AI_TYPES_H
#define KT1_CORE_AI_TYPES_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Core/AI/AiLobby.h"
#include "Game/KT1/Core/AI/AiUnitFields.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "Game/KT1/Core/Placement/DepositCells.h"

namespace KT1::Core::AI {

constexpr int NONE = -1;   // DESIGN: no unit, def or team
constexpr float MU = 8;    // REQ OUT-0001: elmos of a map unit

// the unit kinds of the Lua's Kind(); None is its nil
enum class Kind : uint8_t {
	None, Cu, Engineer, FacLand, FacAir, FacNav, Strike, Abm, Naval, Gen, Trans, Mstor, Estor, Mfab, Aa, Pd, Mex, Scout, Arty,
	Land, Support, Air, Other, Radar, AaDef, AirPad, Count
};
constexpr size_t KINDS = static_cast<size_t>(Kind::Count);
constexpr size_t At(Kind k) { return static_cast<size_t>(k); }
const char* KindName(Kind k);
Kind KindNamed(std::string_view name);   // customParams ai_kind; Count: no such kind
inline bool IsFactory(Kind k) { return k == Kind::FacLand || k == Kind::FacAir || k == Kind::FacNav; }
inline bool IsCombat(Kind k) {
	return k == Kind::Land || k == Kind::Arty || k == Kind::Air || k == Kind::Aa || k == Kind::Support;
}

// the shared values (gamedata/ai_values.lua V.ai), by name
#define KT1_AI_VALUES(V) \
	V(engineer_cap) V(factory_retry) V(engineer_retask) V(first_attack_size) V(target_standoff) V(cheat_income) \
	V(structure_gap) V(max_factories) V(factory_every) V(first_factory_at) V(wave_growth) V(reinforce_min) V(wave_max) \
	V(staging_share) V(staging_wait) V(rally_ahead) V(defence_reach) V(defence_units) V(air_factory_as) V(upgrade_at) \
	V(upgrade_mex) V(upgrade_late) V(upgrade_mex_late) V(upgrade_every) V(upgrade_force) V(upgrade_hold) V(naval_after) \
	V(naval_reach) V(naval_depth) V(naval_upgrade_at) V(naval_upgrade_mex) V(carry_min) V(carry_standoff) V(naval_wave) \
	V(open_delay) V(expand_after) V(attack_after) V(held_rally_share) V(mfab_max) V(aa_reach) V(aa_hold) V(land_aa_unseen) \
	V(trans_early) V(trans_late) V(trans_late_at) V(water_line_share) V(water_cap_tier2) V(land_cap_water) \
	V(air_fighter_open) V(air_other_every) V(path_queries) V(path_budget) V(path_cell) V(path_ttl) V(path_cache_max) \
	V(path_candidates) V(path_goal_radius) V(path_reach_slack) V(counter_weight) V(react_delay) V(seen_hold) V(scan_every) \
	V(defence_pull) V(defence_ratio) V(defence_hold) V(expanders_max) V(expand_more_at) V(expand_income) V(contest_reach) \
	V(contest_bonus) V(carry_detour) V(joint_naval_min) V(strike_at) V(strike_income) V(strike_helpers) V(strike_max) \
	V(strike_cluster) V(ally_claim) V(scout_every) V(scout_points) V(stall_share) V(stall_after) V(store_after_fac) \
	V(stall_hold) V(cap_margin) V(threat_reach) V(threat_unit) V(eff_window) V(eff_stocked) V(income_bonus) \
	V(path_stage_margin) V(gather_radius) V(gather_cap)

struct Values {
#define KT1_AI_FIELD(name) float name = 0;
	KT1_AI_VALUES(KT1_AI_FIELD)
#undef KT1_AI_FIELD
	float* Find(const std::string& name);                       // nullptr: no such value
};
const std::vector<const char*>& ValueNames();

using Mix = std::map<std::string, float>;                       // role -> share

// gamedata/ai_jobs.lua's values
struct Gate { float mass = 0, energy = 0; };
struct EnemyAir { float over = 0, cap = 0, priority = 0; };
struct JobValues {
	struct Land1 { float assault = 0, withT2 = 0, withT3 = 0, artillery = 0, artilleryRatio = 0, antiAir = 0, antiAirRatio = 0, armyCap = 0; } land1;
	struct Land2 { float base = 0, baseT3 = 0, artilleryRatio = 0, shieldRatio = 0, flak = 0, flakRatio = 0, flakAirOver = 0, armyCap = 0; } land2;
	struct Land3 { float base = 0, artilleryRatio = 0, surfaceOver = 0, shieldRatio = 0; } land3;
	struct Air {
		float t1 = 0, t2 = 0, t3 = 0, fighterFactories = 0, torpedoNavalOver = 0;
		std::map<int, float> interceptor, interceptorCap;       // by tier
		std::vector<EnemyAir> enemyAir;
		std::map<int, float> transportCap;                      // by tier
	} air;
	struct Naval {
		float first = 0, firstSubs = 0, firstFrigates = 0, sub = 0, subRatio = 0, baseT1 = 0, t2 = 0, escortCruisersOver = 0;
		float finderSecondOver = 0, supportMax = 0, t3 = 0;
	} naval;
	bool t1FightersOnly = false;
	struct Response { std::map<int, float> land; float landFactories = 0, antiAir = 0, flakAirOver = 0; } response;
	std::map<std::string, Gate> economy;
	std::set<std::string> low, standard, styles;                // the groups of a setting (R12)
	const std::set<std::string>& Groups(const std::string& setting) const;
};

struct Weighted { std::string code; float weight = 0; };
// a faction's template (design data; none with the parity data)
std::string SideKey(std::string side);                          // a side name as a key: the engine lowers a team's, the tables do not

struct Template {
	struct Economy {
		std::optional<float> engineers;
		bool hasFactories = false;
		float land = 0, air = 0, naval = 0;
	};
	std::map<std::string, Economy> economy;                     // by map kind
	std::map<std::string, std::map<int, std::vector<Weighted>>> army;   // by map kind and tier
	bool hasNaval = false;
	std::map<int, std::vector<Weighted>> raid, escort;          // by tier
	std::optional<float> raidSize;                              // naval.raid[1].size
};

struct Def {
	bool known = false;
	Kind kind = Kind::None;
	float tier = 1;
	float size = 0;                                             // elmos: the placement rectangle's longer side
	bool place = false;                                         // it has a placement rectangle
	bool canMove = false, canFly = false, cantBeTransported = false, testOnly = false;
	float metalCost = 0, buildTime = 0, speed = 0;
	float makeMass = 0, makeEnergy = 0;                         // production per second, every source (AI-008 R1)
	int transportTier = 1;
	Ident::Unit ident;
	std::string name, code, move;                               // move: the move class; empty: none, or it flies
	bool hasCode = false;
	bool classed = false;                                       // in the AI vocabulary (ai_classes)
	std::string cls, domain;
	float clsTier = 0;
	std::string role;                                           // ai_roles; empty: none
	int upgradeTo = NONE;                                       // a factory's or extractor's upgrade
	std::vector<int> options;                                   // what it builds, in the engine's order, less the restricted
	UnitFields::Fields fields;                                   // 14-001: definition data, not saved
	bool mobileFactory = false;                                 // 14-051: owns a builder queue instead of a factory queue
	bool giantFactory = false;                                  // a Gantry: a structure that builds mobile fourth-tier units (MarkGiantFactories)
	bool gantryMade = false;                                    // a fighting giant on a Gantry's list
	bool armed = false;
	bool Giant() const { return known && tier == 4 && canMove && !testOnly; }
	bool Fights() const { return Giant() && armed; }
	bool Generates() const { return Giant() && !armed && (makeMass > 0 || makeEnergy > 0); }   // a mobile generator
};

struct Config {
	int fps = 30, framesPerTick = 3;                            // KT1 lint: allow frame-literal,number-label DESIGN: the Lua's number, not a frame count
	float mapX = 0, mapZ = 0;
	std::vector<Def> defs;                                      // by def id
	std::map<std::string, int> byCode;                          // the lowest def id of a code
	Values values;                                              // option overlays applied
	std::optional<Mix> baseMix;                                 // values.base_mix
	std::map<std::string, std::vector<std::pair<std::string, float>>> levels;
	std::map<int, std::string> settings;                        // by team
	std::set<int> cheats;
	Lobby lobby;                                                // the lobby's AI rows (15-038)
	JobValues jobs;
	std::map<std::string, std::string> roles;                   // class -> role
	std::vector<std::string> army;                              // the roles the picker chooses between
	Mix base;
	std::map<std::string, Mix> counter;                         // threat kind -> role -> weight
	std::map<std::string, Template> templates;                  // by SideKey
	const Template* TemplateOf(const std::string& side) const;   // nullptr: none
	std::vector<Placement::Deposit> points;
	float pointCell = 16;                                       // DESIGN: set by the adapter
	int strategicLaunch = 0;                                    // the silo's launch order; 0: no silos
	bool log = false;                                           // mod option ai_log
	const Def& DefAt(int id) const;
	bool ArmyRole(const std::string& role) const;
};

// Which structures are Gantries, from the build lists alone (those with a fighting giant); call it again whenever the lists change. The land, air and naval
// factories stay what they are, whatever they build.
void MarkGiantFactories(Config& c);
// The Gantry a builder offers for fighting units that it cannot build itself; NONE: none, or the builder's own list has them all.
int GantryFor(const Config& c, const Def& builder);

// an event (GG.AI.events): the Lua bridge keeps the list
struct Field {
	enum class Type : uint8_t { Number, Bool, Text } type = Type::Number;
	std::string key;
	float number = 0;
	bool flag = false;
	std::string text;
};
struct Event {
	std::string kind;
	int team = 0, frame = 0;
	std::vector<Field> fields;
	Event& N(const char* key, float v) { fields.push_back({Field::Type::Number, key, v, false, {}}); return *this; }
	Event& N(const char* key, int v) { return N(key, static_cast<float>(v)); }
	Event& B(const char* key, bool v) { fields.push_back({Field::Type::Bool, key, 0, v, {}}); return *this; }
	Event& S(const char* key, std::string v) { fields.push_back({Field::Type::Text, key, 0, false, std::move(v)}); return *this; }
};
std::string LogText(const Event& e);                            // mod option ai_log
std::string TraceText(const Event& e);                          // kt1_ai_trace: one format on both sides

struct Vec { float x = 0, y = 0, z = 0; };
struct Salvage { int orderId = NONE; float x = 0, z = 0, mass = 0, energy = 0; };
struct Order { int id = 0; bool hasParam = false; float param = 0; int tag = 0; bool internal = false; };   // internal: the engine's own work for the order behind it
struct MemoryRecord { int unit = NONE; float x = 0, z = 0; int def = NONE; bool dead = false; };
// PARITY:DS-000216 (UnitCapCheckLess): the army's cap cost against its own cap
inline bool NearCap(float used, float limit, float margin) { return used >= limit - margin; }

// income and expense per second; expense is what was asked for, before any rationing (DS-000215)
struct Store {
	float now = 0, size = 0, income = 0, expense = 0;

	// PARITY:DS-000215 (the platoon manager's economy trend, income over requested): a well-filled store counts as the most
	float Efficiency(float stocked) const {
		constexpr float MOST = 2.0f;          // DESIGN: the Lua's
		constexpr float NO_EXPENSE = 0.01f;   // DESIGN: the Lua's
		if (size > 0 && now >= stocked * size) return MOST;
		if (expense > NO_EXPENSE) return std::min(MOST, income / expense);
		return MOST;
	}
};
enum class Sight : uint8_t { NoTable, Other, Seen };            // GG.Int.state[ally]: none, not "seen", "seen"

// the engine as the rules see it: each call is the Lua callout it replaces
class World {
public:
	virtual ~World() = default;
	virtual int Frame() = 0;
	virtual float Height(float x, float z) = 0;
	virtual int DefOf(int unit) = 0;                            // NONE: no such unit
	virtual bool Dead(int unit) = 0;
	virtual int TeamOf(int unit) = 0;
	virtual Vec Position(int unit) = 0;
	virtual bool BeingBuilt(int unit) = 0;
	virtual float HealthShare(int) { return 1.0f; }
	virtual float BuildProgress(int unit) = 0;
	virtual bool Submerged(int) { return false; }               // ordered down (a submersible that is up: false)
	virtual std::vector<int> TeamUnits(int team) = 0;
	virtual std::vector<int> AllUnits() = 0;
	virtual std::vector<int> UnitsIn(float x, float z, float radius, int team) = 0;   // in the engine's order; team NONE: every
	virtual std::vector<Salvage> SalvageNear(int, float) { return {}; }
	virtual int CommandCount(int unit) = 0;                     // NONE: no such unit; a factory: its new units' orders
	virtual bool FirstCommand(int unit, Order& out) = 0;
	virtual bool FirstGiven(int unit, Order& out) { return FirstCommand(unit, out); }   // past the engine's own work
	virtual bool Paused(int) { return false; }                  // a pause is in front; a factory: of its production
	virtual int FactoryCommandCount(int unit) = 0;              // 0: not a factory
	virtual int Building(int unit) = 0;                         // what it builds now
	virtual int Transporter(int unit) = 0;
	virtual float Speed(int unit) = 0;
	virtual bool ScriptMoved(int unit) = 0;
	virtual bool InLos(int unit, int ally) = 0;
	virtual Sight Seen(int unit, int ally) = 0;
	virtual std::string SightName(int unit, int ally) = 0;      // as Lua's tostring
	virtual std::vector<MemoryRecord> Memory(int ally) = 0;     // ascending unit id
	virtual bool SuiteAllows(int, int) { return true; }
	virtual bool Barred(int, int) { return false; }             // (def, team) a support factory whose main factory does not stand
	virtual bool MayMake(int, int, int) { return true; }        // (factory, def, team) the tier rule on a factory's products
	virtual bool TestBuild(int def, const Vec& p) = 0;
	virtual Vec BuildPos(int def, const Vec& p) = 0;
	virtual bool PlacementRefuses(int def, const Vec& p, int team) = 0;   // PARITY:10-019 also refuses a site over a builder's queued one
	virtual bool RequestPath(const std::string& move, const Vec& from, const Vec& to, float radius, std::vector<Vec>& out) = 0;
	virtual bool CanStand(int def, const Vec& p) = 0;
	virtual bool CanStop(int def, const Vec& p) { return CanStand(def, p); }   // live footprint, including structures
	virtual Store Mass(int team) = 0;
	virtual Store Energy(int team) = 0;
	virtual float Income(int team, bool mass) = 0;
	virtual int UnitLimit(int team) = 0;
	// what the army has used of that limit; the game counts cap cost, not units (DS-000216)
	virtual float UnitsUsed(int team) { return static_cast<float>(TeamUnits(team).size()); }
	virtual int AllyOf(int team) = 0;
	virtual bool Allied(int a, int b) = 0;                      // as Spring.AreTeamsAllied(a, b)
	virtual std::vector<int> Teams() = 0;
	virtual int Gaia() = 0;
	virtual std::string Side(int team) = 0;
	virtual Vec StartPos(int team) = 0;
	virtual bool GivenStart(int team, float& x, float& z) = 0;  // GG.StartPos (random starts)
	virtual int Random(int n) = 0;                              // the synced math.random(n)
	virtual float Exp(float x) = 0;
	virtual float Cos(float x) = 0;
	virtual float Sin(float x) = 0;
	virtual bool Give(int unit, int cmd, const std::vector<float>& params, int opts) = 0;
	virtual void AddExtra(int unit, float mass, float energy) = 0;
	virtual void SetBuildRate(int, float) {}                    // a builder's or factory's build rate times k (15-038)
	virtual void SelectLoad(int transport, const std::vector<int>& cands, std::vector<int>& taken, std::vector<int>& left) = 0;
	virtual float SiloStore(int unit) = 0;                      // below 0: no silo
	virtual std::vector<int> UpgradeTasks() = 0;                // GG.EcoUpgrade.tasks, ascending
	virtual bool Upgrading(int unit) = 0;
	virtual std::string Dropped(int unit) = 0;                  // GG.OrdPickup.dropped, as Lua's tostring
	virtual void Emit(const Event& e) = 0;
	virtual void Log(const std::string& line) = 0;
};

// the engine's order ids (Command.h) and the game's
constexpr int CMD_WAIT = 5;   // DESIGN: the engine's
constexpr int CMD_STOP = 0, CMD_REMOVE = 2, CMD_MOVE = 10, CMD_PATROL = 15, CMD_FIGHT = 16, CMD_ATTACK = 20, CMD_GUARD = 25;   // DESIGN: the engine's
constexpr int CMD_REPAIR = 40, CMD_MOVE_STATE = 50, CMD_LOAD_UNITS = 75, CMD_UNLOAD_UNITS = 80;                // DESIGN: the engine's
constexpr int CMD_RECLAIM = 90;                                // DESIGN: the engine's
constexpr int CMD_UPGRADE = 39300;                              // DESIGN: eco_upgrade.lua (ECO-011)
constexpr int OPT_SHIFT = 32;                                   // DESIGN: the engine's SHIFT_KEY

} // namespace KT1::Core::AI

#endif
