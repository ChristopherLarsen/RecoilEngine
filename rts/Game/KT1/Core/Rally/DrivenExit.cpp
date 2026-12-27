/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core: the driven factory exit (DrivenExit.h). Float, no engine include; sqrt is correctly rounded (IEEE), so
// the path is the same on every machine.
#pragma GCC optimize("fp-contract=off")

#include "DrivenExit.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Rally {

namespace {

constexpr int32_t TURN = 65536;   // DESIGN (engine fact): heading units a full turn
constexpr int32_t HALF_TURN = 32768;

// the signed shortest heading difference b - a
int32_t HeadingDiff(int32_t a, int32_t b) {
	int32_t d = (b - a) % TURN;
	if (d < 0) d += TURN;
	if (d >= HALF_TURN) d -= TURN;
	return d;
}

int32_t Wrap(int32_t h) {
	int32_t w = h % TURN;
	if (w < 0) w += TURN;
	if (w >= HALF_TURN) w -= TURN;
	return w;   // -32768..32767, the engine's short heading
}

// from `from` towards `to` at `rate` per frame for `frames` frames
int32_t Turned(int32_t from, int32_t to, float rate, float frames) {
	const int32_t d = HeadingDiff(from, to);
	const float most = std::max(0.0f, rate * frames);
	const float ad = static_cast<float>(d < 0 ? -d : d);
	if (most >= ad) return Wrap(to);
	const int32_t step = static_cast<int32_t>(most);
	return Wrap(from + (d < 0 ? -step : step));
}

float Smooth(float u) { return u * u * (3.0f - 2.0f * u); }   // DESIGN: the drift onto the centre line eases in and out
float SmoothSlope(float u) { return 6.0f * u * (1.0f - u); }

int32_t CeilFrames(float f) { return static_cast<int32_t>(std::ceil(f - 1e-4f)); }   // DESIGN: a float sum a hair over a whole frame is that frame

} // namespace

bool SidePoint(float ux, float uz, float gx, float gz, float sx, float sz, float over, float clear, float turnCos, float turnSin, float& wx, float& wz) {
	const float lx = gx - ux, lz = gz - uz;
	const float len = std::sqrt(lx * lx + lz * lz);
	if (len <= 0) return false;
	const float dx = lx / len, dz = lz / len;
	const float along = (sx - ux) * dx + (sz - uz) * dz;
	if (along <= 0 || along >= len) return false;
	const float side = (sx - ux) * dz - (sz - uz) * dx;   // how far the unit's middle is to one side of the line; the line passes on the other
	if (std::abs(side) >= over) return false;
	const float s = side > 0 ? -1.0f : 1.0f;
	const float out = clear * turnCos, on = clear * turnSin;
	wx = sx + s * dz * out + dx * on;
	wz = sz - s * dx * out + dz * on;
	return true;
}

float CornerPast(float restAlong, float restAcross, float halfAlong, float halfAcross, float clear, float least, float most) {
	const float first = std::max(least, halfAlong + clear);
	if (restAlong >= halfAlong + clear) return first;   // the whole leg lies past the edge
	const float across = std::fabs(restAcross);
	if (across < halfAcross + clear) return -1;
	for (float out = first; out <= most; out += 1.0f) {   // DESIGN: to the elmo
		// how far the building's corner lies inside the leg's line
		const float back = out - restAlong;
		if (((out - halfAlong) * across - halfAcross * back) >= clear * std::sqrt(back * back + across * across)) return out;
	}
	return -1;
}

bool StopShort(float cx, float cz, float sx, float sz, float touch, float gap, float& rx, float& rz) {
	if (std::fabs(rx - sx) >= touch || std::fabs(rz - sz) >= touch) return false;
	const float bx = cx - rx, bz = cz - rz;
	float share = 2;   // of the leg; over 1: no room
	if (bx != 0) share = std::min(share, ((bx > 0 ? gap : -gap) - (rx - sx)) / bx);
	if (bz != 0) share = std::min(share, ((bz > 0 ? gap : -gap) - (rz - sz)) / bz);
	if (!(share > 0 && share < 1)) return false;
	rx += bx * share;
	rz += bz * share;
	return true;
}

float TrapezoidFrames(float len, float vmax, float accel, float brake) {
	if (len <= 0 || vmax <= 0 || accel <= 0 || brake <= 0) return 0;
	const float dUp = vmax * vmax / (2.0f * accel);
	const float dDown = vmax * vmax / (2.0f * brake);
	if (dUp + dDown <= len) return vmax / accel + (len - dUp - dDown) / vmax + vmax / brake;
	const float peak = std::sqrt(2.0f * accel * brake * len / (accel + brake));
	return peak / accel + peak / brake;
}

float TrapezoidAt(float len, float vmax, float accel, float brake, float t) {
	if (len <= 0 || t <= 0) return 0;
	if (vmax <= 0 || accel <= 0 || brake <= 0) return 0;
	const float total = TrapezoidFrames(len, vmax, accel, brake);
	if (t >= total) return len;
	const float dUp = vmax * vmax / (2.0f * accel);
	const float dDown = vmax * vmax / (2.0f * brake);
	float peak = vmax;
	float cruise = 0;
	if (dUp + dDown <= len) cruise = (len - dUp - dDown) / vmax;
	else peak = std::sqrt(2.0f * accel * brake * len / (accel + brake));
	const float tUp = peak / accel;
	if (t <= tUp) return 0.5f * accel * t * t;
	if (t <= tUp + cruise) return 0.5f * accel * tUp * tUp + peak * (t - tUp);
	const float left = total - t;
	return std::min(len, len - 0.5f * brake * left * left);
}

