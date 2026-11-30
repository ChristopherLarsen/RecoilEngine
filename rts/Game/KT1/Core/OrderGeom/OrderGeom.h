/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: the order lines' geometry (WORLDDRAW D12/D13), a port of game-build code/LuaUI/hud/orderline_geom.lua.
// Engine-free: tested in Test/OrderGeom. Port step 1: the C++ matches today's Lua, numbers included (doubles, as Lua
// computes; constants built so -fsingle-precision-constant cannot round them). Values and their labels are the Lua's.
//
// Legs, groups, the ground-following polyline, rounded joints and curves, the instance writer (NF = 24 floats), the
// planned-path budget, power-of-two slots, families and markers per order kind. Functions the widgets no longer call
// (Junction, Alpha, FinalLineAlpha) are not ported.

#ifndef KT1_ORDER_GEOM_H
#define KT1_ORDER_GEOM_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace KT1::Core::OrderGeom {

// the constants (orderline_geom.lua G.*); each keeps the Lua's label
struct Consts {
	double STEP = 24;          // PLACEHOLDER: elmos between ground samples
	double LIFT = 5;           // PLACEHOLDER: elmos above the ground
	double TOL = 1.5;          // PLACEHOLDER: elmos a straight piece may leave the sampled ground
	double GROUP_R = 64;       // DESIGN: grid cell of the grouping lookup
	double SHARE_R = 8;        // DESIGN: order points this close count as the same point
	double GROUP_SPREAD = 800; // DESIGN: members this far from the group centre draw their own line
	double SMOOTH_TOL = 12;    // PLACEHOLDER: path nodes a straight cut passes this close to are dropped
	int CHAIKIN = 2;           // PLACEHOLDER: rounds of corner cutting
	double PATH_END_R = 160;   // elmos: a planned path counts for a leg when it ends this close to its target
	int MAX_INST = 16384;
	int NF = 24;               // floats per instance
	int PATH_PER_FRAME = 4;    // PLACEHOLDER: planned-path queries per frame
	int AHEAD_STEP = 2;        // nodes passed before a group's line is rebuilt
	double GROW_MAX = 10;      // DESIGN: the widest a shared line gets
	double JOINT_R = 48;       // DESIGN
	int JOINT_SEG = 16;        // DESIGN
	double JOINT_MID = 0.8;    // DESIGN (built as 8 / 10)
	double SHORT_GAP = 40;     // DESIGN
	double STOP_R = 12;        // DESIGN
	double DIRECT_MAX = 1024;  // the fork's DIRECT_MAX_DIST
	double DIRECT_STEP = 8;    // PLACEHOLDER
	double CURVE_STEP = 32;    // DESIGN
	int CURVE_MAX = 24;        // DESIGN
	double CURVE_ALPHA = 0.5;  // DESIGN
	double GLOW_W = 2.6;       // DESIGN
	double THIN = 0.2;         // DESIGN
	double THIN_MIN = 0.8;     // DESIGN
	double FAN_R = 16;         // DESIGN
	double FAN_GAP = 2.4;      // DESIGN
	double ETA_FAR_EPP = 3;    // DESIGN
	int LEG_BUDGET = 4000;     // DESIGN
	int SYNC_BEAT = 30;        // DESIGN: game frames between the regular rebuild
	double AIR_FIRST_W = 0.6;  // DESIGN
	int NODE_SHAPE = 2;        // DESIGN: a dot
	int SHAPE_DEFAULT = 2;     // DESIGN: a dot
	int SCRIPTED_MIN = 10000;  // DESIGN
	Consts();                  // sets the non-integer values from integers
};
const Consts& C();
Consts& MutableC();                // tests only (planted faults)

struct P3 { double x = 0, y = 0, z = 0; };
struct P4 { double x = 0, y = 0, z = 0, u = 0; };
using Poly = std::vector<P3>;
using Follow4 = std::vector<P4>;

// a leg of a queue: the Lua's { id, fam, tag, x, y, z, target, shape, anim, closing, ... }
struct Leg {
	int id = 0;            // the command id (negative: build)
	std::string fam;       // family name
	int tag = 0;
	double x = 0, y = 0, z = 0;
	bool hasY = true;      // Lua `y or 0`: false reads as 0
	int target = 0;        // the target unit (0 none)
	int shape = 0;
	bool anim = false;
	bool closing = false;
};

