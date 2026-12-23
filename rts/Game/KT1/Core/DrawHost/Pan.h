/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"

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
	// A renderer preference belongs to this client. It never selects a simulation
	// speed or depends on whether this machine is the server or a joining peer.
	inline int Presentation(int probe, bool enabled, bool replay) {
		if (probe == 1) return 1; // record ordinary swaps
		if (replay) return 0;
		return probe ? probe : (enabled ? 8 : 0);
	}

	// A second step would skip a pose and disable interpolation on the next draw.
	inline bool YieldForDraw(int speedControl, int startingPlayers, int players, bool localHost,
		bool replay, bool spectator, bool paused, bool skipping, bool geometry) {
		return speedControl == 2 && startingPlayers == 1 && players == 1 && localHost
			&& !replay && !spectator && !paused && !skipping && geometry;
	}

	// The display thread shows a picture only when a step is still running this long after the last one, so while every recent
	// step ended well before, nobody looks at the copies made for it. The first long step after a calm stretch then shows
	// none in between; the frames after it have their copies again.
	struct StepNeed {
		static constexpr float LONG_MS = 7.f;   // DESIGN: under the thread's 10 ms, for steps that grow
		static constexpr int CALM = 90;         // DESIGN: steps without a long one before the copies rest
		int left = CALM;                        // a match starts with them
		void Ended(float msAfterPicture) {
			if (msAfterPicture >= LONG_MS) left = CALM;
			else if (left > 0) --left;
		}
		bool Needed() const { return left > 0; }
	};

	// Display time follows completed ticks. Never exceed the supplied segment,
	// including during a stall, and never carry phase over a discontinuity.
	struct PoseClock {
		int tick = -1;
		static float Nominal() { return 1000.f / static_cast<float>(Rate::IsSet() ? Rate::StepsPerSecond() : 30); }   // KT1 lint: allow frame-literal before a game sets its rate
		float interval = Nominal();
		bool smooth = false;

		void Next(int frame, float elapsedMs, bool playing) {
			smooth = playing && tick >= 0 && frame == tick + 1 && elapsedMs > 0 && elapsedMs < std::max(150.f, 1.5f * Nominal() + 50.f);
			tick = frame;
			interval = smooth ? std::clamp(interval + (elapsedMs - interval) * 0.25f, 16.f, std::max(100.f, 1.5f * Nominal())) : Nominal();
		}
		float Sample(float elapsedMs) const {
			return smooth && std::isfinite(elapsedMs) ? std::clamp(elapsedMs / interval, 0.f, 1.f) : 1.f;
		}
	};
}
