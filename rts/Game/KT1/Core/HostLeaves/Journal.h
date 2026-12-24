/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: the list of what the host has sent, as every player keeps it, and the place a player has reached in it.
// When the host leaves, the player with the longest list becomes the host and fills the others' lists up to its own.
// No engine include. The design: game-build docs/net/HOST-LEAVES.md.

#ifndef KT1_CORE_HOSTLEAVES_JOURNAL_H
#define KT1_CORE_HOSTLEAVES_JOURNAL_H

#include <compare>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace KT1::Core::HostLeaves {

using Bytes = std::span<const uint8_t>;   // one network message; its first byte is its type

// The message types this code names, with the numbers of Net/Protocol/NetMessageTypes.h.
namespace Type {
	constexpr uint8_t KEYFRAME = 1, NEW_FRAME = 2, QUIT = 3, STARTPLAYING = 4, SETPLAYERNUM = 5, PLAYERNAME = 6, GAMEID = 9, PAUSE = 13,
		PATH_CHECKSUM = 10, COMMAND = 11, SELECT = 12, AICOMMAND = 14, AICOMMANDS = 15, AISHARE = 16, CPU_USAGE = 21, SYNCRESPONSE = 33,
		SYSTEMMSG = 35, STARTPOS = 36, PLAYERINFO = 38, LUAMSG = 50, GAMEDATA = 52, CCOMMAND = 54, CLIENTDATA = 61, ATTEMPTCONNECT = 65, REJECT_CONNECT = 66, GAME_FRAME_PROGRESS = 77, PING = 78;
	constexpr uint8_t HOSTLINE = 79;   // ours (Wire.h); the engine's own end at 78
}

// Whether a message is part of the list. Not: what the host may send to one player only (the lists would differ), and figures
// about the players that do not touch the match.
bool Listed(uint8_t type);

// A place in the list: the last step, and how many listed messages came after it. Two places can be compared once the match has
// begun, that is from the "start playing" just before step 0. Until then each player gets a few messages of its own (the host names
// a joining player's team to it twice).
struct Position {
	int32_t step = -1;
	int32_t after = 0;
	auto operator<=>(const Position&) const = default;
	static constexpr int32_t BEGUN = 1 << 20;   // `after` of "start playing": more messages than ever come before it
	bool Begun() const { return step >= 0 || after >= BEGUN; }
	Position Next(Bytes message) const;         // the place after one more listed message
};

class Journal {
public:
	bool Add(Bytes message);                      // as it was received. False: not part of the list
	Position End() const { return end; }
	std::size_t Size() const;                     // bytes held
	// f(message) for all that came after `from`, in order. False, and no call: `from` is no place in this list
	template<class F> bool After(Position from, F&& f) const {
		Cursor at;
		if (!Seek(from, at)) return false;
		for (Bytes m = Read(at); !m.empty(); m = Read(at)) f(m);
		return true;
	}

private:
	struct Cursor { std::size_t block = 0, byte = 0; };
	struct Mark { int32_t step; Cursor next; };   // where the first message after this step stands
	Bytes Read(Cursor& at) const;                 // the message there, and on to the next; empty at the end
	bool Seek(Position from, Cursor& at) const;

	std::vector<std::vector<uint8_t>> blocks;     // each message as its length (7 bits a byte, low ones first) and its bytes
	std::vector<Mark> marks;
	Position end;
};

} // namespace KT1::Core::HostLeaves

#endif
