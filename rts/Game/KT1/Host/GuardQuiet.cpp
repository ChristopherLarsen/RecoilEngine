/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "GuardQuiet.h"

#include "Game/KT1/Core/Orders/QueueRemoval.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesPort.h"
#include "Game/KT1/Draw/OrderLines/RibbonDraw.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "System/Config/ConfigHandler.h"

CONFIG(bool, KT1GuardQuiet).defaultValue(false).description("The interface is not told each time a guard's own walk is aimed anew.");

namespace KT1::GuardQuiet {

namespace {

constexpr int NONE = -1;
int aimed = NONE;

bool On() {                                  // read once a step
	static int step = NONE;
	static bool on = false;
	if (step != gs->frameNum) {
		step = gs->frameNum;
		on = configHandler->GetBool("KT1GuardQuiet");
	}
	return on;
}

bool Quiet(int unit) {
	if (aimed == NONE || unit != aimed) return false;
	if (auto* port = OrderLinesPort::Get()) port->Ribbon().Event(unit, false);
	return true;
}

} // namespace

void Begin(int unit) { aimed = On() ? unit : NONE; }
void End() { aimed = NONE; }

bool Given(int unit, const ::Command& order) {
	return (order.GetID() == CMD_REMOVE || order.GetID() == CMD_INSERT) && Quiet(unit);
}

// an order that really ends in between (the charge died, a target was taken) is told as ever
bool Done(int unit, const ::Command& order) {
	return Core::Orders::InterruptedOrder<::Command>::Is(order) && Quiet(unit);
}

} // namespace KT1::GuardQuiet
