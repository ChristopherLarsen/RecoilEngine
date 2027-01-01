/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: whether an order now given answers a player's. The order rules refuse a player's move and give it again at the
// place where the unit will rest, and an attack-move as its own order, while the player's is still being asked (AllowCommand).
// Such an order carries no player's number but stands for the click, so it may leave the click's mark. An order a rule gives at
// any other time may not. Set by CCommandAI::GiveCommand. Asked is read by the formation rules too (synced): it counts whatever
// carries a player's number. Clicked and Giver are for the marks alone.
// The engine gives its own orders (a factory's to the unit it made, a stop) in the name of the team's leader. Own marks them:
// by the number they would count as that player's, and a new unit's way out would show a click's mark (playtest 1291 item 33).

#ifndef KT1_CORE_ORDERGEOM_PLAYERS_ORDER_H
#define KT1_CORE_ORDERGEOM_PLAYERS_ORDER_H

namespace KT1 {
namespace Core {
namespace OrderGeom {

class PlayersOrder {
public:
	explicit PlayersOrder(int player): before(asked), clickedBefore(clicked) {
		asked = asked || player >= 0;
		clicked = clicked || Giver(player) >= 0;
	}
	~PlayersOrder() { asked = before; clicked = clickedBefore; }
	PlayersOrder(const PlayersOrder&) = delete;
	PlayersOrder& operator=(const PlayersOrder&) = delete;

	static bool Asked() { return asked; }
	static bool Clicked() { return clicked; }                        // as Asked, without the engine's own orders
	static int Giver(int player) { return engines ? -1 : player; }   // who gave the order now told of; -1: no player

	struct Own {                                                     // while one lives, the order given is the engine's own
		Own(): before(engines) { engines = true; }
		~Own() { engines = before; }
		Own(const Own&) = delete;
		Own& operator=(const Own&) = delete;
		const bool before;
	};

private:
	const bool before, clickedBefore;
	static inline bool asked = false, clicked = false, engines = false;
};

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
