/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: copies of a player's own orders until they come back in the host's list. The host passes an order on
// unchanged, so a copy is found by its bytes. What has not come back when the host leaves is sent to the next one: no order is
// lost and none is carried out twice. No engine include.

#ifndef KT1_CORE_HOSTLEAVES_ORDERCOPIES_H
#define KT1_CORE_HOSTLEAVES_ORDERCOPIES_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iterator>
#include <utility>
#include <vector>

#include "Game/KT1/Core/HostLeaves/Journal.h"

namespace KT1::Core::HostLeaves {

class OrderCopies {
public:
	// The orders: selections, commands, a computer player's commands and gifts, and Lua messages. A pause, a speed change or a
	// chat line on its way is dropped; the player can press again.
	static bool Kept(uint8_t type) {
		switch (type) {
			case Type::COMMAND: case Type::SELECT: case Type::AICOMMAND: case Type::AICOMMANDS: case Type::AISHARE: case Type::LUAMSG: return true;
			default: return false;
		}
	}
	// what this player sends, also while there is no host to send it to
	void Sent(Bytes message) {
		if (message.empty() || !Kept(message[0])) return;
		if (waiting.size() >= MOST) {
			waiting.pop_front();
			++dropped;
		}
		waiting.emplace_back(message.begin(), message.end());
	}
	// every message of the list, as it is received. An order that comes back before an older one: the host refused the older one,
	// because the line keeps their order (an AI library has a line of its own there; we have none).
	void Came(Bytes message) {
		if (waiting.empty() || message.empty() || !Kept(message[0])) return;
		const auto it = std::find_if(waiting.begin(), waiting.end(),
			[&](const std::vector<uint8_t>& w) { return std::equal(w.begin(), w.end(), message.begin(), message.end()); });
		if (it != waiting.end()) waiting.erase(waiting.begin(), it + 1);
	}
	// once this player's list is filled up: the orders to send again, in their order. Sending them makes new copies
	std::vector<std::vector<uint8_t>> Take() {
		std::vector<std::vector<uint8_t>> out(std::make_move_iterator(waiting.begin()), std::make_move_iterator(waiting.end()));
		waiting.clear();
		return out;
	}
	std::size_t Waiting() const { return waiting.size(); }
	std::size_t Dropped() const { return dropped; }   // more than MOST waited: these were given up

private:
	static constexpr std::size_t MOST = 4096;   // DESIGN: a host that refuses everything must not fill the memory
	std::deque<std::vector<uint8_t>> waiting;
	std::size_t dropped = 0;
};

} // namespace KT1::Core::HostLeaves

#endif
