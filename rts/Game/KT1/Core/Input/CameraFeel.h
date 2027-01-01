/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The camera's UI side (LuaUI/Widgets/cam_kardashev.lua, config/camera.lua CAM, lib/strat_zoom.lua, farview_fade.lua): limits,
// zoom keys, the eased turn and the far-view fades. No engine include.

#ifndef KT1_CORE_INPUT_CAMERA_FEEL_H
#define KT1_CORE_INPUT_CAMERA_FEEL_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace KT1::Core::Input {

// A shot can leave sight before it expires, and its numeric slot can be
// reused during the hold. Only the original visible object advances focus.
struct CameraShot {
	int id = -1;
	std::int64_t serial = 0;
	float timeout = 0.0f, hold = 0.0f;
	int ally = -1;
	bool full = false;
	bool ChangeViewer(int nextAlly, bool nextFull) {
		const bool restricted = !nextFull && (full || ally != nextAlly);
		if (restricted) id = -1;
		ally = nextAlly;
		full = nextFull;
		return restricted;
	}
	void Start(int slot, std::int64_t instance, float seconds) {
		id = slot;
		serial = instance;
		hold = timeout = seconds;
	}
	bool Advance(std::int64_t instance, bool visible, float dt) {
		if (id < 0) return false;
		if (visible && instance == serial) {
			hold = timeout;
			return true;
		}
		hold -= dt;
		if (hold <= 0.0f) id = -1;
		return false;
	}
};

// The look key's pin. PARITY: FAF pins the pointer only while the space drag may turn the view (spaceDragActive); over the
// spin gate the pointer moves freely and the anchor goes with it, so the view does not jump when the gate opens.
struct LookPin {
	float x = 0, y = 0;                   // the anchor
	float dx = 0, dy = 0;                 // the last step's motion
	bool Move(float mouseX, float mouseY, bool allowed) {   // true: put the pointer back on the anchor
		dx = mouseX - x;
		dy = mouseY - y;
		if (dx == 0.0f && dy == 0.0f) return false;
		if (allowed) return true;
		x = mouseX;
		y = mouseY;
		return false;
	}
	bool Moved() const { return dx != 0.0f || dy != 0.0f; }
};

// config/camera.lua CAM; the widget's own numbers, the build's values replace them
struct CamValues {
	float fovLongTan = 0.55f;             // DESIGN (2026-11-10)
	float limitFactor = 1.2f;             // DESIGN (2026-11-10)
	float limitMargin = 4.0f;             // DESIGN (2026-11-10): map units
	float keyShare = 0.03f, keyShareFast = 0.1f;   // DESIGN (2026-11-10): of the zoom range a key press
};
inline constexpr float ELMOS_A_UNIT = 8.0f;        // REQ OUT-0001

struct CamLimits { float fov = 0, margin = 1, dMax = 0; };   // fov: degrees
inline float TanV(const CamValues& v, float width, float height) { return v.fovLongTan * height / std::max({width, height, 1.0f}); }   // CAM-001 R1
inline CamLimits LimitsOf(const CamValues& v, float width, float height, float mapX, float mapZ) {
	constexpr float HALF_TURN = 180.0f;   // DESIGN: degrees
	const float tanV = TanV(v, width, height), side = std::max(mapX, mapZ) / ELMOS_A_UNIT;
	const float tanH = v.fovLongTan * width / std::max({width, height, 1.0f});
	CamLimits out;
	out.fov = 2.0f * std::atan(tanV) * HALF_TURN / std::numbers::pi_v<float>;
	out.margin = v.limitFactor * (side + v.limitMargin) / side * std::min(1.0f, tanH / tanV);   // the controller fits the tighter axis; R5 fixes zoom_max by tan_v
	out.dMax = v.limitFactor * (side + v.limitMargin) / (2.0f * tanV) * ELMOS_A_UNIT;           // CAM-001 R5
	return out;
}
// The retired wheel multiplier went up to 2x. In the ambiguous 1 and 2
// cases preserve the old Camera tab's setting. Other sliders had unique ids.
inline float LegacyCameraValue(float old, float base, bool sharedWheel) {
	constexpr float OLD_MAX = 2.0f;   // DESIGN: last legacy wheel choice
	return sharedWheel && old > OLD_MAX ? old : old * base;
}
// 19-012: speed is relative to the normal rotation rate. The Ctrl row
// stores a scale of the accelerated rate, with its default labelled 2x.
inline float KeyboardTurnRate(float degrees, float boost, float speed, float fast, bool ctrl) {
	const float normal = degrees * std::clamp(speed, 0.1f, 10.0f);   // DESIGN: 10% to 1000%
	const float accel = std::max(1.0f, boost * std::clamp(fast, 0.5f, 5.0f));   // DESIGN: nominal 1x through 10x
	return normal * (ctrl ? accel : 1.0f) * std::numbers::pi_v<float> / 180.0f;
}
// CAM-002 R3: the target distance after a zoom key (dir -1 in, 1 out)
inline float KeyZoom(const CamValues& v, float dMin, float dMax, float u, int dir, bool fast) {
	const float t = dMin * std::pow(dMax / dMin, u);
	return std::clamp(t + static_cast<float>(dir) * (fast ? v.keyShareFast : v.keyShare) * (dMax - dMin), dMin, dMax);
}
// CAM-002 R8 (UI-402): lock_zoom: while on, wheel notches do nothing; zoom keys and other paths pass
struct ZoomLock {
	bool on = false;
	void Toggle() { on = !on; }
	float Gate(float notches, bool pointer) const { return on && pointer ? 0.0f : notches; }
};

