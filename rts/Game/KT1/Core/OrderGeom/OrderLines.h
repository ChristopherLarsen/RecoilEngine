/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: the order lines widget's own rules (port of game-build code/LuaUI/Widgets/hud_orderlines.lua): its
// family table, the acknowledgement marks' list and timeline, the mark glyphs (Segs), the mark size on screen, the
// destination decal choice, the ETA labels' order and text, and the look choice. Engine-free: the adapter gives times
// (frame time, not the wall clock), resolved target points and screen measures.

#ifndef KT1_ORDER_GEOM_ORDER_LINES_H
#define KT1_ORDER_GEOM_ORDER_LINES_H

#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/AckMark.h"
#include "Game/KT1/Core/OrderGeom/OrderGeom.h"
#include "Game/KT1/Core/OrderGeom/QueueRally.h"

namespace KT1::Core::OrderGeom {

using Seg = std::array<double, 4>;   // x1, z1, x2, z2 in the ground plane about the mark's centre

// the widget's FAMILY table (hostile, special, movement, logistics, construction) from the engine's CMD ids
std::map<int, std::string> LinesFamily(const CmdIds& cmd);
// the mark's glyph segments of radius r; dir: the move chevron's direction { dx, dz } or null (none drawn)
std::vector<Seg> MarkSegs(const AckMark& am, const std::string& kind, double r, const double* dir);
bool Ringed(const std::string& kind);   // move, amove, patrol, guard, repair, ferry carry the ring
// the mark's size: pxu pixels per map unit at the mark, vsy the view height. false when pxu < 0.5 (not drawn)
bool MarkSize(const AckMark& am, const std::string& kind, double pxu, double scale, double vsy, double& px, double& r);

// the destination decal of a queued waypoint: what to draw
struct Decal { bool plain = false, ring = false, inner = false; std::vector<Seg> segs; };   // inner: patrol's 0.55 ring
Decal DestinationDecal(const AckMark& am, int cmdID, double waypointR = 7);

// an INSERT wraps a queued order: unwraps the player's (added at the end, -1) or returns false (nothing acknowledged)
bool UnwrapInsert(int stepID, int& cmdID, std::vector<double>& params);

struct Ack {
	double x = 0, y = 0, z = 0, t = 0;
	std::string family;
	int cmd = 0, def = 0, team = 0;   // def: a build order's unit def (cmd < 0), else 0
	bool ground = false, hasDir = false, firstDrawn = false, pinned = false;
	double dx = 0, dz = 0, age = 0;   // pinned: a test holds the mark at age
};
struct AckDraw { size_t index = 0; std::string kind; double alpha = 0, scale = 0, k = 0; };   // kind "": the older marks, k = age / life

class AckList {
public:
	AckList(const CmdIds& cmd, AckValues v);
	// UnitCommand, after the team check: false when it leaves no mark. target: resolves the (unwrapped) order's
	// params to a point as the Lua's Target; selXZ: the selected units' x,z, else the commanded unit's, for the chevron
	using Resolve = std::function<bool(const std::vector<double>&, V3&)>;
	bool OnCommand(int unit, int cmdID, std::vector<double> params, const Resolve& target, int team, double now,
	               const std::vector<double>& selXZ);
	// hud_formation's one mark at the press point; its units' slot orders then leave none for formWindow seconds
	void Formation(int cmdID, double x, double y, double z, int team, const std::vector<int>& units, double now);
	// the drawn frame: drops the expired, the first drawn frame starts the clock (UI-156 R4)
	void Frame(double now, std::vector<AckDraw>& out);
	const std::vector<Ack>& Acks() const { return acks; }
	std::vector<Ack>& MutableAcks() { return acks; }
	const AckMark& Mark() const { return AM; }
	double ackLife = double(7) / 10;   // DESIGN: a build order's model mark (path-decals item 5)
	double formWindow = 3;             // DESIGN
private:
	std::string Family(int id) const;
	CmdIds C;
	std::map<int, std::string> FAMILY;
	std::map<int, bool> NODRAW;
	AckMark AM;
	std::vector<Ack> acks;
	std::map<int, double> formUnits;
};

// ETA labels: rank (hovered, selected, normal) and the "m:ss" text
int EtaRank(const std::string& state);
std::string EtaText(double seconds);
// the look: "classic", "path" or "ribbon"; the first non-empty choice, classic without the ribbon widget
std::string Style(const std::string& override, const std::string& modOption, const std::string& profile, bool ribbonsOk);

} // namespace KT1::Core::OrderGeom

#endif
