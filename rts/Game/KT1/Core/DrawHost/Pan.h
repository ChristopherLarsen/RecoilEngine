/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <cmath>

namespace KT1::Core::DrawHost {
	// The remaining distance of the engine's power tween scales as (time left)^exponent.
	// Only the fraction from the last complete frame to the already requested target.
	inline float PanFraction(float ageMs, float leftMs, float exponent) {
		if (!(ageMs > 0 && leftMs > 0 && exponent > 0)
			|| !std::isfinite(ageMs) || !std::isfinite(leftMs) || !std::isfinite(exponent))
			return 0;
		return 1.0f - std::pow(std::max(0.0f, 1.0f - ageMs / leftMs), exponent);
	}
}

namespace KT1::Core::DrawHost {
	// The solo option is presentation only. Explicit mode 1 just records ordinary swaps.
	inline int Presentation(int probe, bool localMotion, bool host, bool loopback,
		bool replay, int initial, int players) {
		if (probe == 1) return 1;
		if (!host || !loopback || replay || initial != 1 || players != 1) return 0;
		return probe ? probe : (localMotion ? 8 : 0);
	}

	// A second step would skip a pose and disable interpolation on the next draw.
	inline bool YieldForDraw(int speedControl, int startingPlayers, int players, bool localHost,
		bool replay, bool spectator, bool paused, bool skipping, bool geometry) {
		return speedControl == 2 && startingPlayers == 1 && players == 1 && localHost
			&& !replay && !spectator && !paused && !skipping && geometry;
	}

	// Display time follows completed ticks. Never exceed the supplied segment,
	// including during a stall, and never carry phase over a discontinuity.
	struct PoseClock {
		int tick = -1;
		float interval = 1000.f / 30.f;
		bool smooth = false;

		void Next(int frame, float elapsedMs, bool playing) {
			smooth = playing && tick >= 0 && frame == tick + 1 && elapsedMs > 0 && elapsedMs < 150;
			tick = frame;
			interval = smooth ? std::clamp(interval + (elapsedMs - interval) * 0.25f, 16.f, 100.f) : 1000.f / 30.f;
		}
		float Sample(float elapsedMs) const {
			return smooth && std::isfinite(elapsedMs) ? std::clamp(elapsedMs / interval, 0.f, 1.f) : 1.f;
		}
	};
}
