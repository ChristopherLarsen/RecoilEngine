/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: marks the order the computer player is giving now. It carries no player number, as a rule's own automatic order, but it is
// a decision like a player's: a group order that still waits its turn must not replace it (Formations, kt1orderspread). Synced code only.

#ifndef KT1_CORE_ORDERS_AI_ORDER_H
#define KT1_CORE_ORDERS_AI_ORDER_H

#include <cstdint>

namespace KT1::Core::Orders {

class AiOrder {
public:
	explicit AiOrder(int32_t to): before(unit) { unit = to; }
	~AiOrder() { unit = before; }
	AiOrder(const AiOrder&) = delete;
	AiOrder& operator=(const AiOrder&) = delete;

	static bool For(int32_t id) { return id >= 0 && unit == id; }

private:
	const int32_t before;
	static inline int32_t unit = -1;   // DESIGN: -1 none
};

} // namespace KT1::Core::Orders

#endif
