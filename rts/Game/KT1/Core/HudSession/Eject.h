/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The vote that drops a silent player (24-009, 24-020): more than half of the others who answer must ask. No engine include.

#ifndef KT1_CORE_HUD_SESSION_EJECT_H
#define KT1_CORE_HUD_SESSION_EJECT_H

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace KT1::Core::HudSession {

constexpr float SILENT_S = 5.0f;   // PARITY (rr-163): lua.nx2 lua/ui/dialogs/disconnect.lua:205 (quiet > 5000), the window opens for everybody
inline float DropGrace(const std::string& option) {
	if (option == "strict") return 10.0f;
	if (option == "quick") return 30.0f;
	return 60.0f;
}
// MatchGuard uses disconnect_delay for the later automatic timeout.
// Keep the old presets for scripts without that lobby setting.
template<class Read>
inline float VoteDelay(Read read) {
	const auto option = [&](const char* key) {
		const auto direct = read(key);
		return direct.empty() ? read(std::string("opt_") + key) : direct;
	};
	const auto delay = option("disconnect_delay");
	if (delay == "10") return 10;
	if (delay == "30") return 30;
	if (delay == "90") return 90;
	return DropGrace(option("drop_grace"));
}
// PARITY: the window of a player who is out, or only watches, ejects the silent one by itself once the delay is over (lua.nx2
// lua/ui/dialogs/disconnect.lua:145-148). So when nobody who plays is left to vote, the server drops it then.
inline bool WatchersDrop(float quietS, float graceS, int voters, int watchers) {
	return voters == 0 && watchers > 0 && quietS >= graceS;
}

class EjectVotes {
public:
	// A player who has not connected yet: wall time since it was first missed.
	int ReportPing(int id, int pingMs, bool pending, float now) {
		if (!pending) Forget(id);
		else waiting.try_emplace(id, now);
		const float seconds = Quiet(id, now);
		if (seconds >= SILENT_S) return static_cast<int>(seconds * 1000.0f);
		return std::clamp(pingMs, 0, static_cast<int>(SILENT_S * 1000.0f) - 1);
	}
	// The same for a player in the match, from the seconds its line has been quiet. Only a quiet line counts: one whose game hangs is
	// waited for without a limit, with no window and no vote. PARITY:faf-re net/CClientBase.cpp:866-877 (only an eject takes a client
	// out), CNetUDPConnection.cpp:119-124; lua.nx2 lua/ui/dialogs/disconnect.lua:133, 205 (quiet: since the last packet)
	int ReportLine(int id, int pingMs, float quietS, float now) {
		if (quietS < SILENT_S) Forget(id);
		else waiting[id] = now - quietS;
		const float seconds = Quiet(id, now);
		if (seconds > 0.0f) return static_cast<int>(std::max(seconds, SILENT_S) * 1000.0f);
		return std::clamp(pingMs, 0, static_cast<int>(SILENT_S * 1000.0f) - 1);
	}
	float Quiet(int id, float now) const {
		const auto it = waiting.find(id);
		return it == waiting.end() ? 0.0f : std::max(0.0f, now - it->second);
	}
	bool Silent(int id, float now) const { return Quiet(id, now) >= SILENT_S; }
	struct Tally { int yes = 0, of = 0; bool passed = false, counted = false; };
	// voters: the players with a say about this target (it is not one of them)
	Tally Vote(int voter, int target, const std::vector<int>& voters) {
		if (std::find(voters.begin(), voters.end(), voter) == voters.end()) return {.of = static_cast<int>(voters.size())};
		const bool counted = votes[target].insert(voter).second;
		Tally t = Count(target, voters);
		t.counted = counted;
		return t;
	}
	// The votes already given, among those who have a say now: who could have voted against may have left since, or fallen silent.
	// The server counts again as long as the target is silent.
	Tally Count(int target, const std::vector<int>& voters) {
		Tally t;
		t.of = static_cast<int>(voters.size());
		const auto it = votes.find(target);
		if (it == votes.end()) return t;
		t.yes = static_cast<int>(std::count_if(voters.begin(), voters.end(), [&](int id) { return it->second.count(id) != 0; }));
		t.passed = t.yes * 2 > t.of;
		if (t.passed) votes.erase(it);
		return t;
	}
	void Forget(int target) { votes.erase(target); waiting.erase(target); }
	void Left(int peer) {
		Forget(peer);
		for (auto& [_, voters] : votes) voters.erase(peer);
	}

private:
	std::map<int, float> waiting;
	std::map<int, std::set<int>> votes;   // target -> who asked
};

} // namespace KT1::Core::HudSession

#endif