double GroupScale(int n);
double LineHalf(double base, int n);
inline double MarkerHalf(double base, int) { return base; }
double ThinHalf(double radius, bool hasRadius = true);

// rounded joints, in place (legs[i] ends where legs[i + 1] starts; at[i] rounds the joint between them)
void RoundJoints(std::vector<Poly>& legs, const std::vector<bool>& at);
Poly Ahead(const Poly& path, double ux, double uz);
bool ShortByGap(const Poly* path, const Leg& leg, int lowEnd, bool hasLowEnd = true);
bool OrdStop(const Leg& leg, double x, double z, P3& out);
Poly LegPoints(double sx, double sz, const Leg& leg, const Poly* path, bool shortPath);
Poly Smooth(const Poly& pts);
// Height(x, z) -> the ground; returns the followed polyline and the running length at its end (in u)
Follow4 Follow(const Poly& pts, const std::function<double(double, double)>& Height, double u0, double lift, double& uEnd);
inline Follow4 Follow(const Poly& pts, const std::function<double(double, double)>& Height, double u0 = 0) {
	double u; return Follow(pts, Height, u0, C().LIFT, u);
}

// ---- grouping
struct Group;
struct Entry {
	int unit = 0;
	double x = 0, z = 0;
	std::vector<Leg> legs;
	bool factory = false;
	bool air = false;
	std::string sig;
	Group* group = nullptr;
};
struct Group {
	std::vector<Entry*> members;
	int n = 0;
	double x = 0, z = 0;
	std::vector<Leg> legs;      // the mean legs (the leader's fields at the mean point)
	Entry* leader = nullptr;
	std::string cell;
	bool hasCell = false;
};
void Fit(Group& g);
class Grouper {
public:
	Group* Add(Entry& e);
	Group* Remove(Entry& e);
	const std::vector<Group*>& List() const { return list; }
private:
	std::vector<std::unique_ptr<Group>> owned;
	std::vector<Group*> list;
	std::unordered_map<std::string, std::vector<Group*>> cells;
};
struct SharedLineT { double x, z; int starts; const std::vector<Leg>* legs; };
inline SharedLineT SharedLine(const Group& g) { return {g.x, g.z, 0, &g.legs}; }

// ---- instances (NF floats each; buf grows as needed)
struct Instance {
	double x0, y0, z0, u0, x1, y1, z1, u1, r, g, b, a, w;
	int kind; bool anim, follow; double born; int shape, style;
};
int Put(std::vector<float>& buf, int n, const Instance& in);
struct Col { double r = 1, g = 1, b = 1, a = 1; };
int EmitRibbon(std::vector<float>& buf, int n, const Follow4& f, const Col& col, double born, double w, bool anim,
               double stop, bool follow, int style);
Follow4 TrimEnd(const Follow4& f, double d);
int EmitArrow(std::vector<float>& buf, int n, const Follow4& f, const Col& col, double born, double w, double len, int style);
int EmitNode(std::vector<float>& buf, int n, double x, double y, double z, const Col& col, double mw, bool follow);

int Nearest(const Poly* path, double x, double z);
std::string PathSig(const Poly* path);
bool DirectLine(double sx, double sz, double gx, double gz, int nCmds, const std::function<bool(double, double)>& Pass);

// planned paths with a budget of queries per frame
class Paths {
public:
	using QueryFn = std::function<std::shared_ptr<Poly>(int)>;
	using PosFn = std::function<bool(int, double&, double&)>;
	Paths(QueryFn q, PosFn p) : budget(C().PATH_PER_FRAME), query(std::move(q)), pos(std::move(p)) {}
	const Poly* Get(int unit);                        // nullptr: not read (budget spent) or no path
	std::vector<int> Frame(const std::vector<int>& units);
	void Forget(int unit) { cache.erase(unit); }
	bool Cached(int unit) const { return cache.count(unit) != 0; }
	int budget, used = 0, queries = 0, maxPerFrame = 0, rr = 0;
private:
	struct Cached_ { std::shared_ptr<Poly> path; std::string sig; int near = 0; };
	Cached_& Read(int unit);
	QueryFn query;
	PosFn pos;
	std::unordered_map<int, Cached_> cache;
};

