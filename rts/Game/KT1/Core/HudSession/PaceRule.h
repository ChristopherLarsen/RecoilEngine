/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The speed a match can run at (rr-speed-limit). The original runs at the lowest rate any machine can do
// (CClientManagerImpl::GetSimRate) and keeps no reserve: a match slows only when a machine falls behind. No engine include.

#ifndef KT1_CORE_HUD_SESSION_PACE_RULE_H
#define KT1_CORE_HUD_SESSION_PACE_RULE_H

#include <algorithm>
#include <vector>

namespace KT1::Core::HudSession {

// DESIGN: how far behind its network baseline a client may be, in game seconds, before the match slows for it. A client's
// place is counted in whole steps: at 30 steps a second 0.25 s is over seven of them, at 10 only two and a half, which an
// ordinary hitch of 0.32 s passed (trial of 2026-12-25). There it is four steps (the coordinator, 2026-12-26).
constexpr float PaceLagLow(int stepsPerSecond) { return stepsPerSecond <= 10 ? 0.4f : 0.25f; }

struct PaceClient {
	float excessLagS = 0.0f; // behind the server, less its network baseline
	float rate = -1.0f;      // speed it achieved over the last interval; below 0: not measured
	float load = 0.0f;       // share of its time the current speed takes (NETMSG_CPU_USAGE); 0: not reported
	bool silent = false;     // behind and answered nothing over the last interval: stalled, not slow
};

// Speed to move towards; 1.0 is real time. A client's load only limits how far the speed rises (current / load is never
// below the current speed), so nothing but a client that is behind slows the match. While a client is silent the speed
// stays: the server holds the steps (rr-net-stall), and the match goes on at its speed when the client answers.
inline float PaceTarget(const std::vector<PaceClient>& clients, float user, float current, float lagLowS, float headroom, float dtS) {
	float target = user;
	// lag is in game seconds: above real time the allowance grows with the speed, so it stays the same wall time
	const float allowed = lagLowS * std::max(1.0f, current);
	for (const PaceClient& c: clients) {
		if (c.silent)
			return current;
		if (c.load > 0.0f)
			target = std::min(target, current / std::min(c.load, 1.0f));
		if (c.excessLagS > allowed && c.rate >= 0.0f) {
			const float drain = (c.excessLagS - allowed) / std::max(dtS, 0.5f);
			target = std::min(target, c.rate * headroom - drain);
		}
	}
	return std::clamp(target, 0.1f, std::max(0.1f, user));
}

} // namespace KT1::Core::HudSession

#endif
