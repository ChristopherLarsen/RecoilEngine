/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: replace/append feedback (port of game-build code/LuaUI/Widgets/hud_queuefeedback.lua) and the factory
// rally decal (port of hud_rally.lua). Engine-free: times are seconds passed in by the adapter (the Lua read the wall
// clock; the port takes the frame's time, WORLDDRAW.md), points and rally orders come from the adapter.

#ifndef KT1_ORDER_GEOM_QUEUE_RALLY_H
#define KT1_ORDER_GEOM_QUEUE_RALLY_H

#include <array>
#include <map>
#include <string>
#include <vector>

namespace KT1::Core::OrderGeom {

using V3 = std::array<double, 3>;
using XZ = std::array<double, 2>;

struct QueueFeedbackValues {
	double replaceS = double(6) / 10;   // DESIGN: the replaced route's fade-out
	double appendS = double(8) / 10;    // DESIGN: the appended order's ring and number
	int maxUnits = 48;                  // PLACEHOLDER: selected units watched
	int maxPoints = 16;                 // PLACEHOLDER: points kept per route
	double dedupS = double(5) / 100;    // the Lua's 0.05 s (one order to many units draws once)
	double appendNear = 16;             // the Lua's 16 elmos
};

struct Ghost { std::string key; double t = 0; std::vector<V3> pts; };
struct Append { double t = 0; V3 p{}; int n = 0; };
// per live ghost, newest last as the Lua walks them backwards: line alpha, lift (elmos), waypoint circle radius
struct GhostDraw { size_t index = 0; double alpha = 0, sink = 0, ring = 0; };
// per live append: alpha, ring radius, text lift in px before the HUD scale
struct AppendDraw { size_t index = 0; double alpha = 0, ring = 0, textDy = 0; };

// the route key: "x:z|..." of the points after the first, in 8-elmo cells (the Lua's %d of math.floor)
std::string RouteKey(const std::vector<V3>& pts);

class QueueFeedback {
public:
	explicit QueueFeedback(QueueFeedbackValues v = {}) : V(v) {}
	// the selected units' routes as of this frame (unit position first, then the queued points), at most maxUnits
	void SetLast(std::map<int, std::vector<V3>> routes) { last = std::move(routes); }
	bool Watched(int unit) const { return last.count(unit) != 0; }
	// one order to a watched unit of ours (state orders are filtered by the adapter): shift appends at point with
	// place queueLen + 1, otherwise the last route is ghosted; a shift build order (cmdID < 0) shows nothing
	void OnCommand(int unit, bool shift, bool build, const V3* point, int queueLen, double now);
	// drops the expired entries (as DrawWorld does) and returns what to draw now
	void Frame(double now, std::vector<GhostDraw>& g, std::vector<AppendDraw>& a);
	const std::vector<Ghost>& Ghosts() const { return ghosts; }
	const std::vector<Append>& Appends() const { return appends; }
	int replaced = 0, appended = 0;
	const QueueFeedbackValues V;
private:
	std::map<int, std::vector<V3>> last;
	std::vector<Ghost> ghosts;
	std::vector<Append> appends;
};

// the rally family: move, fight, 39404, attack, patrol, guard, repair, reclaim
bool RallyFamily(int cmdID);
struct RallyOrder { int id = 0; bool hasPoint = false; V3 p{}; };   // the adapter resolves a target to its position
struct Rally { V3 p{}; int cmd = 0; int n = 0; };
// the last family order with a point; n: how many family orders had one. false when none
bool RallyOf(const std::vector<RallyOrder>& orders, Rally& out);
std::string RallyKey(const Rally* r);                // "%d:%.0f:%.0f" of n, x, z; "" for none

struct RallyValues {
	double riseS = double(45) / 100;     // DESIGN: a newly set flag rises over this
	int maxFactories = 64;               // PLACEHOLDER
	double decalD = double(25) / 10 * 8; // PLACEHOLDER: 2.5 map units across
	double alpha = double(8) / 10;       // PLACEHOLDER
	double ringW = double(16) / 10;      // DESIGN
	int ringSeg = 40;                    // DESIGN
	double lift = double(6) / 10;        // DESIGN: above max(ground, 0)
};
class RallyMarks {
public:
	explicit RallyMarks(RallyValues v = {}) : V(v) {}
	void OnRallyOrder(int fac, double now) { risen[fac] = now; }
	void OnDestroyed(int fac) { risen.erase(fac); lastKey.erase(fac); }
	void OnClear(int fac) { risen.erase(fac); }
	// one selected factory this frame (r null: no rally): false when nothing is drawn, else the decal scale k
	bool Frame(int fac, const Rally* r, double now, double& k);
	bool Rising(int fac) const { return risen.count(fac) != 0; }
	// the decal in x,z: ring strip (outer, inner per step), pole quad, pennant triangle; y is the adapter's H()
	void Decal(double x, double z, double k, std::vector<XZ>& ring, std::vector<XZ>& pole, std::vector<XZ>& pennant) const;
	const RallyValues V;
private:
	std::map<int, double> risen;
	std::map<int, std::string> lastKey;
};

} // namespace KT1::Core::OrderGeom

#endif
