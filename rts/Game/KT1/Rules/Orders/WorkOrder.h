/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Orders: the engine's commands for Core/Orders/WorkLink.h (DS-000042).

#ifndef KT1_RULES_ORDERS_WORK_ORDER_H
#define KT1_RULES_ORDERS_WORK_ORDER_H

#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/WorkLink.h"
#include "Sim/Units/CommandAI/Command.h"

// a queued command as Core/Orders/WorkLink.h reads it
template<class Cmd>
struct KT1WorkOrder {
	Cmd& c;
	uint32_t Tag() const { return c.GetTag(); }
	uint32_t Works() const { return c.GetKT1Works(); }
	void SetWorks(uint32_t tag) const { c.SetKT1Works(tag); }
	bool Internal() const { return c.IsInternalOrder(); }
	bool Owns() const { return c.GetID() == CMD_GUARD || c.GetID() == CMD_PATROL || c.GetID() == CMD_FIGHT || c.GetID() == KT1::Core::Orders::CUSTOM_GUARD_GROUND; }
	bool Patrol() const { return c.GetID() == CMD_PATROL && c.GetNumParams() >= 3; }
	bool Wait() const { return c.GetID() == CMD_WAIT; }
	template<class O> bool SameSpot(const O& o) const { return c.GetID() == CMD_FIGHT && c.GetNumParams() >= 3 && c.GetPos(0) == o.c.GetPos(0); }
	template<class O> void MoveTo(const O& o) const { for (int i = 0; i < 3; ++i) c.SetParam(i, o.c.GetParam(i)); }
};
template<class Queue, class Cmd>
struct KT1WorkQueue {
	Queue& q;
	size_t size() const { return q.size(); }
	KT1WorkOrder<Cmd> operator[](size_t i) const { return {q[i]}; }
};

// an internal order a rule has just put at the front works for what the next one works for, or is
template<class Queue>
void KT1LinkFront(Queue& q) {
	if (q.size() > 1 && q.front().IsInternalOrder()) q.front().SetKT1Works(KT1::Core::Orders::WorksFor(KT1WorkOrder<const Command>{q[1]}));
}

#endif