// power-of-two slots over [0, max)
class Slots {
public:
	explicit Slots(int max_) : max(max_) {}
	bool Alloc(int n, int& first, int& cap);
	void Free(int first);
	void Reset() { free.clear(); size.clear(); high = 0; }
	int high = 0, max;
private:
	std::map<int, std::vector<int>> free;
	std::unordered_map<int, int> size;
};

// ---- connectors and curves
Poly ConnectorPoints(double sx, double sz, const std::vector<Leg>& legs, const std::vector<const P3*>* ends);
std::vector<Poly> Curve(const Poly& pts);

struct Intensity { double line, glow, marker; };
const Intensity& IntensityOf(const std::string& state);
struct Hue { double r, g, b, a; bool hasA; };
const std::map<std::string, Hue>& Palette(const std::string& name);

Poly PreviewPoints(double fx, double fz, double tx, double tz, const Poly* path);
std::vector<double> Eta(const std::vector<Poly>& polys, double speed, bool& known);

// families and markers per order kind (UI-153 v5 R1, R2, R4), from the engine's CMD ids
struct CmdIds {   // the engine's CMD table, as LuaUI's CMD gives it (0: absent)
	int MOVE = 0, PATROL = 0, FIGHT = 0, ATTACK = 0, AREA_ATTACK = 0, GUARD = 0, REPAIR = 0, RECLAIM = 0, RESTORE = 0,
	    RESURRECT = 0, CAPTURE = 0, LOAD_UNITS = 0, UNLOAD_UNITS = 0, LOAD_ONTO = 0, UNLOAD_UNIT = 0, MANUALFIRE = 0,
	    STOP = 0, SELFD = 0, WAIT = 0, TIMEWAIT = 0, DEATHWAIT = 0, SQUADWAIT = 0, GATHERWAIT = 0, STOCKPILE = 0;
};
struct GameIds { int amove = 39404, ferry = 39402, teleport = 39260, sacrifice = 39520, dock = 39500, tactical = 39510, strategic = 39511; };
const GameIds& CMD_IDS();
struct KindsT {
	std::map<int, std::string> FAMILY;
	std::map<int, int> SHAPE;
	std::map<int, bool> ANIMATED, FERRY;
	int SHAPE_BUILD = 105;
};
KindsT Kinds(const CmdIds& cmd);
std::map<int, bool> NoDraw(const CmdIds& cmd);
// family for a spatial order; returns false for an order that draws nothing; isDefault set for a default-style one
bool Kind(int id, const std::map<int, std::string>& families, const std::map<int, bool>& noDraw, std::string& fam, bool& isDefault);
struct DefInfo { bool isFactory = false, canStockpile = false; std::string name; };
bool ExcludedTarget(int id, const DefInfo* def, int guardID);

int FanLaneTimes2(const std::map<int, bool>& users, int gid);   // lane offset x2 (an integer), 0 when alone
double FanLane(const std::map<std::string, std::map<int, bool>>& users, const std::string& cell, int gid);
std::string FanCell(double x, double z);
Poly FanOffset(const Poly& pts, double off0, double off1);
bool EtaShown(const std::string& state, double epp);
int LegsPerUnit(int nUnits, int max, int min = 2);
Poly AttackPreviewPoints(double fx, double fz, double tx, double tz);
Follow4 AirFirstLeg(const Follow4& f, double air);
bool PatrolClosing(const std::vector<Leg>& legs, int patrolID, Leg& out);
std::vector<Poly> FootprintSides(double x, double z, double hx, double hz);
std::vector<Poly> Chevron(double x, double z, double fx, double fz, double r);
int PickWaypoint(const std::vector<Leg>& legs, double x, double z, double r, double* dist);   // 1-based, 0 none
double MarkerPickR(double markW, double epp, double lo, double hi);
bool ChainHovered(int leg, bool isMarker, int hoveredLeg);
std::map<int, bool> PreviewKinds(const CmdIds& cmd);
std::map<int, std::string> CommandGlyphs(const CmdIds& cmd);
std::string AckGlyph(const std::map<int, std::string>& map, int id);

} // namespace KT1::Core::OrderGeom

#endif
