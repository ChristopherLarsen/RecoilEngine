/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: whether an order now given answers a player's. The order rules refuse a player's move and give it again at the
// place where the unit will rest, and an attack-move as its own order, while the player's is still being asked (AllowCommand).
// Such an order carries no player's number but stands for the click, so it may leave the click's mark. An order a rule gives at
// any other time may not. Draw-side only: set by CCommandAI::GiveCommand, read by the order marks, never by synced code.

#ifndef KT1_CORE_ORDERGEOM_PLAYERS_ORDER_H
#define KT1_CORE_ORDERGEOM_PLAYERS_ORDER_H

namespace KT1 {
namespace Core {
namespace OrderGeom {

class PlayersOrder {
public:
	explicit PlayersOrder(int player): before(asked) { asked = asked || player >= 0; }
	~PlayersOrder() { asked = before; }
	PlayersOrder(const PlayersOrder&) = delete;
	PlayersOrder& operator=(const PlayersOrder&) = delete;

	static bool Asked() { return asked; }

private:
	const bool before;
	static inline bool asked = false;
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
