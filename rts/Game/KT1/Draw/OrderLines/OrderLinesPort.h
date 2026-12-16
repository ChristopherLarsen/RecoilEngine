/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines: what the native order-lines panel (UI/HudOrderLines) asks of it, inside its world draw call-in.

#ifndef KT1_DRAW_ORDERLINES_PORT_H
#define KT1_DRAW_ORDERLINES_PORT_H

#include <vector>

#include "Game/KT1/Core/OrderGeom/AckMark.h"
#include "Game/KT1/Core/OrderGeom/ClassicLines.h"
#include "Game/KT1/Core/OrderGeom/QueueFeedback.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesLua.h"
#include "Game/KT1/Draw/OrderLines/RibbonDraw.h"
#include "Game/KT1/Host/DrawView.h"

namespace KT1 {

class OrderLinesPort {
public:
	struct WidgetView { bool set = false, hidden = false, held = false, force = false, classic = false, oldHues = false; };
	static OrderLinesPort* Get();   // null: no system
	virtual ~OrderLinesPort() = default;

	Core::OrderGeom::PendingOrders<CommandView> pending;

	virtual bool On() const = 0;                    // it draws, and the frame's facts are in
	virtual const DrawView* View() const = 0;       // null before the first drawn frame
	virtual void SetView(const WidgetView& v) = 0;
	virtual const Core::OrderGeom::AckValues& MarkValues() const = 0;
	virtual int DrawMarks(const std::vector<OrderLinesLua::Mark>& list) = 0;
	virtual OrderLinesRibbons::Ribbons& Ribbon() = 0;
	virtual void Entries(const DrawView& view, const std::vector<int>& list, std::vector<Core::OrderGeom::Entry>& out) = 0;
	virtual bool Place(const CommandView& c, float3& out) const = 0;   // an order's point, as the lines draw it
	virtual Core::OrderGeom::QueueFeedback& Queue() = 0;
	virtual void QueueOn(bool on) = 0;              // the queue feedback is native
	virtual void DrawQueue(Core::OrderGeom::LuaNumber now) = 0;
};

} // namespace KT1

#endif
