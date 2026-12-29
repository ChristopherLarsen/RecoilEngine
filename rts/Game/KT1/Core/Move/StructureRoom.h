/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Playtest bug 32 (owner 2026-12-26: "They should drive around the buildings and not directly through them"). A route is one square wide, so
// its line and a unit's turns may touch a building's corner with the unit's middle, half its body inside. A step near blocked squares is
// led out sideways until the unit's box, as it faces, is clear of them. All in elmos, square: the side of a map square.
namespace KT1::Core::Move {

struct RoomPlace {
	float x = 0.0f, z = 0.0f;
	bool clear = false;   // the room is kept there
};

// what the middle of a box facing (fx, fz) needs towards a wall whose normal is (nx, nz), `most` at the most
inline float BoxRoom(float halfWidth, float halfLength, float fx, float fz, float nx, float nz, float most)
{
	return std::min(most, halfWidth * std::fabs(fz * nx - fx * nz) + halfLength * std::fabs(fx * nx + fz * nz));
}

// A body that fits in one path square facing either way can still brush the wall as it turns
// (L24172, engineers coming back around the factory). Keep its turning circle clear in open space.
// Longer bodies still follow the wall lengthwise. StepWithRoom keeps the narrow passage fallback.
inline float TurnRoom(float halfWidth, float halfLength, float square)
{
	if (std::max(halfWidth, halfLength) > square * 0.5f)
		return 0.0f;
	return std::sqrt(halfWidth * halfWidth + halfLength * halfLength);
}

// Bug 32. Compare ages in synced frames, including frame -1 for preplaced
// units. Unsigned subtraction handles a signed boundary without overflow.
// Only simultaneous births need registration order. Both entries are live.
// Inspect at most active.size() entries, usually just the newest builder.
template<class Active, class Unit>
inline bool EarlierPad(int now, int padFrame, int productFrame, const Active& active, Unit pad, Unit product)
{
	if (padFrame != productFrame) {
		const auto frame = static_cast<std::uint32_t>(now);
		const auto padAge = frame - static_cast<std::uint32_t>(padFrame);
		const auto productAge = frame - static_cast<std::uint32_t>(productFrame);
		return padAge > productAge;
	}
	for (auto i = active.rbegin(); i != active.rend(); ++i) {
		if (*i == pad) return false;
		if (*i == product) return true;
	}
	return false;
}

// Bug 32. A rear order takes a ramp on the other side of its goal.
// All coordinates relative to the stationary factory, in world axes.
inline bool AcrossPad(float wx, float wz, float gx, float gz, float hx, float hz)
{
	return (std::fabs(wx) > hx && std::fabs(wz) < hz && wx * gx < 0 && std::fabs(gx) > hx && std::fabs(gz) < hz)
	    || (std::fabs(wz) > hz && std::fabs(wx) < hx && wz * gz < 0 && std::fabs(gz) > hz && std::fabs(gx) < hx);
}

// Only the outward wall normal alongside the route back. Leave the opposite
// wall of a narrow lane and the half-square at each corner alone (DESIGN).
struct ReturnSide {
	float x = 0, z = 0;
	bool Faces(float nx, float nz) const { return (x != 0 || z != 0) && nx == x && nz == z; }
};

inline ReturnSide ReturningAlong(float x, float z, float gx, float gz, float hx, float hz, float square)
{
	const float ax = std::fabs(x), az = std::fabs(z);
	if (std::fabs(gz) > hz && std::fabs(gx) < hx && ax >= hx && ax < hx + square && az <= hz - square * 0.5f)
		return {x > 0 ? 1.0f : -1.0f, 0.0f};
	if (std::fabs(gx) > hx && std::fabs(gz) < hz && az >= hz && az < hz + square && ax <= hx - square * 0.5f)
		return {0.0f, z > 0 ? 1.0f : -1.0f};
	return {};
}

// the blocked square (x, z) stands most too near to: by how much, and the way out of it. room(nx, nz): the distance it wants to a wall with
// that normal, never over `most`
struct RoomShort {
	float by = 0.0f, nx = 0.0f, nz = 0.0f;
	bool inside = false;   // the middle is on a blocked square: no way out is known from here
	int sx = -1, sz = -1;  // private QA, local to this query
};

template<typename Room, typename Blocked>
RoomShort ShortOfRoom(float x, float z, float most, float square, Room&& room, Blocked&& blocked)
{
	RoomShort worst;
	const int x0 = int(std::floor((x - most) / square)), x1 = int(std::floor((x + most) / square));
	const int z0 = int(std::floor((z - most) / square)), z1 = int(std::floor((z + most) / square));
	for (int sz = z0; sz <= z1; sz++) {
		for (int sx = x0; sx <= x1; sx++) {
			const float dx = x - std::clamp(x, sx * square, (sx + 1) * square);
			const float dz = z - std::clamp(z, sz * square, (sz + 1) * square);
			const float d = std::sqrt(dx * dx + dz * dz);
			if (d >= most || !blocked(sx, sz))
				continue;
			if (d < 1e-3f) {
				worst.inside = true;
				worst.sx = sx; worst.sz = sz;
				return worst;
			}
			if (const float by = room(dx / d, dz / d) - d; by > worst.by)
				worst = {by, dx / d, dz / d, false, sx, sz};
		}
	}
	return worst;
}

// the place near (x, z) that is short of its room by no more than `slack`
template<typename Room, typename Blocked>
RoomPlace KeepRoom(float x, float z, float most, float slack, float square, Room&& room, Blocked&& blocked, RoomShort* first = nullptr)
{
	constexpr int TRIES = 6;          // DESIGN: a wall, a corner and what stands opposite, twice
	constexpr float EPS = 0.01f;
	for (int t = 0; t < TRIES; t++) {
		const RoomShort s = ShortOfRoom(x, z, most, square, room, blocked);
		if (first != nullptr && t == 0) *first = s;
		if (s.inside)
			return {x, z, false};
		if (s.by <= slack + EPS)
			return {x, z, true};
		x += s.nx * (s.by - slack);
		z += s.nz * (s.by - slack);
	}
	return {x, z, false};
}

// the line from (x, z) along the unit vector (ux, uz) meets no blocked square for `reach`
template<typename Blocked>
bool LineFree(float x, float z, float ux, float uz, float reach, float square, Blocked&& blocked)
{
	const float by = square * 0.125f;
	for (float d = by; d <= reach; d += by) {
		if (blocked(int(std::floor((x + ux * d) / square)), int(std::floor((z + uz * d) / square))))
			return false;
	}
	return true;
}

// a push (fx, fz) on a unit at (x, z): the part that takes it nearer to a blocked square than its room is taken off
template<typename Room, typename Blocked>
void PushWithRoom(float x, float z, float& fx, float& fz, float most, float square, Room&& room, Blocked&& blocked)
{
	constexpr float EPS = 0.01f;
	const RoomShort here = ShortOfRoom(x, z, most, square, room, blocked);
	if (here.inside)
		return;   // on a building's squares already (an idle unit on a factory's deck): the push is what gets it off
	const float had = here.by;
	for (int t = 0; t < 2; t++) {   // a wall and the one across a corner
		const RoomShort s = ShortOfRoom(x + fx, z + fz, most, square, room, blocked);
		if (s.inside)
			break;
		const float in = fx * s.nx + fz * s.nz;
		if (s.by <= had + EPS || in >= 0.0f)
			return;
		const float off = std::max(in, had - s.by);   // no more than it lost
		fx -= off * s.nx;
		fz -= off * s.nz;
	}
	if (const RoomShort s = ShortOfRoom(x + fx, z + fz, most, square, room, blocked); s.inside || s.by > had + EPS)
		fx = fz = 0.0f;
}

// A unit the room gets nowhere (met head on beside a wall, turned back at a corner) goes on without it: seven more of 833 stood until their
// order ended (L24120 to L24145). Asked at every step it wants to make
struct RoomWait {
	float x = 0.0f, z = 0.0f;   // where it was counted from
	int since = -1, seen = -1;  // frames: counted from, last asked
	bool off = false;