inline float WrapAngle(float a) {
	constexpr float PI = std::numbers::pi_v<float>;
	const float m = std::fmod(a + PI, 2.0f * PI);
	return (m < 0.0f ? m + 2.0f * PI : m) - PI;
}

// ---- parity plan 2 (camera and zoom): the zoom is the visible ground width at the focus ----

// C-1: the eye distance that shows `width` across the screen at the focus, for a horizontal fov (degrees); and back
inline float EyeOfWidth(float width, float hfovDeg) {
	return width / (2.0f * std::tan(hfovDeg * 0.5f * std::numbers::pi_v<float> / 180.0f));
}
inline float WidthOfEye(float eye, float hfovDeg) {
	return eye * 2.0f * std::tan(hfovDeg * 0.5f * std::numbers::pi_v<float> / 180.0f);
}
// PARITY (faf-re GeomCamera3::Init, viewport.r[1]; CameraImpl::LODMetric): the original compares every zoom threshold
// (icons, health bars, model and shadow cut-offs) with the width of the view at the focus, not with the eye distance.
// Elmos; the same measure the model cut-off takes at each unit's own depth (Core::MeshDissolve::WidthAt).
struct CameraZoom {
	float width = 0.0f, hfovDeg = 60.0f, aspect = 1.0f;   // DESIGN: until the camera sets them
	float Eye() const { return EyeOfWidth(width, hfovDeg); }   // where the camera stands
	// what the thresholds are compared with. PARITY (GeomCamera3.cpp BuildD3DProjectionMatrixFov): on a view taller than
	// wide the angle spans the height (VFovOf), so the width really seen is the zoom times the aspect
	float Measure() const { return aspect < 1.0f ? width * aspect : width; }
};
// CAM-001 F: a zoom asked for outside its range is held at the nearer limit
inline float HoldZoom(float w, float wMin, float wMax) { return std::clamp(w, wMin, wMax); }
// C-4: where a zoom sits in its range, 0 (closest) .. 1 (furthest), in log zoom
inline float ZoomShare(float w, float wMin, float wMax) {
	if (wMax <= wMin) return 0.0f;
	return std::clamp(std::log(std::max(w, 1e-3f) / wMin) / std::log(wMax / wMin), 0.0f, 1.0f);
}
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
// the vertical fov (degrees) the engine draws with for a horizontal one: on a landscape view the horizontal angle spans
// the width; a portrait view keeps the angle on its height
inline float VFovOf(float hfovDeg, float aspect) {
	if (aspect <= 1.0f) return hfovDeg;
	const float half = hfovDeg * 0.5f * std::numbers::pi_v<float> / 180.0f;
	return 2.0f * std::atan(std::tan(half) / aspect) * 180.0f / std::numbers::pi_v<float>;
}
// C-2: the furthest zoom (width, map units) for a playable area of playW x playH map units: each axis on its own, the
// height one through the view's aspect
inline float MaxZoomWidth(float playW, float playH, float aspect, float factor, float margin) {
	return std::max((playW + margin) * factor, (playH + margin) * factor * aspect);
}
// the eye distance -> width inverse while the fov follows the width (C-4): w = 2 d tan(fov(w) / 2), by fixed point (the
// fov changes a few degrees over the whole range, so it settles in a handful of passes)
template<typename FovOfWidth>
inline float WidthAtEye(float eye, FovOfWidth fovOf) {
	float w = eye;
	for (int i = 0; i < 24; ++i) w = WidthOfEye(eye, fovOf(w));
	return w;
}
// C-5: one frame of the zoom glide in log2 space: the step is the rest times k plus a floor (octaves a second), never
// past the target, so it lands with no jump
inline float GlideLog2(float now, float target, float dt, float k, float floor) {
	const float rest = target - now, mag = std::abs(rest);
	const float step = std::min(mag, (k * mag + floor) * std::max(dt, 0.0f));
	return now + std::copysign(step, rest);
}
// C-7: one frame of the turn back: the heading (0 = north) and the elevation each step toward their targets at `rate`
// (rad/s); true once both are within `tol`, and then they are set on their targets
inline bool RevertStep(float& heading, float& elev, float elevTarget, float dt, float rate, float tol) {
	const float step = rate * std::max(dt, 0.0f);
	heading = WrapAngle(heading);
	heading += std::clamp(-heading, -step, step);
	elev += std::clamp(elevTarget - elev, -step, step);
	if (std::abs(heading) >= tol || std::abs(elev - elevTarget) >= tol) return false;
	heading = 0.0f;
	elev = elevTarget;
	return true;
}
// C-3: one axis of the focus limit: the focus stays (zoom / max) x half the extent inside each border, the same at both
// ends; at the furthest zoom it is the middle
inline float ZoomClamp(float p, float lo, float hi, float zoom, float zoomMax) {
	const float share = zoomMax > 0.0f ? std::clamp(zoom / zoomMax, 0.0f, 1.0f) : 1.0f;
	const float half = (hi - lo) * 0.5f * share;
	return std::clamp(p, lo + half, hi - half);
}
// one frame of the eased turn: lands exactly on the target and stops
inline float EaseTurn(float now, float target, float dt, float tau) {
	constexpr float END = 0.002f, LONGEST = 0.1f;      // DESIGN: rad, the end margin; s
	const float rest = target - now;
	const float r = tau > 0.0f ? (std::abs(rest) + END) * std::exp(-std::min(dt, LONGEST) / tau) - END : 0.0f;
	return r <= 0.0f ? target : target - (rest > 0.0f ? r : -r);
}

