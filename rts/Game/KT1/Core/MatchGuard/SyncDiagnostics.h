/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <map>

namespace KT1::Core::MatchGuard {

// 01-007. A frame can be checked repeatedly while slower peers are still
// responding. Keep its latest divergent comparison for each peer, independent
// of the public message cooldown. Only mismatches allocate storage.
struct SyncDiagnostics {
	struct Comparison {
		int team;
		unsigned expected, received;
	};
	std::map<int, std::map<int, Comparison>> history;
	std::map<int, int> spectatorNotices;

	bool Record(int frame, int peer, int team, unsigned expected, unsigned received) {
		if (expected == received) return false;
		constexpr unsigned HISTORY = 128;
		if (history.size() >= HISTORY && frame < history.begin()->first) return false;
		auto& peers = history[frame];
		const auto it = peers.find(peer);
		if (it != peers.end() && it->second.expected == expected && it->second.received == received) return false;
		peers.insert_or_assign(peer, Comparison{team, expected, received});
		if (history.size() > HISTORY) history.erase(history.begin());
		return true;
	}

	bool NotifySpectator(int peer, int frame, int timeout) {
		const auto [it, first] = spectatorNotices.try_emplace(peer, frame);
		if (!first && frame - it->second <= timeout) return false;
		it->second = frame;
		return true;
	}
};

} // namespace KT1::Core::MatchGuard
