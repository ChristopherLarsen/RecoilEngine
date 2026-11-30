/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13: the order ribbons (hud_orderribbons.lua's ribbon look) drawn by the engine. The book-keeping is
// Core/OrderGeom/RibbonBook.h; this half reads the engine (DrawView, FrameFacts) for it and draws its buffer with the widget's
// shader, state and uniforms, in the widget's place (hud_orderlines DrawWorld calls WG.hudOrderRibbons.Draw, which calls
// Spring.KT1.OrderLines.DrawRibbons).

#ifndef KT1_DRAW_ORDERLINES_RIBBON_DRAW_H
#define KT1_DRAW_ORDERLINES_RIBBON_DRAW_H

#include <memory>
#include <vector>

struct lua_State;

namespace KT1 {

class DrawView;
class FrameFacts;

namespace OrderLinesRibbons {

// what the widget hands each frame (until FRAME owns them): the profile's look and the view's scale
struct Inputs {
	bool oldHues = false;        // profile orderhues "old"
	float width = 1, opacity = 1, anim = 1;   // profile orderwidth, orderopacity, orderanim (tune)
	float time = 0;              // params.x (drawn sim time, 0 with reduce motion; the shader reads no time)
	float epp = 0;               // WG.stratZoom.ElmosPerPixel() (0: none)
	float lepp = 0;              // the widget's own elmos per pixel at the view's centre
	float viewH = 0;             // Spring.GetViewGeometry's height
	bool rallyMarkers = false;   // no hud_rally: a factory's line ends in a rally marker
	bool shadows = false;        // the widget's shadow-sampling shader is in use (Shadows on)
	bool shown = false;          // GEOM.ShownUnits: the key held or the check's force
	bool fresh = false;          // the widget (re)started or drew the path look since: start the book again, as the Lua does
};

class Ribbons {
public:
	Ribbons();
	~Ribbons();
	void Event(int unit, bool gone);       // UnitCommand, UnitCmdDone, UnitIdle; UnitDestroyed (gone)
	void Resume();                         // the system came back on: every queue read again
	void Kill();                           // GL objects released (game end, reload)
	// the frame's work and draw: 1 drawn, 0 nothing to draw, -1 the engine cannot draw them (no GL4 shader)
	int Draw(const DrawView& view, const FrameFacts& facts, const Inputs& in);
	int Lines() const;
	int Rallies() const;
	int Instances() const;
	int GroupKeyOf(int unit) const;        // checks: (slot + 1), + selected, - normal; 0: none

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

// Spring.KT1.OrderLines.DrawRibbons{ ... } and RibbonEvent(unit, gone), for KT1OrderLines.cpp's table
int LuaDrawRibbons(lua_State* L, Ribbons& r, const DrawView* view, bool active);
int LuaRibbonEvent(lua_State* L, Ribbons& r);

} // namespace OrderLinesRibbons
} // namespace KT1

#endif
