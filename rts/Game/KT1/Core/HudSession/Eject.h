/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The vote that drops a silent player (24-009, 24-020): more than half of the others must ask. No engine include.

#ifndef KT1_CORE_HUD_SESSION_EJECT_H
#define KT1_CORE_HUD_SESSION_EJECT_H

#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace KT1::Core::HudSession {

class EjectVotes {
public:
	struct Tally { int yes = 0, of = 0; bool passed = false, counted = false; };
	// voters: the players with a say about this target (it is not one of them)
	Tally Vote(int voter, int target, const std::vector<int>& voters) {
		Tally t;
		t.of = static_cast<int>(voters.size());
		const auto may = [&voters](int id) { return std::find(voters.begin(), voters.end(), id) != voters.end(); };
		if (!may(voter)) return t;
		auto& asked = votes[target];
		t.counted = asked.insert(voter).second;
		t.yes = static_cast<int>(std::count_if(asked.begin(), asked.end(), may));
		t.passed = t.yes * 2 > t.of;
		if (t.passed) votes.erase(target);
		return t;
	}
	void Forget(int target) { votes.erase(target); }

private:
	std::map<int, std::set<int>> votes;   // target -> who asked
};

} // namespace KT1::Core::HudSession

#endif