// lib/strat_zoom.lua
inline float Smooth(float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);     // DESIGN: smoothstep
}
constexpr float ICON_SWITCH = 130.0f * 8.0f;   // PARITY (icons I-2): the default switch zoom, 130 map units of 8 elmos
// 0 below the icon switch, 1 from it on. Both in elmos of visible width (CameraZoom::Measure), not of eye distance
inline float IconAlpha(float measure, float at = ICON_SWITCH) {
	return Smooth(measure - (at - 1.0f));
}
inline float FarShare(float d, float fit) {            // K: 0 at play zoom, 1 at the whole-map view
	constexpr float START = 1500.0f;      // PLACEHOLDER: elmos
	return fit <= START ? (d >= fit ? 1.0f : 0.0f) : Smooth((d - START) / (fit - START));
}

// The option overlayzoom: floating labels and ping rings are not drawn from this visible width on (map units); 0: always drawn
inline bool OverlaysHidden(float zoom, float limit) { return limit > 0.0f && zoom >= limit; }
// Whether the view turns back to north when a turn ends. The look key's does unless the free camera keeps it (C-7), the rotate
// keys' does not; the option cam_northup makes both turn back
inline bool TurnsBack(bool northUp, bool freeCamera, bool rotateKey) { return northUp || (!freeCamera && !rotateKey); }

// lib/farview_fade.lua
// PARITY:UI19 every ring, the overlay's too, is as strong over the whole map as up close (rangeoverlayparams.lua has one colour for
// both); DESIGN: a shade less where units are icons
inline float RingAlpha(float iconA) {
	constexpr float FAR = 0.9f;           // DESIGN
	return 1.0f - (1.0f - FAR) * std::clamp(iconA, 0.0f, 1.0f);
}
inline float RingWidth(float base, float iconA) { return base * (1.0f + 0.6f * std::clamp(iconA, 0.0f, 1.0f)); }   // DESIGN: 1.6 x far out
inline float LineWidth(float base, float iconA) { return std::min(base, base + (1.0f - base) * std::clamp(iconA, 0.0f, 1.0f)); }

} // namespace KT1::Core::Input

#endif
