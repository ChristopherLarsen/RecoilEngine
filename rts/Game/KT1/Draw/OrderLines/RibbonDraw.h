/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13: the order ribbons (hud_orderribbons.lua's ribbon look) drawn by the engine. The book-keeping is
// Core/OrderGeom/RibbonBook.h; this half reads the engine (DrawView, FrameFacts) for it and draws its buffer with the widget's
// shader, state and uniforms, in the widget's place (hud_orderlines DrawWorld calls WG.hudOrderRibbons.Draw, which calls
// Spring.KT1.OrderLines.DrawRibbons).

#ifndef KT1_DRAW_ORDERLINES_RIBBON_DRAW_H
#define KT1_DRAW_ORDERLINES_RIBBON_DRAW_H

#include <array>
#include <memory>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonPreview.h"

struct lua_State;

namespace KT1 {

class DrawView;
class FrameFacts;

namespace OrderLinesRibbons {

// The bounded Lua work tape used only by a solo D13 capture.
struct ReplayDebit { int kind, key; double milliseconds; };
struct ScheduleReplay {
	bool active = false, frozen = false, submit = false;
	std::vector<int> units;
	std::vector<ReplayDebit> debits;
};

// what the widget hands each frame (until FRAME owns them): the profile's look and the view's scale
struct Inputs {
	bool pathLook = false;      // the queued Path style, after the game recognizes the native capability
	bool oldHues = false;        // profile orderhues "old"
	float width = 1, opacity = 1, anim = 1;   // profile orderwidth, orderopacity, orderanim (tune)
	float time = 0;              // params.x (drawn sim time, 0 with reduce motion; the shader reads no time)
	float epp = 0;               // WG.stratZoom.ElmosPerPixel() (0: none)
	float lepp = 0;              // the widget's own elmos per pixel at the view's centre
	float viewH = 0;             // Spring.GetViewGeometry's height
	bool rallyMarkers = false;   // no hud_rally: a factory's line ends in a rally marker
	bool shadows = false;        // the widget's shadow-sampling shader is in use (Shadows on)
	bool shown = false;          // GEOM.ShownUnits: the key held or the check's force
	bool fresh = false;          // the widget restarted or Lua rendered since the engine last drew
	bool sameWidget = false;     // on fallback return, regroup while keeping the path cache; old callers retain the full reset
	bool queue = false;          // the queue key held (hud_orderlines QueueKey): the move preview shows only then
	bool drawPathPreview = false;   // PARITY:ui_DrawPathPreview, off: the preview line
	bool pathPreview = false;       // PARITY:ui_PathPreview, off: that line follows the planned path
	bool probeCaptureQueues = false; // opt-in: queue and hover witness on each capture draw
	bool probeMidInstances = false;  // opt-in: read the ribbon VBO on the designated capture draw
	int probePathUnit = -1;      // opt-in: first-leg inputs, reported at the captured submission
	ScheduleReplay replay;
	Core::OrderGeom::PreviewCommandInput previewCommand;
	std::vector<int> previewSelection;  // ordered selection handed over by hud_orderribbons
	bool forced = false;         // the checks' forced placement (WG.hudOrderRibbons.previewAt): its command and point
	float forcedX = 0, forcedZ = 0;
};

// a preview range's uniforms (the widget's U calls for it); a preview draws at the selected intensity
struct RangeUniforms { std::array<float, 4> params{}, zoom{}, tune{}, look{}; };

class Previews;   // RibbonPreviewDraw.h

class Ribbons {
public:
	Ribbons();
	~Ribbons();
	void Event(int unit, bool gone);       // UnitCommand, UnitCmdDone, UnitIdle; UnitDestroyed (gone)
	void BeaconCreated();                  // UnitCreated of a ferry beacon: the routes are read again
	int Ferries() const;                   // ferry routes drawn
	void Resume();                         // the system came back on: every queue read again
	void Kill();                           // GL objects released (game end, reload)
	// the frame's work and draw: 1 drawn, 0 nothing to draw, -1 the engine cannot draw them (no GL4 shader)
	int Draw(const DrawView& view, const FrameFacts& facts, const Inputs& in);
	int Lines() const;
	int Rallies() const;
	int Instances() const;
	int GroupKeyOf(int unit) const;        // checks: (slot + 1), + selected, - normal; 0: none
	// checks (UI-153 dev readback): the book's CPU copy of the instance buffer and each instance's unit (-1: none)
	const std::vector<Core::OrderGeom::Instance>& BookInstances() const;
	const std::vector<int>& BookUnits() const;
	int HoverKey() const;                  // checks: the hovered slot key (0: none) and leg (0: none, else 1-based), as the shader gets them
	int HoverLeg() const;
	unsigned WaypointRevision() const;
	std::vector<Core::OrderGeom::Group> LabelGroups(const DrawView& view, const FrameFacts& facts,
		std::vector<Core::OrderGeom::Entry>& entries, int hover) const;
	// the previews (RibbonPreviewDraw.cpp) in this buffer: the shader and buffer made (false: cannot draw); Epoch changes when the
	// buffer is made again (each range is written again); a range written (no unit data); a range drawn at the selected intensity
	Previews& Preview();
	bool Ready(bool shadows);
	int Epoch() const;
	void WriteRange(int first, const std::vector<Core::OrderGeom::Instance>& inst);
	void DrawRange(int first, int count, const RangeUniforms& u, bool shadows);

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
