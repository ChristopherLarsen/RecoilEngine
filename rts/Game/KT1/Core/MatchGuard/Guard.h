/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchGuard, engine-free: MCH-007's game speed and pause allowance, MCH-001 R8's cheat switch (game-build docs/engine/rules/matchguard.md).

#ifndef KT1_MATCH_GUARD_H
#define KT1_MATCH_GUARD_H

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::MatchGuard {

// 15-045: Fast selects step +4 on the logarithmic sim clock (10^(step / 10)).
// Keep the command value independent of the process's numeric locale.
inline const char* OpeningRate(const std::string& mode) {
	return mode == "fast" ? "2.5118864" : "1";
}

// 01-068, 15-034. MatchGuard locks both bounds to one speed for host-only play.
// A local host's keyboard and HUD requests move that pin together. Other
// players, fixed speeds and replay controls use the normal server limits.
template<class Options>
inline bool HostControlsRate(const Options& options, bool replay) {
	if (replay) return false;
	const auto value = [&](const std::string& key) {
		auto it = options.find(key);
		if (it == options.end()) it = options.find("opt_" + key);
		return it != options.end() ? it->second : std::string{};
	};
	return value("game_speed") == "adjustable" && value("speed_host_only") == "1";
}

// Speed packets carry no shared timestamp. Treat one server read as a tie:
// lowest client wins, keeping that client's last request within the poll.
struct RatePoll {
	std::optional<unsigned> player;
	float rate = 1.0f;

	void Submit(unsigned id, float value) {
		if (!std::isfinite(value) || value <= 0.0f || (player && id > *player)) return;
		player = id;
		rate = value;
	}
};

inline std::optional<float> HostRate(bool local, float request) {
	if (!local || !std::isfinite(request) || request <= 0.0f) return {};
	return std::clamp(request, 0.1f, 20.0f);   // DESIGN: match_times setup speed_min / speed_max
}

// a development run that drives its own sim speed (a *_speed key, simspeed, frm_test; test_speed unless the run states game_speed itself)
inline bool Driven(const std::vector<std::pair<std::string, std::string>>& options) {
	static const std::string TAIL = "_speed";
	bool test = false, stated = false;
	for (const auto& [k, v] : options) {
		const bool own = k == "game_speed" || k == "opt_game_speed";
		stated = stated || own;
		test = test || k == "test_speed";
		if (k == "simspeed" || k == "frm_test") return true;
		if (k.size() > TAIL.size() && k.ends_with(TAIL) && !own && k != "test_speed") return true;
	}
	return test && !stated;
}

// pauses a player may make, nothing: as many as they like. timeouts: the match option, empty without one; older: the setup screen's key
inline std::optional<int> Allowance(const std::string& timeouts, const std::string& older, int few) {
	if (timeouts == "none") return 0;
	if (timeouts == "few" || timeouts == "a few") return few;
	if (timeouts == "unlimited") return std::nullopt;
	if (older == "none") return 0;
	return (older == "a few" || older == "few") ? std::optional<int>(few) : std::nullopt;
}

// The game server has no HUD or Lua interface. Only explicit match choices
// impose a limit. Both roster sets use the same setup and HUD allowance.
template<class Options>
inline std::optional<int> MatchAllowance(const Options& options) {
	const auto read = [&](const std::string& key) {
		auto it = options.find(key);
		if (it == options.end()) it = options.find("opt_" + key);
		return it == options.end() ? std::string{} : it->second;
	};
	constexpr int FEW = 3;   // DESIGN: match_times.setup.pauses_few
	return Allowance(read("timeouts"), read("pause"), FEW);
}

// 24-084: a closed room also refuses new spectators after launch. An open
// room cannot override the host's server setting. Keep unmarked scripts intact.
template<class Options>
inline bool MayJoinAsObserver(const Options& options, bool serverAllows) {
	if (!serverAllows) return false;
	for (const char* key : {"observers", "opt_observers", "allow_observers", "opt_allow_observers"}) {
		const auto it = options.find(key);
		if (it != options.end() && !it->second.empty()) return it->second == "1" || it->second == "true";
	}
	return true;
}

// A lobby setting binds the server too. Omitted in legacy and development launches.
template<class Options>
inline std::optional<bool> SetupCheats(const Options& options) {
	auto it = options.find("cheats");
	if (it == options.end() || it->second.empty()) it = options.find("opt_cheats");
	if (it == options.end() || it->second.empty()) return {};
	return it->second == "1" || it->second == "true";
}

// MCH-001 R8, 15-040: may cheats stay on? param: the match's mch_cheats value ("" none, else "1" or "0"); option: the setup screen's
// cheats row ("" none). Neither (a development or test run): yes, as before
inline bool CheatsAllowed(const std::string& param, const std::string& option) {
	if (!param.empty()) return param == "1";
	if (!option.empty()) return option == "1";
	return true;
}
// 27-012: only a single unit from a saved layout supplies a facing.
// Unadorned /give requests retain their previous south-facing placement.
inline std::optional<int> GiveFacing(const std::string& position, int amount, int fallback) {
	const auto marker = position.find(":f");
	if (marker == std::string::npos) return fallback;
	if (amount != 1 || marker + 3 != position.size() || position.back() < '0' || position.back() > '3') return {};
	return position.back() - '0';
}
// 15-023: a match whose setup turned cheats on opens with them on, so the cheats panel (spawning) is in the game menu
inline bool CheatsAtStart(const std::string& param, const std::string& option) { return option == "1" && CheatsAllowed(param, option); }
// 15-081: the disconnection delay (seconds, the match option; empty: none set). A player silent this long may be ejected; the
// connection is dropped, and the leaver handled, at twice the delay but never under a minute and a half. Nothing: the engine's own
inline std::optional<int> DropAfter(const std::string& delay) {
	constexpr int DELAYS[] = {10, 30, 90};       // PARITY:DisconnectionDelay seconds (tournament, quick, regular)
	constexpr int LEAST = 90;                    // PARITY:DisconnectionDelay the automatic eject's floor, seconds
	for (const int d: DELAYS) if (delay == std::to_string(d)) return std::max(2 * d, LEAST);
	return std::nullopt;
}

// Dedicated servers have no MatchGuard HUD to configure their connection timeout.
// Zero leaves CheckTimeout's configured default in force.
template<class Options>
inline int PeerTimeout(const Options& options) {
	auto it = options.find("disconnect_delay");
	if (it == options.end() || it->second.empty()) it = options.find("opt_disconnect_delay");
	return it == options.end() ? 0 : DropAfter(it->second).value_or(0);
}

struct Pauses {
	std::map<int, int> made;
	// a player pauses: is it refused? UI-520: alone, pausing is always allowed
	bool Refused(int player, std::optional<int> allowance, int humans, bool multi) {
		if (!allowance || (humans <= 1 && !multi)) return false;
		return ++made[player] > *allowance;
	}
};

} // namespace KT1::Core::MatchGuard

#endif
