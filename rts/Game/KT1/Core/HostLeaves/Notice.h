/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: when a player counts the host as gone. Times in seconds. No engine include.

#ifndef KT1_CORE_HOSTLEAVES_NOTICE_H
#define KT1_CORE_HOSTLEAVES_NOTICE_H

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>

namespace KT1::Core::HostLeaves {

constexpr float QUIET_S = 5;      // PARITY: the original's window opens after five silent seconds; until then the host counts as heard
constexpr float CLOSED_S = 0.5f;  // DESIGN: the system says that the host's port is closed, for this long: its process has ended

enum class Gone : uint8_t { NO, LEFT, CLOSED, SILENT, VOTED };

class Notice {
public:
	explicit Notice(float now): heard(now) {}

	void Heard(float now) {
		heard = now;
		closed.reset();
		votes.clear();
	}
	void Closed(float now) { if (!closed) closed = now; lastClosed = now; }   // "no one listens at that port"
	void Left() { left = true; }                                              // it said so itself, to this player or to another
	float Silence(float now) const { return now - heard; }
	void Stood(float seconds, float now) { heard = std::min(now, heard + seconds); }   // this process stood still and could hear nobody

	// The vote to drop a silent host, counted by each player for itself: the host cannot count it.
	// PARITY: more than half of the others, and only after the room's delay (HudSession/Eject.h)
	void Vote(int32_t from, float now, float delay) { if (Silence(now) >= delay) votes.insert(from); }

	// limit: the silence after which any player is dropped. voters: the players who are left, and have a say
	Gone Is(float now, float limit, const std::set<int32_t>& voters) const {
		if (left) return Gone::LEFT;
		if (closed && lastClosed - *closed >= CLOSED_S) return Gone::CLOSED;
		std::size_t yes = 0;
		for (const int32_t v : votes) yes += voters.count(v);
		if (yes * 2 > voters.size()) return Gone::VOTED;
		return Silence(now) >= limit ? Gone::SILENT : Gone::NO;
	}

private:
	float heard, lastClosed = 0;
	std::optional<float> closed;    // since when, with nothing heard in between
	std::set<int32_t> votes;
	bool left = false;
};

} // namespace KT1::Core::HostLeaves

#endif
