/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The long arrival's way in (owner 2027-01-01, QA/2027-01-01/commander-arrival/POLISH-REQUEST.md): the ship comes from the south-east, facing
// north and nose down, makes one slow banked arc to the heading it lands on, and is level and over its place when LongPlan::level comes.
// Every change is eased: place, speed, turn rate, bank and pitch have no jump. Synced: + - * / alone, a pure function of the age. No engine include.

#ifndef KT1_CORE_COMMANDER_FLIGHT_H
#define KT1_CORE_COMMANDER_FLIGHT_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Commander/CommanderState.h"

namespace KT1::Core::Commander {

struct Flight {
	static constexpr float PI = 3.14159265f;
	static constexpr float WAY = 640.0f;             // DESIGN: elmos it would fly without slowing down
	static constexpr float SLOW_FROM = 0.4f;         // DESIGN: the share of the time after which it slows down
	static constexpr float EASE = 0.32f;             // DESIGN: the share of the time in which the turn begins, and again ends
	static constexpr float BANK = 15.0f * PI / 180;  // DESIGN (owner): into the turn
	static constexpr float PITCH = 8.0f * PI / 180;  // DESIGN (owner, 5 to 10 degrees): nose down
	static constexpr float RAISE_MAX = 600.0f;       // DESIGN: elmos it may start higher to clear a hill
	static constexpr float CLEAR = 30.0f;            // DESIGN: elmos between it and a hill
	static constexpr int32_t TURN = 65536;           // engine headings a turn: 0 south, rising over east and north to west

	float turn = PI;      // radians to the left, from north
	float way = WAY;      // 0: straight down
	float raise = 0.0f;   // the start's extra height

	struct Pose { float x = 0, z = 0, heading = 0, pitch = 0, bank = 0; };   // place from the landing place; radians, heading 0 is south

	// to the heading it lands on, left over the west; only a way of less than a quarter round is turned to the right
	static float TurnTo(int32_t heading) {
		int32_t left = ((heading + TURN / 2) % TURN + TURN) % TURN;
		if (left > TURN / 4 * 3) left -= TURN;
		return static_cast<float>(left) * (2.0f * PI / static_cast<float>(TURN));
	}
	static float Ease(float u) {   // 0 to 1, still at both ends
		u = std::clamp(u, 0.0f, 1.0f);
		return u * u * u * (10.0f - 15.0f * u + 6.0f * u * u);
	}
	// the turn rate, 0 to 1, and how much of the turn is done
	static float Rate(float u) { return Ease(std::min(u, 1.0f - u) / EASE); }
	static float Done(float u) {
		const auto area = [](float x) { return x * x * x * x * (2.5f - 3.0f * x + x * x); };   // under Ease, from 0
		u = std::clamp(u, 0.0f, 1.0f);
		const float a = u < EASE ? EASE * area(u / EASE) : u < 1.0f - EASE ? u - EASE * 0.5f : 1.0f - EASE - EASE * area((1.0f - u) / EASE);
		return a / (1.0f - EASE);
	}
	static float Sin(float a) {
		a -= 2.0f * PI * std::floor(a / (2.0f * PI) + 0.5f);
		if (a > PI * 0.5f) a = PI - a;
		if (a < -PI * 0.5f) a = -PI - a;
		const float q = a * a;
		return a * (1.0f - q / 6.0f * (1.0f - q / 20.0f * (1.0f - q / 42.0f * (1.0f - q / 72.0f))));
	}
	static float Cos(float a) { return Sin(a + PI * 0.5f); }
	static float When(const LongPlan& p, int32_t age) { return LongPlan::Part(age, p.start, p.level); }
	static float Left(float u) { return 1.0f - Ease(u); }                                         // of the extra height

	Pose At(float u) const {
		u = std::clamp(u, 0.0f, 1.0f);
		Pose o;
		o.heading = PI + turn * Done(u);
		o.pitch = PITCH * (1.0f - Ease((u - SLOW_FROM) / (1.0f - SLOW_FROM)));
		o.bank = BANK * std::clamp(turn / (PI * 0.5f), -1.0f, 1.0f) * Rate(u);
		constexpr int32_t STEPS = 32;   // even: Simpson's rule, back from where it ends
		const float step = (1.0f - u) / static_cast<float>(STEPS);
		for (int32_t i = 0; i <= STEPS; ++i) {
			const float s = u + step * static_cast<float>(i);
			const float weight = i == 0 || i == STEPS ? 1.0f : i % 2 != 0 ? 4.0f : 2.0f;
			const float ds = way * step / 3.0f * weight * (1.0f - Ease((s - SLOW_FROM) / (1.0f - SLOW_FROM)));
			const float h = PI + turn * Done(s);
			o.x -= ds * Sin(h);
			o.z -= ds * Cos(h);
		}
		return o;
	}
	// The way that clears the ground: as it is, started higher, or (a mountain in it) a smaller arc, at last straight down.
	// top(x, z): the highest ground under the ship there, above the landing place; drop: where the ship starts
	template<class Top> static Flight Over(const LongPlan& p, float turn, float drop, int32_t every, const Top& top) {
		constexpr float SMALL = 0.02f;   // DESIGN: from here on it is over its landing place
		Flight f;
		f.turn = turn;
		for (const float part : {1.0f, 0.6f, 0.3f}) {   // DESIGN
			f.way = WAY * part;
			f.raise = 0.0f;
			bool clear = true;
			for (int32_t age = p.start; age <= p.level; age += std::max<int32_t>(1, every)) {
				const float u = When(p, age), left = Left(u);
				const Pose o = f.At(u);
				const float miss = top(o.x, o.z) + CLEAR - p.Height(age, drop, drop);
				if (miss <= 0.0f) continue;
				if (left > SMALL) f.raise = std::max(f.raise, miss / left);
				else clear = clear && miss <= CLEAR;
			}
			if (clear && f.raise <= RAISE_MAX) return f;
		}
		f.way = f.raise = 0.0f;
		return f;
	}
};

// the front and right of a ship at a pose, each {x, y, z} (an engine unit: heading 0 faces +z, its right is -x)
inline void PoseDirs(const Flight::Pose& o, float (&front)[3], float (&right)[3]) {
	const float sh = Flight::Sin(o.heading), ch = Flight::Cos(o.heading), sp = Flight::Sin(o.pitch), cp = Flight::Cos(o.pitch);
	const float sb = Flight::Sin(o.bank), cb = Flight::Cos(o.bank);
	front[0] = sh * cp; front[1] = -sp; front[2] = ch * cp;
	const float side[3] = {-ch, 0.0f, sh}, up[3] = {sh * sp, cp, ch * sp};
	for (int i = 0; i < 3; ++i) right[i] = side[i] * cb + up[i] * sb;   // a left turn lifts its right side
}

} // namespace KT1::Core::Commander

#endif
