/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the units one command goes to. The original gives a selection one command and hands its task the whole set of units; here
// each unit gets a copy, one call after the other. A door that gives one command to several units holds a OneCommand meanwhile, and a
// rule that asks for the set (MO10: the riders of one load) tells it by the number. Not Command::kt1IssueScope: that one also stops
// the shoving between its units (DS-000029). No engine include.

#ifndef KT1_CORE_ORDERS_ONE_COMMAND_H
#define KT1_CORE_ORDERS_ONE_COMMAND_H

#include <cstdint>

namespace KT1::Core::Orders {

class OneCommand {
public:
	OneCommand() : before(now) {
		if (++last == 0) ++last;
		now = last;
	}
	~OneCommand() { now = before; }
	OneCommand(const OneCommand&) = delete;
	OneCommand& operator=(const OneCommand&) = delete;
	// the command being given, 0: an order to one unit. Only good to compare with another of the same game step: not saved, and a
	// client that joined late counts from elsewhere
	static uint32_t Now() { return now; }
private:
	uint32_t before;
	static inline uint32_t now = 0, last = 0;
};

} // namespace KT1::Core::Orders

#endif