DrivePlan MakePlan(const DriveFacts& f, int32_t startFrame) {
	DrivePlan p;
	p.start = startFrame;
	p.motion = f.motion;
	p.x0 = f.ux;
	p.z0 = f.uz;
	p.ax = f.sideX;
	p.az = f.sideZ;
	p.corner = f.corner;
	const float px = -p.az, pz = p.ax;   // across the exit axis
	const float relX = f.ux - f.fx, relZ = f.uz - f.fz;
	const float along0 = relX * p.ax + relZ * p.az;
	const float lat0 = relX * px + relZ * pz;
	float endAlong = f.cornerAlong, endLat = 0;
	if (!p.corner) {   // straight to the rest point: leg 1 ends there
		endAlong = f.restX * p.ax + f.restZ * p.az;
		endLat = f.restX * px + f.restZ * pz;
	}
	p.cx = f.fx + p.ax * endAlong + px * endLat;
	p.cz = f.fz + p.az * endAlong + pz * endLat;
	p.len1 = std::max(0.0f, endAlong - along0);
	p.latD = lat0 - endLat;
	p.edgeAlong = std::max(1.0f, f.edge - along0);   // DESIGN: at least one elmo
	p.rx = p.corner ? f.fx + f.restX : p.cx;
	p.rz = p.corner ? f.fz + f.restZ : p.cz;
	p.h0 = Wrap(f.heading);
	p.h1 = Wrap(f.axisHeading);
	p.h2 = p.h1;
	p.pivotStart = f.pivotStart;
	const int32_t d = HeadingDiff(p.h0, p.h1);
	const int32_t ad = d < 0 ? -d : d;
	int32_t pivot = 0;
	if (ad > 0 && f.motion.turnRate > 0) pivot = CeilFrames(static_cast<float>(ad) / f.motion.turnRate);
	p.wait = std::max(f.firstMove, pivot > 0 ? f.pivotStart + pivot : f.firstMove);
	if (p.corner) {
		const float dx = p.rx - p.cx, dz = p.rz - p.cz;
		p.len2 = std::sqrt(dx * dx + dz * dz);
		// R8c: the measured slow time holds the braking into the corner and the start out of it; the dwell is the rest of it
		float natural = 0;
		if (f.motion.brake > 0 && f.motion.accel > 0) natural = f.slowSpeed / f.motion.brake + f.slowSpeed / f.motion.accel;
		p.dwell = std::max(0, f.slowFrames - static_cast<int32_t>(std::floor(natural + 0.5f)));
	}
	return p;
}

int32_t PlanFrames(const DrivePlan& p) {
	const DriveMotion& m = p.motion;
	float t = static_cast<float>(p.wait) + TrapezoidFrames(p.len1, m.maxSpeed, m.accel, m.brake);
	if (p.corner) t += static_cast<float>(p.dwell) + TrapezoidFrames(p.len2, m.maxSpeed, m.accel, m.brake);
	return CeilFrames(t);
}

DrivePose PoseAt(const DrivePlan& p, int32_t n) {
	const DriveMotion& m = p.motion;
	DrivePose o;
	if (n < p.wait) {
		o.x = p.x0;
		o.z = p.z0;
		o.useHeading = true;
		o.heading = n <= p.pivotStart ? p.h0 : Turned(p.h0, p.h1, m.turnRate, static_cast<float>(n - p.pivotStart));
		return o;
	}
	const float t = static_cast<float>(n - p.wait);
	const float t1 = TrapezoidFrames(p.len1, m.maxSpeed, m.accel, m.brake);
	const float px = -p.az, pz = p.ax;
	if (t < t1) {
		const float s = TrapezoidAt(p.len1, m.maxSpeed, m.accel, m.brake, t);
		const float u = std::min(1.0f, s / p.edgeAlong);
		const float lat = p.latD * (1.0f - Smooth(u));
		const float back = p.len1 - s;
		o.x = p.cx - p.ax * back + px * lat;
		o.z = p.cz - p.az * back + pz * lat;
		const float slope = u < 1.0f ? -p.latD * SmoothSlope(u) / p.edgeAlong : 0.0f;
		o.dx = p.ax + px * slope;
		o.dz = p.az + pz * slope;
		o.moving = true;
		return o;
	}
	if (!p.corner || p.len2 <= 0) {
		o.x = p.cx;
		o.z = p.cz;
		o.useHeading = true;
		o.heading = p.h1;
		o.done = true;
		return o;
	}
	const float tc = t - t1;   // since the corner
	o.useHeading = true;
	o.heading = Turned(p.h1, p.h2, m.turnRate, tc);
	if (tc < static_cast<float>(p.dwell)) {
		o.x = p.cx;
		o.z = p.cz;
		return o;
	}
	const float t2 = tc - static_cast<float>(p.dwell);
	const float total2 = TrapezoidFrames(p.len2, m.maxSpeed, m.accel, m.brake);
	const float s = TrapezoidAt(p.len2, m.maxSpeed, m.accel, m.brake, t2);
	o.x = p.cx + (p.rx - p.cx) * (s / p.len2);
	o.z = p.cz + (p.rz - p.cz) * (s / p.len2);
	o.moving = t2 < total2;
	o.done = t2 >= total2;
	return o;
}

} // namespace KT1::Core::Rally
