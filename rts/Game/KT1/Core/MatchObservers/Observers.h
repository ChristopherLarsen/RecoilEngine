/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: observers and late join in a match (gamedata/mch_observers.lua, REQ MCH-008): who is a player and who observes, who may
// join a running match, what an observer may do and sees. No engine include.

#ifndef KT1_CORE_MATCHOBSERVERS_H
#define KT1_CORE_MATCHOBSERVERS_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace KT1::Core::MatchObservers {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format
constexpr int32_t NONE = -1;           // DESIGN: no army

struct Role {
	bool observer = false;
	int32_t army = NONE;               // a player's
	std::string view;                  // an observer's: "all" or "army(k)"
	template<class A> void Walk(A& a) { a(observer, army, view); }
};
inline Role RoleOf(bool spectator, int32_t army) {
	return spectator ? Role{true, NONE, "all"} : Role{false, army, ""};
}

struct State {
	std::map<int32_t, Role> roles;     // by player
	int32_t armies = 0;
	template<class A> void Walk(A& a) { a(roles, armies); }
};

// R5: whether someone may join a running match; nullptr: yes, else why not
inline const char* JoinRefusal(bool observer, bool allowed) {
	if (!observer) return "players cannot join a running match";
	return allowed ? nullptr : "observers are not allowed in this match";
}

// 15-099 / 15-107: lobby spectators have no original army. A former
// player remains on allied sight until both observer conditions are met.
inline bool LockedView(int32_t playedArmy, bool allowed, bool humanAlly) {
	return playedArmy != NONE && (!allowed || humanAlly);
}

// PARITY: a defeated player keeps the army's focus while their view is locked, so chat and allied pings still treat them
// as a player: the original only makes them an observer when observing is allowed and no human ally plays.
inline bool StillPlays(bool spectator, int32_t playedArmy, bool allowed, bool humanAlly) {
	return !spectator || LockedView(playedArmy, allowed, humanAlly);
}

// Who hears a chat line. An observer hears every line; a player hears players' lines, their allies' and their own. A private line
// between others: observers only (PARITY:lua/ui/game/chat/ChatController.lua:175-201, 508-511, UI8c)
enum class Channel { Allies, Observers, Everyone, Private };
inline bool Hears(Channel channel, bool listenerPlays, bool senderPlays, bool allied, bool mine, bool observersApart) {
	if (!listenerPlays) return true;
	if (channel == Channel::Allies) return allied && senderPlays;
	if (channel == Channel::Observers || channel == Channel::Private) return mine;
	return senderPlays || !observersApart;
}

// R2: a defeated army's players become observers; their ids, in the order of their texts (the Lua's sort)
inline std::vector<int32_t> OnDefeat(State& s, int32_t army, bool allowed = true) {
	std::vector<int32_t> changed;
	for (auto& [id, r] : s.roles) {
		if (r.observer || r.army != army) continue;
		r.observer = allowed;
		r.army = NONE;
		if (!allowed) {
			r.view = "army(" + std::to_string(army + 1) + ")";
			continue;
		}
		if (r.view.empty()) r.view = "all";
		changed.push_back(id);
	}
	std::sort(changed.begin(), changed.end(), [](int32_t a, int32_t b) { return std::to_string(a) < std::to_string(b); });
	return changed;
}

// R3: what an observer may do; players: everything here (the engine refuses a spectator's orders)
inline bool MayAct(const Role& r, const std::string& action, bool chatAll) {
	if (!r.observer) return r.army != NONE || action == "camera";
	if (action == "chat_all") return chatAll;
	return action == "camera" || action == "chat_observers" || action == "view";
}

// R4: "all" or an army's, from 1
inline bool SetView(Role& r, const std::string& view, int32_t armies) {
	if (view == "all") {
		r.view = view;
		return true;
	}
	const std::string head = "army(";
	if (view.size() <= head.size() + 1 || view.compare(0, head.size(), head) != 0 || view.back() != ')') return false;
	const std::string digits = view.substr(head.size(), view.size() - head.size() - 1);
	constexpr size_t MOST = 6;         // DESIGN: fits an int
	if (digits.size() > MOST || digits.find_first_not_of("0123456789") != std::string::npos) return false;
	const int32_t k = std::stoi(digits);
	if (k < 1 || k > armies) return false;
	r.view = head + std::to_string(k) + ")";
	return true;
}

} // namespace KT1::Core::MatchObservers

#endif
