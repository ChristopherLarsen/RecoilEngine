/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: see Journal.h.

#include "Journal.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace KT1::Core::HostLeaves {

namespace {

constexpr std::size_t BLOCK = 65536;      // DESIGN: bytes of one block, so that the list grows without being copied
constexpr std::size_t SPARE = BLOCK / 16;     // DESIGN: more than this is not left empty at the end of a block
constexpr int32_t MARK_STEPS = 300;       // DESIGN: a mark every 300 steps, so that a place is found without reading it all
constexpr uint8_t MORE = 0x80, LOW = 0x7f;   // DESIGN: a length is written seven bits a byte
constexpr int BITS = 7;                       // DESIGN: as above
constexpr std::size_t LENGTH_BYTES = 5;       // DESIGN: of a 32-bit length

} // namespace

bool Listed(uint8_t type) {
	switch (type) {
		// to one player: greetings, refusals, answers and private lines
		case Type::QUIT: case Type::SETPLAYERNUM: case Type::GAMEDATA: case Type::SYSTEMMSG: case Type::ATTEMPTCONNECT:
		case Type::REJECT_CONNECT: case Type::GAME_FRAME_PROGRESS: case Type::PING: case Type::HOSTLINE:
		// figures: load, ping, state checksums, a player's PC
		case Type::CPU_USAGE: case Type::PLAYERINFO: case Type::SYNCRESPONSE: case Type::CLIENTDATA:
			return false;
		default:
			return true;
	}
}

Position Position::Next(Bytes message) const {
	if (message[0] == Type::NEW_FRAME) return {step + 1, 0};
	if (message[0] == Type::KEYFRAME && message.size() > sizeof(int32_t)) {
		int32_t number = 0;
		std::memcpy(&number, message.data() + 1, sizeof(number));
		return {number, 0};
	}
	if (message[0] == Type::STARTPLAYING && step < 0 && std::all_of(message.begin() + 1, message.end(), [](uint8_t b) { return b == 0; })) return {step, BEGUN};
	return {step, after + 1};
}

bool Journal::Add(Bytes message) {
	if (message.empty() || !Listed(message[0])) return false;
	const std::size_t room = message.size() + LENGTH_BYTES;
	if (blocks.empty() || blocks.back().size() + room > blocks.back().capacity()) {
		if (!blocks.empty() && blocks.back().capacity() - blocks.back().size() > SPARE) blocks.back().shrink_to_fit();   // before a long message
		blocks.emplace_back();
		blocks.back().reserve(std::max(BLOCK, room));
	}
	auto& block = blocks.back();
	std::size_t left = message.size();
	for (; left > LOW; left >>= BITS) block.push_back(static_cast<uint8_t>(left & LOW) | MORE);
	block.push_back(static_cast<uint8_t>(left));
	block.insert(block.end(), message.begin(), message.end());
	const int32_t before = end.step;
	end = end.Next(message);
	if (end.step > before && end.step % MARK_STEPS == 0) marks.push_back({end.step, {blocks.size() - 1, block.size()}});
	return true;
}

std::size_t Journal::Size() const {
	std::size_t bytes = 0;
	for (const auto& block : blocks) bytes += block.capacity();
	return bytes;
}

Bytes Journal::Read(Cursor& at) const {
	while (at.block < blocks.size() && at.byte >= blocks[at.block].size()) at = {at.block + 1, 0};
	if (at.block >= blocks.size()) return {};
	const auto& block = blocks[at.block];
	std::size_t length = 0;
	for (int shift = 0;; shift += BITS) {
		const uint8_t part = block[at.byte++];
		length |= static_cast<std::size_t>(part & LOW) << shift;
		if ((part & MORE) == 0) break;
	}
	const Bytes message(block.data() + at.byte, length);
	at.byte += length;
	return message;
}

bool Journal::Seek(Position from, Cursor& at) const {
	if (from > end) return false;
	Position place;
	at = {};
	const auto later = std::upper_bound(marks.begin(), marks.end(), from.step, [](int32_t step, const Mark& m) { return step < m.step; });
	if (later != marks.begin()) {
		place = {std::prev(later)->step, 0};
		at = std::prev(later)->next;
	}
	while (place < from) {
		const Bytes message = Read(at);
		if (message.empty()) return false;
		place = place.Next(message);
	}
	return place == from;
}

} // namespace KT1::Core::HostLeaves
