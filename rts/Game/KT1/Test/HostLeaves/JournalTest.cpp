/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/HostLeaves/Journal.h"
#include "Game/KT1/Core/HostLeaves/OrderCopies.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cstring>

using namespace KT1::Core::HostLeaves;
using Message = std::vector<uint8_t>;

namespace {

Message KeyFrame(int32_t step) {
	Message m(1 + sizeof(step), Type::KEYFRAME);
	std::memcpy(m.data() + 1, &step, sizeof(step));
	return m;
}
Message Order(uint8_t player, uint8_t what, std::size_t length = 8) {
	Message m(length, what);
	m[0] = Type::COMMAND;
	m[3] = player;
	return m;
}
std::vector<Message> Rest(const Journal& j, Position from, bool* found = nullptr) {
	std::vector<Message> out;
	const bool ok = j.After(from, [&](Bytes m) { out.emplace_back(m.begin(), m.end()); });
	if (found) *found = ok;
	return out;
}

} // namespace

KT1_CASE("HOSTLEAVES-PLACE", "a place is the step and the messages after it; what one player alone may get does not count") {
	Journal j;
	KT1_CHECK((j.End() == Position{-1, 0}));
	j.Add(KeyFrame(0));
	KT1_CHECK((j.End() == Position{0, 0}));
	j.Add(Message{Type::NEW_FRAME});
	j.Add(Order(1, 7));
	j.Add(Order(1, 8));
	KT1_CHECK((j.End() == Position{1, 2}));
	for (const uint8_t t : {Type::PING, Type::SYSTEMMSG, Type::GAME_FRAME_PROGRESS, Type::SETPLAYERNUM, Type::QUIT, Type::GAMEDATA})
		KT1_CHECK(!j.Add(Message{t, 0, 0}));
	KT1_CHECK(!j.Add(Message{}));
	KT1_CHECK((j.End() == Position{1, 2}));
	j.Add(KeyFrame(2));
	KT1_CHECK((j.End() == Position{2, 0}));
	KT1_CHECK((Position{2, 0} > Position{1, 9} && Position{1, 1} < Position{1, 2}));
}

KT1_CASE("HOSTLEAVES-REST", "from any place the rest of the list comes back as it was, across blocks and with long messages") {
	Journal j;
	std::vector<Message> all;
	std::vector<Position> places;
	for (int32_t step = 0; step < 2000; ++step) {
		std::vector<Message> now{step % 16 == 0 ? KeyFrame(step) : Message{Type::NEW_FRAME}};
		if (step % 5 == 0) now.push_back(Order(step % 4, step % 251, 8 + step % 300));
		if (step == 777) now.push_back(Order(1, 1, 70000));   // longer than a block
		for (const Message& m : now) {
			KT1_CHECK(j.Add(m));
			all.push_back(m);
			places.push_back(j.End());
		}
	}
	for (std::size_t i = 0; i < places.size(); i += 37) {
		bool found = false;
		const auto rest = Rest(j, places[i], &found);
		KT1_CHECK(found && rest == std::vector<Message>(all.begin() + i + 1, all.end()));
	}
	bool found = false;
	KT1_CHECK(Rest(j, Position{}, &found) == all && found);
	KT1_CHECK(Rest(j, j.End(), &found).empty() && found);
	Rest(j, {j.End().step + 1, 0}, &found);      // further than this list
	KT1_CHECK(!found);
	Rest(j, {100, 50}, &found);                  // no such place
	KT1_CHECK(!found);
}

KT1_CASE("HOSTLEAVES-SIZE", "an hour without orders takes well under a megabyte") {
	Journal j;
	for (int32_t step = 0; step < 108000; ++step) j.Add(step % 16 == 0 ? KeyFrame(step) : Message{Type::NEW_FRAME});
	KT1_CHECK_MSG(j.Size() < 600000, std::to_string(j.Size()));
}

KT1_CASE("HOSTLEAVES-LONG", "messages of 40 kilobytes take hardly more room than their bytes, and come out alike") {
	Journal j;
	std::vector<Message> all;
	for (int i = 0; i < 200; ++i) for (const std::size_t size : {std::size_t(40000), std::size_t(9)}) {
		all.push_back(Message(size, static_cast<uint8_t>(i)));
		all.back()[0] = Type::LUAMSG;
		j.Add(all.back());
	}
	KT1_CHECK_MSG(j.Size() < 8100000, std::to_string(j.Size()));
	bool found = false;
	KT1_CHECK(Rest(j, Position{}, &found) == all && found);
}

KT1_CASE("HOSTLEAVES-COPIES", "an order is kept until it comes back; two that are alike are two") {
	OrderCopies c;
	c.Sent(Order(1, 7));
	c.Sent(Order(1, 7));
	c.Sent(Order(1, 9));
	c.Sent(Message{Type::PING, 1, 2});            // no order: dropped if the host goes
	KT1_CHECK_EQ(c.Waiting(), std::size_t(3));
	c.Came(Order(2, 7));                          // another player's
	KT1_CHECK_EQ(c.Waiting(), std::size_t(3));
	c.Came(Order(1, 7));
	KT1_CHECK_EQ(c.Waiting(), std::size_t(2));
	const auto left = c.Take();
	KT1_CHECK((left == std::vector<Message>{Order(1, 7), Order(1, 9)}) && c.Waiting() == 0);
	for (const Message& m : left) c.Sent(m);      // sent to the new host
	c.Came(Order(1, 9));                          // it refused the 7
	KT1_CHECK_EQ(c.Waiting(), std::size_t(0));
	for (int i = 0; i < 4100; ++i) c.Sent(Order(1, i));
	KT1_CHECK(c.Waiting() == 4096 && c.Dropped() == 4);   // never without a trace
}