	bool Keeps(float px, float pz, int frame, int second, float square)
	{
		constexpr float ON_AGAIN = 3.0f;   // DESIGN: squares it goes without the room
		const float d2 = (px - x) * (px - x) + (pz - z) * (pz - z);
		const bool fresh = seen < 0 || frame - seen > second;   // it stood or had no order
		const float far2 = off ? ON_AGAIN * square * ON_AGAIN * square : square * square;
		if (fresh || d2 >= far2) {
			x = px; z = pz;
			since = frame;
			off = false;
		} else if (frame - since >= second) {   // DESIGN: a second within one square
			off = true;
		}
		seen = frame;
		return !off;
	}
};

// QA only. One stack sample. Neither the simulation nor the room policy reads a log or an earlier sample.
struct WallQASample {
	RoomShort ahead;
	float here = 0, into = -2;
	int full = 0, reduced = 0, line = -1;
	float way = -9, rway = -9;
	const char* choice = "raw";
	bool changed = false;
};

// The step (dx, dz) from (x, z) led round blocked squares: the room it wants, or `least` on every side (what a gap one square wide leaves)
// where the first gets it nowhere. One that is too near already works its way out as it goes on.
// No longer than asked. False: the step stays as it was (nothing near, no room, or it leads straight at the wall, which the step rules settle)
template<typename Room, typename Blocked>
bool StepWithRoom(float x, float z, float& dx, float& dz, float most, float least, float square, Room&& room, Blocked&& blocked, bool glance = true, WallQASample* qa = nullptr)
{
	const float len = std::sqrt(dx * dx + dz * dz);
	if (len <= 0.0f || most <= 0.0f)
		return false;
	constexpr float OUT = 0.5f;          // DESIGN: of the step, sideways out of a place too near
	constexpr float ENOUGH = 0.25f;      // DESIGN: of the step, kept on its way; less and the narrower room is asked too
	constexpr float LEAST_WAY = 0.02f;   // DESIGN: less is straight at the wall
	float best = LEAST_WAY, bx = 0.0f, bz = 0.0f;
	const auto ask = [&](auto&& want, bool reduced) {
		const RoomShort here = ShortOfRoom(x, z, most, square, want, blocked);
		if (qa != nullptr) {
			if (!reduced) qa->here = here.by;
			(reduced ? qa->reduced : qa->full) = here.inside ? 1 : 2;
		}
		if (here.inside)
			return false;
		const RoomPlace to = KeepRoom(x + dx, z + dz, most, std::max(0.0f, here.by - OUT * len), square, want, blocked,
			(qa != nullptr && !reduced) ? &qa->ahead : nullptr);
		if (!to.clear)
			return false;
		float sx = to.x - x, sz = to.z - z;
		if (const float got = std::sqrt(sx * sx + sz * sz); got > len) { sx *= len / got; sz *= len / got; }
		const float way = (sx * dx + sz * dz) / (len * len);
		if (qa != nullptr) {
			(reduced ? qa->reduced : qa->full) = 3;
			(reduced ? qa->rway : qa->way) = way;
			if (way >= best) qa->choice = reduced ? "reduced" : "full";
		}
		if (way >= best) { best = way; bx = sx; bz = sz; }
		return way >= ENOUGH;
	};
	if (!ask(room, false)) {
		// a wall square ahead is no gap: the narrower room only brings it nearer
		constexpr float SQUARE_AHEAD = 0.98f;   // DESIGN: the cosine
		const RoomShort ahead = ShortOfRoom(x + dx, z + dz, most, square, room, blocked);
		const float ux = dx / len, uz = dz / len, into = ahead.nx * ux + ahead.nz * uz;
		if (qa != nullptr) { qa->into = into; qa->ahead = ahead; }
		const auto noteLine = [qa](bool clear) {
			if (qa != nullptr) qa->line = int(clear);
			return clear;
		};
		bool aside = false;
		if (ahead.by > 0.0f && !ahead.inside && noteLine(LineFree(x, z, ux, uz, 2.0f * most, square, blocked))) {
			// its line passes beside the corner: aside until its box does too, as long as that brings it no nearer to anything else
			float ax = ahead.nx - into * ux, az = ahead.nz - into * uz;
			if (const float a = std::sqrt(ax * ax + az * az); a > 1e-4f) {
				ax *= len / a; az *= len / a;
				const auto whole = [most](float, float) { return most; };
				const RoomShort here = ShortOfRoom(x, z, most, square, whole, blocked), there = ShortOfRoom(x + ax, z + az, most, square, whole, blocked);
				aside = !there.inside && there.by <= here.by + 0.01f;
				if (aside) { bx = ax; bz = az; }
				if (qa != nullptr && aside) qa->choice = "aside";
			}
		}
		if (!aside && into > -SQUARE_AHEAD) {
			// Coming almost head on, the forward part left along a wall can be tiny even when
			// there is room to pass (L24172, T3 artillery). Try the step's length along the
			// wall before giving up clearance. A closed lane still takes the narrower room.
			if (glance && best > LEAST_WAY && ahead.by > 0.0f && !ahead.inside && into < 0.0f) {
				const float along = ux * ahead.nz - uz * ahead.nx;
				if (std::fabs(along) >= ENOUGH) {
					const float side = along > 0.0f ? len : -len;
					const float ax = side * ahead.nz, az = -side * ahead.nx;
					const RoomShort there = ShortOfRoom(x + ax, z + az, most, square, room, blocked);
					if (!there.inside && there.by <= 0.01f) {
						bx = ax; bz = az;
						aside = true;
						if (qa != nullptr) qa->choice = "glance";
					}
				}
			}
			if (!aside)
				ask([least](float, float) { return least; }, true);
		}
	}
	if ((bx == 0.0f && bz == 0.0f) || std::fabs(bx - dx) + std::fabs(bz - dz) < 1e-4f)
		return false;
	dx = bx; dz = bz;
	if (qa != nullptr) qa->changed = true;
	return true;
}

}
