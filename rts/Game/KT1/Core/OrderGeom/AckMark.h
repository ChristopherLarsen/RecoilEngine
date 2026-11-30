/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: the order acknowledgement mark (UI-156 v2), a port of game-build code/LuaUI/lib/ack_mark.lua. Engine-free.
// Which mark an order kind gets, its colour, its size on screen at a zoom and its timeline. The values are a config:
// the defaults are the Lua's DESIGN numbers; outside data=design the adapter fills them from the development roster
// (game/data/tables/gamedata/ack_values_roster.json) as the Lua does, then applies the owner's 2026-11-14 overrides
// (ApplyOwnerOverrides), as the Lua applies them after the roster.

#ifndef KT1_ORDER_GEOM_ACK_MARK_H
#define KT1_ORDER_GEOM_ACK_MARK_H

#include <array>
#include <map>
#include <string>

namespace KT1::Core::OrderGeom {

struct AckKind { std::array<double, 3> rgb{185, 170, 230}; bool hasRgb = false; double mid = 0; double gone = 0; bool hasGone = false; };
struct AckValues {
	double scaleNear = 62, scaleMid = 26, scaleFar = 16;                 // DESIGN: pixels per map unit at the three zooms
	double life = 0, defaultLife = 0, endScale = 0;                      // DESIGN (set in the constructor: 0.65, 0.7, 0.8)
	AckKind move;                                                        // DESIGN rgb 70,180,205; near 76, mid 56, far 46; gone 0.55
	double moveNear = 76, moveFar = 46;
	std::map<std::string, AckKind> kinds;                                // DESIGN (all)
	double fog = 0;                                                      // DESIGN 0.7
	std::map<std::string, bool> linear;
	double clampLo = 7, clampHi = 160;                                   // DESIGN
	double chevronWidth = 0;                                             // DESIGN 0.5
	AckValues();                                                         // the Lua's design table, before the owner's overrides
	void ApplyOwnerOverrides();                                          // owner 2026-11-14: white move mark, amove, linear, clamp, chevron
};
// the design values with the owner's overrides: what the Lua's M.V holds with data=design
AckValues DesignAckValues();

class AckMark {
public:
	explicit AckMark(AckValues v) : V(std::move(v)) {}
	// the mark kind of an order (command id), "" for the older glyph
	std::string Kind(int cmdID, bool ground) const;
	double SizePx(const std::string& kind, double s) const;
	double Life(const std::string& kind) const;
	static double GlyphScale(const std::string& kind);
	static double GlyphHalf(const std::string& kind);
	double DefaultLife() const { return V.defaultLife; }
	std::array<double, 3> Rgb(const std::string& kind) const;
	double Fog(bool inFog) const { return inFog ? V.fog : 1; }
	double ClampPx(double px) const;
	// strength and scale at an age in seconds; false after the life
	bool Frame(const std::string& kind, double age, double& alpha, double& scale) const;
	bool Direction(const double* xz, int n, double x, double z, double& dx, double& dz) const;
	// the chevron's two arms { x1, z1, x2, z2 } about the mark's centre
	std::array<std::array<double, 4>, 2> Chevron(double dx, double dz, double r) const;
	const AckValues& Values() const { return V; }
private:
	double Interp(double s) const;
	AckValues V;
};

} // namespace KT1::Core::OrderGeom

#endif
