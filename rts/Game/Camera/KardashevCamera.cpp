/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// supcom: our own camera controller (Kardashev Type One; owner decision 2026-10-29), beside the stock CSpringController,
// which stays untouched and selectable (springsetting KardashevCamera = 0, or CamModeName = "spring").
//
// The view is a focus on the ground or water surface, a heading, and a zoom: the visible ground width at the focus
// (parity plan 2, C-1). Its place in the range, u, runs 0 at the closest zoom to 1 at the furthest, in log zoom (every
// wheel notch moves u by the same amount). The angle below the horizon and the horizontal field of view follow u on one
// curve: low, oblique and wide close in, almost straight down far out; the eye distance follows from the width and the
// fov. Only the zoom eases (in log space, a rate with a floor, so it lands with no jump). Zooming in scales the focus
// toward the ground under the pointer by each frame's zoom ratio; zooming out has no anchor and the focus limit draws the
// view to the middle of the playable area. The look key turns and tilts the view (only below a zoom, or in the free
// camera); letting it go turns the view back to north and the zoom's own angle at a fixed rate, unless the free camera
// keeps it. Tracking follows a unit's drawn (interpolated) position, or its transport's; the lock does the same for one
// unit (the player's commander, set by Lua) while it is selected. Lua reads and drives it through
// Spring.Get/SetCameraState (keys in GetState and SetState below). Display only: nothing here touches the simulation.
//
// Parity plan 2 (Planning/docs/plans/parity/PARITY-PLAN-2-CAMERA-ZOOM.md) describes the original's behaviour this follows;
// the numbers come from the data set (gamedata/camera_values), never equal to the original's.

#include "KardashevCamera.h"
#include "Game/Camera/SupComCamFar.h"
#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Core/Input/CameraPan.h"
#include "Game/KT1/Core/Input/Edge.h"

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/MouseHandler.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/Unit.h"
#include "Rendering/Env/Particles/ProjectileDrawer.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/Input/KeyInput.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/MathConstants.h"
#include "System/SpringMath.h"
#include "System/Misc/SpringTime.h"

#include "System/Misc/TracyDefs.h"

#include <tuple>
#include <utility>
#include <SDL_keyboard.h>

#include <algorithm>
#include <cmath>

CONFIG(bool,  KardashevCamera).defaultValue(true).description("supcom: start in our own camera (KardashevCamera); 0 starts the stock spring camera (CamMode) as in Recoil.");
CONFIG(float, KardashevCamWheelSensitivity).defaultValue(1.0f).minimumValue(0.01f).maximumValue(4.0f).description("supcom: KardashevCamera wheel notch size, times the default.");
CONFIG(float, KardashevCamPanSpeed).defaultValue(1.0f).minimumValue(0.1f).maximumValue(5.0f).description("supcom: KardashevCamera pan speed (keys, edge, middle-drag), times the default.");
CONFIG(float, KardashevCamRotateSpeed).defaultValue(1.0f).minimumValue(0.1f).maximumValue(4.0f).description("supcom: KardashevCamera rotation speed, times the default.");
CONFIG(bool,  KardashevCamInvertPan).defaultValue(false).description("supcom: KardashevCamera middle-drag pans the other way.");
CONFIG(bool,  KardashevCamEdgePan).defaultValue(true).description("supcom: KardashevCamera screen-edge panning of the main view; 0 turns it off.");
CONFIG(bool,  KardashevCamArrowPan).defaultValue(true).description("supcom: KardashevCamera arrow-key panning of the main view; 0 turns it off.");
CONFIG(float, KardashevCamPanFastScale).defaultValue(1.0f).minimumValue(0.25f).maximumValue(4.0f).description("supcom: KardashevCamera accelerated pan (the fast modifier held): the pan speed multiplier is scaled by this.");
CONFIG(float, KardashevCamEdgeSpeed).defaultValue(1.0f).minimumValue(0.1f).maximumValue(4.0f).description("supcom: KardashevCamera screen-edge pan speed, times the pan speed.");
CONFIG(float, KardashevCamEdgeBand).defaultValue(KT1::Core::Input::BAND_PX).minimumValue(1.0f).maximumValue(100.0f).description("supcom: KardashevCamera edge scroll within this many pixels of the screen border.");

// The fixed numbers of the camera. DESIGN (2026-10-29): chosen by us and tuned by feel and screenshots (docs/ui/camera.md
// in the game repository). The numbers the game tunes (proportions and pacing: limits, the curve, the wheel step, the
// glide, pan speeds, rotation, the pop) are CKardashevCamera::Feel in the header, settable from Lua.
namespace kcam {
	constexpr float KEY_ZOOM         = 8.0f;                    // zoom keys: notches per second
	constexpr float KEY_ZOOM_FAST    = 2.5f;                    // Shift on the zoom keys
	// tilt
	constexpr float TILT_STEP        = 4.0f * math::DEG_TO_RAD; // one modifier+wheel notch
	constexpr float TILT_DRAG        = 90.0f * math::DEG_TO_RAD; // modifier+drag over the screen's height
	constexpr float KEY_TILT         = 1.0f;                    // modifier+keys (rad/s)
	constexpr float RELEASE_BAND     = 2.5f * math::DEG_TO_RAD; // a set angle this close to the curve's is the curve's
	constexpr float ELEV_MAX         = 88.0f * math::DEG_TO_RAD; // terrain clearance steepens up to here
	constexpr float TURNED           = 1e-3f;                   // a heading further than this (rad) from north is a turn
	// rotation
	constexpr float ROT_DRAG         = 1.0f;                    // turns per screen width of modifier+drag
	constexpr float KEY_ROT          = 1.5f;                    // modifier+keys (rad/s)
	// pan
	constexpr float PIN_U            = 0.999f;                  // from here the zoom counts as the farthest (the inset limits)
	constexpr float PAN_TOL          = 1.0f;                    // a focus set further than this (elmos) is a move (ends tracking)
	// terrain
	constexpr int   CLEAR_SAMPLES    = 16;
	constexpr float CLEAR_STEP       = 1.0f * math::DEG_TO_RAD; // over a hill the view steepens in steps of this
	// keys
	constexpr float START_U          = 0.55f;                   // the view before anything sets one
	constexpr float POP_GLIDE        = 0.3f;                    // the reset key's glide (s)
	constexpr float ELMOS_A_UNIT     = KT1::Core::Input::ELMOS_A_UNIT;
}

namespace {
	namespace CI = KT1::Core::Input;

	// 2 (deselected) and 6 (lost from sight) are retired (wheel-zoom 2026-10-31): tracking is a latched follow
	enum TrackEnd { END_NONE = 0, END_PAN = 1, END_DIED = 3, END_KEY = 4, END_SCRIPT = 5 };

	float Smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
	float Shape(float u, float shape) { u = std::clamp(u, 0.0f, 1.0f); return (1.0f - shape) * u + shape * Smooth(u); }

	float FocusHeight(float x, float z) { return CGround::GetHeightAboveWater(x, z, false); }

	bool CanSee(const CUnit* u) {
		return gu->spectatingFullView || (teamHandler.IsValidAllyTeam(gu->myAllyTeam) &&
			(u->allyteam == gu->myAllyTeam || (u->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0));
	}

	bool CanFollow(const CProjectile* pr) {
		return pr != nullptr && pr->weapon && !pr->deleteMe &&
			(gu->spectatingFullView || (teamHandler.IsValidAllyTeam(gu->myAllyTeam) &&
			CProjectileDrawer::CanDrawProjectile(pr, pr->GetAllyteamID())));
	}

	bool IsSelected(int unitID) {
		const auto& su = selectedUnitsHandler.selectedUnits;
		return su.find(unitID) != su.end();
	}
}


CKardashevCamera::CKardashevCamera()
{
	RECOIL_DETAILED_TRACY_ZONE;
	playRect = float4(0.0f, 0.0f, mapDims.mapx * SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE);
	pos = float3(playRect.x + playRect.z, 0.0f, playRect.y + playRect.w) * 0.5f;
	fov = feel.fovNear;

	configHandler->NotifyOnChange(this, {"KardashevCamera", "KardashevCamWheelSensitivity", "KardashevCamPanSpeed", "KardashevCamRotateSpeed", "KardashevCamInvertPan", "KardashevCamEdgePan", "KardashevCamArrowPan", "KardashevCamEdgeBand", "KardashevCamPanFastScale", "KardashevCamEdgeSpeed", "ScrollWheelSpeed"});
	ConfigUpdate();
}

CKardashevCamera::~CKardashevCamera()
{
	configHandler->RemoveObserver(this);
	iconsHidden = false;
}

void CKardashevCamera::ConfigUpdate()
{
	enabled = configHandler->GetBool("KardashevCamera");
	wheelSens = configHandler->GetFloat("KardashevCamWheelSensitivity");
	panSpeed = configHandler->GetFloat("KardashevCamPanSpeed");
	rotSpeed = configHandler->GetFloat("KardashevCamRotateSpeed");
	invertPan = configHandler->GetBool("KardashevCamInvertPan");
	edgePan = configHandler->GetBool("KardashevCamEdgePan");
	arrowPan = configHandler->GetBool("KardashevCamArrowPan");
	edgeBand = configHandler->GetFloat("KardashevCamEdgeBand");
	panFastScale = configHandler->GetFloat("KardashevCamPanFastScale");
	edgeSpeed = configHandler->GetFloat("KardashevCamEdgeSpeed");
	scrollWheelSpeed = std::max(std::abs(configHandler->GetFloat("ScrollWheelSpeed")), 0.001f);
}

void CKardashevCamera::ConfigNotify(const std::string& key, const std::string& value)
{
	ConfigUpdate();
}


/******************************************************************************/
// the curve

float CKardashevCamera::WidthOfU(float u) const { return lim.wMin * std::pow(lim.wMax / lim.wMin, std::clamp(u, 0.0f, 1.0f)); }
float CKardashevCamera::ShareOf(float w) const { return CI::ZoomShare(w, lim.wMin, lim.wMax); }
float CKardashevCamera::ElevCurve(float u) const { return feel.elevNear + (feel.elevFar - feel.elevNear) * Shape(u, feel.shape); }
float CKardashevCamera::FovCurve(float u) const { return feel.fovNear + (feel.fovFar - feel.fovNear) * Shape(u, feel.shape); }
float CKardashevCamera::EyeOf(float w) const { return CI::EyeOfWidth(w, FovCurve(ShareOf(w))); }
float CKardashevCamera::WidthOfDist(float d) const { return CI::WidthAtEye(std::max(d, 1.0f), [this](float w) { return FovCurve(ShareOf(w)); }); }
float CKardashevCamera::DistOf(float u) const { return EyeOf(WidthOfU(u)); }
float CKardashevCamera::UOf(float d) const { return ShareOf(WidthOfDist(d)); }
float CKardashevCamera::CentreWeight(float u) const
{
	// centreFrom 1: no pull at any zoom; the player keeps the focus out to the far limit, subject only to the edge clamp
	if (feel.centreFrom >= 1.0f)
		return 0.0f;

	return Smooth((u - feel.centreFrom) / std::max(1e-3f, 1.0f - feel.centreFrom));
}
float CKardashevCamera::Elev() const { return rotated? spinElev: ElevCurve(ShareOf(curW)); }
float CKardashevCamera::Aspect() const { return globalRendering->viewSizeX / std::max(1.0f, float(globalRendering->viewSizeY)); }
float3 CKardashevCamera::Heading() const { return float3(std::sin(rotY), 0.0f, -std::cos(rotY)); }

// C-2: the furthest zoom from the playable area (the whole map unless the game sets one) and the view's shape: each axis
// on its own, so a wide map fills the width and a square one the height. The zoom keeps its width; the target is held
// inside the new range, and the current zoom too unless the view is turned
void CKardashevCamera::Refit()
{
	RECOIL_DETAILED_TRACY_ZONE;
	fitAspect = Aspect();
	refitNeeded = false;

	const float playW = (playRect.z - playRect.x) / kcam::ELMOS_A_UNIT, playH = (playRect.w - playRect.y) / kcam::ELMOS_A_UNIT;
	lim.wMin = feel.minDist;
	lim.wMax = std::max(CI::MaxZoomWidth(playW, playH, fitAspect, feel.limitFactor, feel.limitMargin) * kcam::ELMOS_A_UNIT, lim.wMin * 1.5f);

	if (curW < 0.0f)
		curW = tgtW = WidthOfU(kcam::START_U);

	tgtW = std::clamp(tgtW, lim.wMin, lim.wMax);
	if (!rotated)
		curW = std::clamp(curW, lim.wMin, lim.wMax);

	SupComCamFar::minFar = EyeOf(lim.wMax) * SupComCamFar::FAR_FACTOR;   // the player far plane reaches past the furthest view
}


/******************************************************************************/
// input

// n notches (< 0 in); pointer: the wheel (in scales the focus toward the ground under the pointer), false: never anchored
// CAM-002 R8: while the zoom is locked, pointer (wheel) notches are gated to 0; keys (pointer=false) still pass
void CKardashevCamera::Notches(float n, bool pointer)
{
	n = zoomLock.Gate(n, pointer);
	if (n == 0.0f)
		return;

	ZoomAt(tgtW * std::pow(1.0f + feel.stepOut, n), pointer);
}

// the zoom glides to width w (elmos); anchor: zooming in follows the pointer (C-6), never while tracking
void CKardashevCamera::ZoomAt(float w, bool anchor)
{
	tgtW = CI::HoldZoom(w, lim.wMin, lim.wMax);
	diveOn = anchor && tgtW < curW && trackMode == TRACK_NONE;

	if (glideScale <= 0.0f)
		curW = tgtW;
}

// C-7: turn the view by dHeading and tilt it by dElev; it stays turned until it turns back (Revert)
void CKardashevCamera::Turn(float dHeading, float dElev)
{
	const float e = Elev();
	rotated = true;
	reverting = false;
	rotY = CI::WrapAngle(rotY + dHeading);
	spinElev = std::clamp(e + dElev, feel.spinElevMin, feel.spinElevMax);
}

void CKardashevCamera::Tilt(float dElev) { Turn(0.0f, dElev); }

// a heading and elevation set from outside (a restored view, the engine, Lua): turned when off north or off the curve's
// angle (held 1: the angle counts as set, 0: it is the curve's, -1: decide by RELEASE_BAND); elev < -10: keep the angle
void CKardashevCamera::Orient(float heading, float elev, int held)
{
	const float curve = ElevCurve(ShareOf(curW));
	const float e = (elev < -10.0f)? Elev(): elev;
	const bool tilted = (held >= 0)? (held > 0): (std::abs(e - curve) > kcam::RELEASE_BAND);
	rotY = CI::WrapAngle(heading);
	rotated = tilted || std::abs(rotY) > kcam::TURNED;
	reverting = false;
	spinElev = std::clamp(tilted? e: curve, feel.spinElevMin, feel.spinElevMax);
	if (!rotated)
		rotY = 0.0f;
}

// C-7: the look key turns the view only below the gate zoom, or with the free camera
bool CKardashevCamera::SpinAllowed() const
{
	return feel.freeRotate || feel.spinGate <= 0.0f || curW < feel.spinGate * kcam::ELMOS_A_UNIT;
}

void CKardashevCamera::Revert()
{
	if (rotated)
		reverting = true;
}

void CKardashevCamera::Pan(float dRight, float dFwd)
{
	StopTrack(END_PAN);
	diveOn = false;

	const float3 h = Heading();
	pos += (float3(-h.z, 0.0f, h.x) * dRight + h * dFwd);
	pos = ClampFocus(pos, curW);
}

// a pan that goes on while the key or the edge is held: this frame's share, less what the pictures in between have shown
void CKardashevCamera::HeldPan(float dRight, float dFwd, float frameMs)
{
	if (frameMs > 0.0f) {
		heldRight += dRight * 1000.0f / frameMs;
		heldFwd += dFwd * 1000.0f / frameMs;
	}
	const float left = KT1::Core::DrawHost::HoldLeft(settledMs, frameMs);
	Pan(dRight * left, dFwd * left);
}

void CKardashevCamera::KeyMove(float3 move)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const bool* ms = camHandler->GetActiveCamera()->GetMovState();

	if (ms[CCamera::MOVE_STATE_RTT] && feel.freeRotate) {
		Turn(move.x * kcam::KEY_ROT * rotSpeed, move.y * kcam::KEY_TILT);
		Update();
		return;
	}

	// move.xy are seconds of key hold this frame; 19-007: arrow pan gates this branch only (the turn above is unaffected)
	const float rate = KeyRate();
	const auto step = CI::GatePan({move.x * rate, move.y * rate}, CI::PanRuns(arrowPan, KeyInput::GetKeyModState(KMOD_ALT)));
	if (step == CI::PanStep{})
		return;
	HeldPan(step.right, step.forward, camHandler->GetActiveCamera()->GetFrameTime());
	Update();
}

// keys and edge, elmos per second: C-10 with panPx (view pixels a second), CAM-004 v3 R2, R3 with panPerDist; else view
// heights per second
float CKardashevCamera::KeyRate() const
{
	const bool* ms = camHandler->GetActiveCamera()->GetMovState();
	// Ctrl is the engine's slow modifier, Shift its fast one
	const bool fast = ms[(feel.ctrlFast > 0.0f)? CCamera::MOVE_STATE_SLW: CCamera::MOVE_STATE_FST];
	const float mult = fast? feel.keyFast * panFastScale: 1.0f;   // 19-010: the player scales the accelerated pan

	if (feel.panPx > 0.0f)
		return CI::PanRatePx(feel.panPx, curW, float(globalRendering->viewSizeX), panSpeed, mult);
	if (feel.panPerDist > 0.0f)
		return CI::PanRate(feel.panPerDist, curW, panSpeed, mult);

	return 2.0f * curDist * std::tan(fov * 0.5f * math::DEG_TO_RAD) * feel.keyPan * panSpeed * mult;
}

void CKardashevCamera::MouseMove(float3 move)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const bool* ms = camHandler->GetActiveCamera()->GetMovState();

	if (ms[CCamera::MOVE_STATE_RTT] && feel.freeRotate) {
		// modifier+drag: across turns (a screen width is ROT_DRAG turns), up and down tilts (up: steeper)
		Turn(move.x / std::max(1.0f, float(globalRendering->viewSizeX)) * math::TWOPI * kcam::ROT_DRAG * rotSpeed,
			-move.y / std::max(1.0f, float(globalRendering->viewSizeY)) * kcam::TILT_DRAG);
		Update();
		return;
	}

	// z is the engine's InvertMouse sign
	const float sign = move.z * (invertPan? -1.0f: 1.0f);

	if (feel.dragGrab > 0.0f) {
		const auto step = CI::GrabDrag(move.x, move.y, curW, float(globalRendering->viewSizeX), sign);
		Pan(step.right, step.forward);
		Update();
		return;
	}

	// a drag moves the same share of the view at any height
	const float epp = 2.0f * curDist * std::tan(fov * 0.5f * math::DEG_TO_RAD) / std::max(1.0f, float(globalRendering->viewSizeY));
	const float s = sign * epp * feel.dragPan * panSpeed;
	Pan(move.x * s, -move.y * s);
	Update();
}

void CKardashevCamera::ScreenEdgeMove(float3 move)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!CI::PanRuns(edgePan, KeyInput::GetKeyModState(KMOD_ALT)))
		return;
	// only within the band at the window's edge, whatever EdgeMoveWidth says (KT1InputEdge turns the edge move off over the HUD)
	// C-10 with edgeStrict 1: not in a window (fullscreen and borderless scroll); 2 (REQ CAM-004 v4 R6): nor without
	// focus or while a button is held
	if (feel.edgeStrict > 0.0f) {
		const bool windowed = !globalRendering->fullScreen && !globalRendering->borderless;
		if (windowed)
			return;
		if (feel.edgeStrict > 1.0f && (SDL_GetKeyboardFocus() == nullptr || mouse->ButtonPressed()))
			return;
	}
	const int x = mouse->lastx, y = mouse->lasty;
	const int w = globalRendering->winSizeX, h = globalRendering->viewSizeY;
	const int band = static_cast<int>(edgeBand);
	const float dx = (x < band)? -1.0f: ((x >= w - band)? 1.0f: 0.0f);
	const float dy = (y < band)?  1.0f: ((y >= h - band)? -1.0f: 0.0f);

	if (dx == 0.0f && dy == 0.0f)
		return;

	const float rate = KeyRate() * edgeSpeed * globalRendering->lastFrameTime * 0.001f;   // 19-010: edge speed option
	HeldPan(dx * rate, dy * rate, globalRendering->lastFrameTime);
	Update();
}

void CKardashevCamera::MouseWheelMove(float move)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const bool* ms = camHandler->GetActiveCamera()->GetMovState();

	if (ms[CCamera::MOVE_STATE_UP] || ms[CCamera::MOVE_STATE_DWN]) {
		// the zoom keys (moveup / movedown): move is 0.2 per millisecond of hold, positive out
		const float secs = std::abs(move) / 0.2f * 0.001f;
		Notches(std::copysign(kcam::KEY_ZOOM * secs * (ms[CCamera::MOVE_STATE_FST]? kcam::KEY_ZOOM_FAST: 1.0f), move), false);
		Update();
		return;
	}

	// the wheel: ScrollWheelSpeed per notch, negative in (precise scrolling gives shares of a notch)
	const float n = move / scrollWheelSpeed * wheelSens;

	if (ms[CCamera::MOVE_STATE_TLT] && feel.freeRotate) {
		Tilt(n * kcam::TILT_STEP);
		Update();
		return;
	}

	Notches(n, true);
	Update();
}

// the reset key: north up and the zoom's own angle, gliding
void CKardashevCamera::ResetView()
{
	rotY = 0.0f;
	rotated = reverting = false;
	Update();
	camHandler->CameraTransition(kcam::POP_GLIDE * glideScale);
}

// C-9: the whole playable area at once: north up, the far angle, its middle, the furthest zoom
void CKardashevCamera::Wide()
{
	StopTrack(END_KEY);
	course.on = false;
	rotY = 0.0f;
	rotated = reverting = false;
	diveOn = false;
	pos = float3((playRect.x + playRect.z) * 0.5f, 0.0f, (playRect.y + playRect.w) * 0.5f);
	curW = tgtW = lim.wMax;
}

// C-8: from far out (zoom over popSplit of the furthest) at once to a close view of the ground under the pointer, north up,
// starting at popElev and turning back to the curve's angle; from closer in, the whole map
void CKardashevCamera::ZoomPop(float scale)
{
	if (tgtW / std::max(1.0f, lim.wMax) > feel.popSplit) {
		float3 g;
		if (!PointerGround(g))
			return;
		StopTrack(END_PAN);
		course.on = false;
		pos = float3(g.x, 0.0f, g.z);
		curW = tgtW = std::clamp(feel.popWidth * kcam::ELMOS_A_UNIT * scale, lim.wMin, lim.wMax);
		rotY = 0.0f;
		rotated = reverting = (feel.popElev >= 0.0f);
		spinElev = (feel.popElev >= 0.0f)? feel.popElev: 0.0f;
	} else {
		Wide();
	}
	diveOn = false;
}

// C-9: a box (elmos) framed: its middle, the zoom its larger side takes with frameExpand round it
void CKardashevCamera::Frame(float x0, float z0, float x1, float z1, bool tight)
{
	const float e = tight? 0.0f: feel.frameExpand * kcam::ELMOS_A_UNIT;
	StopTrack(END_SCRIPT);
	course.on = false;
	diveOn = false;
	pos = float3((x0 + x1) * 0.5f, 0.0f, (z0 + z1) * 0.5f);
	curW = tgtW = std::clamp(std::max(std::abs(x1 - x0), std::abs(z1 - z0)) + 2.0f * e, lim.wMin, lim.wMax);
}

// the ground or water surface under the pointer (a unit there: the ground at its base, which the ground ray finds); false
// for the sky or a point off the map
bool CKardashevCamera::PointerGround(float3& g) const
{
	const float3 cam = GetPos();
	const float3 md = mouse->dir;
	const float t = CGround::LineGroundCol(cam, cam + md * 1e6f, false);
	if (t <= 0.0f)
		return false;
	g = cam + md * t;
	if (g.y < 0.0f && md.y < -1e-4f && cam.y > 0.0f)
		g = cam + md * (-cam.y / md.y);                      // water: the surface (water level 0)
	return g.x >= 0.0f && g.z >= 0.0f && g.x <= mapDims.mapx * SQUARE_SIZE && g.z <= mapDims.mapy * SQUARE_SIZE;
}


/******************************************************************************/
// tracking and the lock

// the selection in a fixed order (unit id), so the same selection always gives the same unit
std::vector<int> CKardashevCamera::SortedSelection() const
{
	std::vector<int> v(selectedUnitsHandler.selectedUnits.begin(), selectedUnitsHandler.selectedUnits.end());
	std::sort(v.begin(), v.end());
	return v;
}

// the first live unit of a set, or -1
int CKardashevCamera::FirstLive(const std::vector<int>& set) const
{
	for (const int id: set) {
		const CUnit* u = unitHandler.GetUnit(id);
		if (u != nullptr && !u->isDead)
			return id;
	}
	return -1;
}

// the drawn position of the followed unit (or its transport's); false while the viewer cannot see it
bool CKardashevCamera::TrackDrawPos(const CUnit* u, float3& p) const
{
	if (u == nullptr || !CanSee(u))
		return false;
	const CUnit* t = u->GetTransporter();
	if (t != nullptr && !CanSee(t)) return false;
	p = (t != nullptr)? t->GetDrawPos(globalRendering->timeOffset): u->GetDrawPos(globalRendering->timeOffset);
	return true;
}

// follow the first live unit of `set` (sorted); no glide: the focus is on it from the next frame
void CKardashevCamera::StartTrack(std::vector<int> set, int mode)
{
	std::sort(set.begin(), set.end());
	const int id = FirstLive(set);
	if (id < 0)
		return;

	trackSet = std::move(set);
	trackShot = {};
	trackShot.ChangeViewer(gu->myAllyTeam, gu->spectatingFullView);
	trackUnit = id;
	trackMode = mode;
	float3 p;
	trackLast = TrackDrawPos(unitHandler.GetUnit(id), p)? p: pos;
	diveOn = false;
}

void CKardashevCamera::StopTrack(int reason)
{
	trackShot = {};
	if (trackMode == TRACK_NONE)
		return;
	trackUnit = -1;
	trackMode = TRACK_NONE;
	trackSet.clear();
	lastEnd = reason;
}

// the track key: stops when the selection is empty or its first unit is the one followed; otherwise follows the
// selection (a new set switches the follow in one press)
void CKardashevCamera::ToggleTrack()
{
	std::vector<int> sel = SortedSelection();
	const int first = FirstLive(sel);
	if (trackMode != TRACK_NONE && (first < 0 || first == trackUnit)) {
		StopTrack(END_KEY);
		return;
	}
	if (first >= 0)
		StartTrack(std::move(sel), TRACK_FOLLOW);
}

// the focus for this frame while tracking; false (and tracking off, the focus left where it is) when it ends. A latched
// follow: leaving or clearing the selection, losing sight, cloak, a dive or fog do not end it (the focus stays on the last
// drawn position until the unit shows again); its death moves it to the next live unit of the set; it ends (died) when all
// are dead
bool CKardashevCamera::TrackFocus(float dt, float3& focus)
{
	const CUnit* u = unitHandler.GetUnit(trackUnit);
	if (u == nullptr || u->isDead) {
		const int next = FirstLive(trackSet);
		if (next < 0) {
			StopTrack(END_DIED);
			return false;
		}
		trackUnit = next;
		trackShot.id = -1;
		u = unitHandler.GetUnit(next);
	}

	float3 p;
	if (trackShot.ChangeViewer(gu->myAllyTeam, gu->spectatingFullView))
		trackLast = pos;
	const bool visible = TrackDrawPos(u, p);
	if (visible)
		trackLast = p;

	// recheck 02-004 (the original's Display.CameraFollowsProjectile + CameraFollowTimeout): a followed unit's shot whose weapon
	// carries kt1_cam_follow_s takes the view until it ends, then the view holds its last point for that many seconds
	if (trackShot.id >= 0) {
		const CProjectile* pr = projectileHandler.GetProjectileBySyncedID(trackShot.id);
		if (trackShot.Advance(pr != nullptr ? pr->GetSyncID() : 0, CanFollow(pr), dt))
			trackShotLast = pr->GetDrawPos(globalRendering->timeOffset);
	}
	if (trackShot.id < 0 && visible) {
		for (const CProjectile* pr: projectileHandler.GetActiveProjectiles(true)) {
			if (pr == nullptr || pr->GetOwnerID() != static_cast<uint32_t>(trackUnit) || !CanFollow(pr))
				continue;
			const WeaponDef* wd = static_cast<const CWeaponProjectile*>(pr)->GetWeaponDef();
			if (wd == nullptr)
				continue;
			const auto it = wd->customParams.find("kt1_cam_follow_s");
			if (it == wd->customParams.end())
				continue;
			const float t = static_cast<float>(std::atof(it->second.c_str()));
			if (!(t > 0.0f))
				continue;
			trackShot.Start(pr->id, pr->GetSyncID(), t);
			trackShotLast = pr->GetDrawPos(globalRendering->timeOffset);
			break;
		}
	}
	if (trackShot.id >= 0) {
		focus = float3(trackShotLast.x, 0.0f, trackShotLast.z);
		return true;
	}

	focus = float3(trackLast.x, 0.0f, trackLast.z);
	return true;
}


/******************************************************************************/
// placing the view

float3 CKardashevCamera::ClampFocus(float3 p, float w) const
{
	// C-7: the free camera's focus may leave the map
	if (feel.freeRotate)
		return p;

	// C-3 with zoomClamp set: on each axis the focus stays (zoom / max) x half the playable extent inside both borders,
	// the same at both ends; the middle at the furthest zoom
	if (feel.zoomClamp > 0.0f) {
		const float z = std::min(w, lim.wMax);
		p.x = CI::ZoomClamp(p.x, playRect.x, playRect.z, z, lim.wMax);
		p.z = CI::ZoomClamp(p.z, playRect.y, playRect.w, z, lim.wMax);
		return p;
	}

	// REQ CAM-004 v3 R7: with panInset set, the focus stays that share of the zoom width inside each border and is
	// the middle at the farthest zoom
	const float u = ShareOf(w);
	if (feel.panInset > 0.0f) {
		const float inset = w * ((Aspect() < 1.0f)? feel.panInsetPortrait: feel.panInset);
		const bool pinned = u >= kcam::PIN_U;
		p.x = CI::InsetClamp(p.x, playRect.x, playRect.z, inset, pinned);
		// R7: the z limits are that share (the portrait one is x only) less a fixed length at each end, north (low z)
		// and south; the north one may go past the border at close zoom, the south one stops at it
		const float zInset = w * feel.panInset;
		p.z = CI::InsetClamp(p.z, playRect.y, playRect.w, zInset - feel.panInsetNorthLess,
			std::max(0.0f, zInset - feel.panInsetSouthLess), pinned);
		return p;
	}

	// inside the playable area; over the top of the range (phased in from centreFrom) only as far from its middle as keeps
	// the view's ground footprint (north up, as seen from above) over the area, so the furthest view frames the whole area
	// round its middle and a mid-range view is not pulled off the point it shows
	const float cw = CentreWeight(u);
	const float vw = w * 0.5f, vh = vw / std::max(0.1f, Aspect());
	const float cx = (playRect.x + playRect.z) * 0.5f, hx = std::max(0.0f, (playRect.z - playRect.x) * 0.5f - vw * cw);
	const float cz = (playRect.y + playRect.w) * 0.5f, hz = std::max(0.0f, (playRect.w - playRect.y) * 0.5f - vh * cw);
	p.x = std::clamp(p.x, cx - hx, cx + hx);
	p.z = std::clamp(p.z, cz - hz, cz + hz);
	return p;
}

// elevation e raised as little as needed (CLEAR_STEP steps, at most ELEV_MAX) so that the camera and its line to the focus
// stay CLEARANCE above the ground and water, tapering to 0 at the focus. Off (clearance 0) on parity data (C-11)
float CKardashevCamera::ClearElev(const float3& f, float d, float e) const
{
	if (feel.clearance <= 0.0f)
		return e;
	const float3 h = Heading();
	const auto Ok = [&](float el) {
		const float ce = std::cos(el), se = std::sin(el);
		for (int i = 1; i <= kcam::CLEAR_SAMPLES; i++) {
			const float s = d * i / kcam::CLEAR_SAMPLES;
			const float3 q(f.x - s * ce * h.x, f.y + s * se, f.z - s * ce * h.z);
			if (q.y < CGround::GetHeightAboveWater(q.x, q.z, false) + feel.clearance * i / kcam::CLEAR_SAMPLES)
				return false;
		}
		return true;
	};
	while (e < kcam::ELEV_MAX && !Ok(e))
		e = std::min(kcam::ELEV_MAX, e + kcam::CLEAR_STEP);
	return e;
}

// owner bug 2026-12-19: the closest zoom (C-0, the original's 40-elmo width at 40 degrees) put the eye about 20 elmos up,
// inside a commander or a tall building. The eye stays EYE_FLOOR above the ground and above the top of every unit and
// feature under it that we can see: the view backs out along its own line, so the focus and the pitch are kept.
float CKardashevCamera::EyeAboveObjects(const float3& f, const float3& d, float dist) const
{
	constexpr float EYE_FLOOR = 8.0f;
	// bug 36: the ground is sampled round the eye out to EYE_FLOOR, so a slope or a cliff edge beside the eye lifts it too,
	// and units within EYE_FLOOR of it count (the near plane, 1% of the distance, lies well inside that)
	constexpr float REACH = EYE_FLOOR;   // DESIGN
	if (d.y >= -0.01f)
		return dist;
	const int ally = gu->myAllyTeam;
	for (int pass = 0; pass < 3; pass++) {
		const float3 eye = f - d * dist;
		float floor = CGround::GetHeightReal(eye.x, eye.z, false);
		for (int i = -1; i <= 1; i++)
			for (int j = -1; j <= 1; j++)
				floor = std::max(floor, CGround::GetHeightReal(eye.x + i * REACH, eye.z + j * REACH, false));
		QuadFieldQuery units;
		quadField.GetUnitsExact(units, eye, REACH, false);
		for (const CUnit* u: *units.units) {
			if (!gu->spectatingFullView && !teamHandler.Ally(ally, u->allyteam) && !(u->losStatus[ally] & LOS_INLOS))
				continue;
			floor = std::max(floor, u->pos.y + u->height);
		}
		QuadFieldQuery features;
		quadField.GetFeaturesExact(features, eye, REACH, false);
		for (const CFeature* o: *features.features) {
			if (o->IsInLosForAllyTeam(ally) || gu->spectatingFullView)
				floor = std::max(floor, o->pos.y + o->height);
		}
		floor += EYE_FLOOR;
		if (eye.y >= floor)
			break;
		dist += (floor - eye.y) / -d.y;
	}
	return dist;
}

void CKardashevCamera::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float now = spring_gettime().toSecsf();
	const float dt = (lastTick < 0.0f)? 0.0f: std::clamp(now - lastTick, 0.0f, 0.1f);
	lastTick = std::max(now, lastTick);   // Settle may have gone past now

	if (refitNeeded || std::abs(Aspect() - fitAspect) > 1e-3f)
		Refit(); // the zoom keeps its width

	Advance(dt);
}

// what the pictures since the last frame showed of its course is done: the next step starts there
void CKardashevCamera::Settle(float shownMs)
{
	settledMs = 0.0f;
	heldRight = heldFwd = 0.0f;
	if (!std::exchange(course.on, false) || shownMs <= 0.0f)
		return;

	const auto from = course.at[0], to = course.At(shownMs);
	pos.x += to.x - from.x;
	pos.z += to.z - from.z;
	curW *= to.width / from.width;
	rotY += KT1::Core::DrawHost::Turned(from.heading, to.heading);
	spinElev += to.elevation - from.elevation;
	settledMs = shownMs;
	lastTick += shownMs * 0.001f;
}

bool CKardashevCamera::Course(KT1::Core::DrawHost::CameraCourse& out)
{
	course.on = false;
	if (trackMode != TRACK_NONE || looking || (heldRight == 0.0f && heldFwd == 0.0f && curW == tgtW && !(rotated && reverting)))
		return false;

	// the same steps as the next frames would take, and then everything back
	const auto was = std::make_tuple(pos, dir, curW, tgtW, curDist, curMeasure, fov, rotX, rotY, spinElev, rotated, reverting, diveOn, SupComCamFar::maxNear);
	for (size_t i = 0; i < course.at.size(); i++) {
		if (i > 0) {
			constexpr float dt = KT1::Core::DrawHost::CameraCourse::STEP_MS * 0.001f;
			const float3 h = Heading();
			pos = ClampFocus(pos + (float3(-h.z, 0.0f, h.x) * heldRight + h * heldFwd) * dt, curW);
			Advance(dt);
		}
		const float3 eye = GetPos();
		course.at[i] = {{eye.x, eye.y, eye.z}, rotX, rotY, fov, pos.x, pos.z, curW, spinElev};
	}
	std::tie(pos, dir, curW, tgtW, curDist, curMeasure, fov, rotX, rotY, spinElev, rotated, reverting, diveOn, SupComCamFar::maxNear) = was;
	course.on = true;
	out = course;
	return true;
}

// the view dt seconds on
void CKardashevCamera::Advance(float dt)
{
	const float w0 = curW;

	// C-5: the zoom glides in log2 space, the rest times k plus a floor a second (wall time: it runs while paused too).
	// Without glideK and glideFloor, k and the floor follow from tau and snap (the same law: (r + snap) e^(-t / tau))
	if (curW != tgtW) {
		const float k = (feel.glideK > 0.0f)? feel.glideK: 1.0f / std::max(feel.tau, 1e-4f);
		const float f = (feel.glideFloor > 0.0f)? feel.glideFloor: feel.snap * k / std::log(2.0f);
		if (glideScale <= 0.0f || (feel.glideK <= 0.0f && feel.tau <= 0.0f)) {
			curW = tgtW;
		} else {
			curW = std::exp2(CI::GlideLog2(std::log2(curW), std::log2(tgtW), dt, k / glideScale, f / glideScale));
			if (std::abs(std::log2(curW / tgtW)) < 1e-6f)
				curW = tgtW;
		}
	}
	if (!rotated)
		curW = std::clamp(curW, lim.wMin, lim.wMax);   // C-7: a turned view may stay past the furthest zoom

	// C-7: the turn back to north and the curve's angle, a fixed rate on each, then set exactly
	if (rotated && reverting) {
		float h = rotY, e = spinElev;
		const bool done = (feel.revertRate <= 0.0f) || CI::RevertStep(h, e, ElevCurve(ShareOf(curW)), dt, feel.revertRate, feel.revertTol);
		rotY = h;
		spinElev = e;
		if (done) {
			rotY = 0.0f;
			rotated = reverting = false;
		}
	}

	float3 f = pos;

	if (trackMode != TRACK_NONE && TrackFocus(dt, f)) {
		// tracking: the unit at the centre, zoom and angle stay with the player
	} else if (curW < w0 && diveOn) {
		// C-6: zooming in, the focus is scaled toward the ground or water under the pointer by this frame's zoom ratio (the
		// pointer's ray from the view as it was, so the pivot follows the pointer as it moves). The point drifts a little
		// as the angle and fov change with the zoom, as the original's. Sky or off the map: around the focus
		float3 g;
		if (PointerGround(g)) {
			const float s = curW / w0;
			f.x = g.x + (f.x - g.x) * s;
			f.z = g.z + (f.z - g.z) * s;
		}
	} else if (curW > w0) {
		// out: back from the focus; with centreFrom < 1, over the top of the range the focus slides to the middle
		const float3 c((playRect.x + playRect.z) * 0.5f, 0.0f, (playRect.y + playRect.w) * 0.5f);
		const float c0 = CentreWeight(ShareOf(w0)), c1 = CentreWeight(ShareOf(curW));
		if (c1 > c0) {
			const float r = (c0 < 1.0f)? (1.0f - c1) / (1.0f - c0): 0.0f;
			f = float3(c.x + (f.x - c.x) * r, 0.0f, c.z + (f.z - c.z) * r);
		}
	}

	if (curW == tgtW)
		diveOn = false;

	f = ClampFocus(f, curW);
	f.y = FocusHeight(f.x, f.z);
	pos = f;

	// C-1, C-4: the eye distance from the width and the horizontal fov; the engine draws with the vertical one
	const float hfov = FovCurve(ShareOf(curW));
	const CI::CameraZoom view{curW, hfov, Aspect()};
	curDist = view.Eye();
	curMeasure = view.Measure();   // unchanged when the eye is lifted below, over the ground and objects
	fov = CI::VFovOf(hfov, Aspect());
	rotX = math::HALFPI + ClearElev(pos, curDist, Elev());
	dir = CCamera::GetFwdFromRot(GetRot());
	curDist = EyeAboveObjects(pos, dir, curDist);
	SupComCamFar::maxNear = std::max(curDist * 0.01f, 0.01f);   // PARITY: faf-re CameraImpl.cpp UpdateCoords (bug 36)

	iconsHidden = feel.freeRotate || looking;
}

float3 CKardashevCamera::GetPos() const
{
	return pos - dir * curDist;
}

void CKardashevCamera::SetPos(const float3& newPos)
{
	// a move from outside (minimap, SetCameraTarget, the engine): ends tracking and any zoom anchor
	if (std::abs(newPos.x - pos.x) + std::abs(newPos.z - pos.z) > kcam::PAN_TOL)
		StopTrack(END_SCRIPT);
	diveOn = false;
	course.on = false;
	pos = ClampFocus(newPos, curW);
	Update();
}

void CKardashevCamera::SetRot(const float3& newRot)
{
	course.on = false;
	const bool pitched = std::abs(newRot.x - rotX) > 0.005f;
	Orient(newRot.y, pitched? newRot.x - math::HALFPI: -100.0f, -1);
	Update();
}

void CKardashevCamera::SetDir(const float3& newDir)
{
	SetRot(CCamera::GetRotFromDir(newDir));
}

void CKardashevCamera::SwitchTo(const CCameraController* oldCam, const bool showText)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (showText)
		LOG("Switching to Kardashev camera");

	if (oldCam->GetName() == "ov") {
		pos = oldCam->SwitchFrom();
		Update();
		return;
	}

	if (refitNeeded)
		Refit();

	float3 r = oldCam->GetRot();
	if (r.x <= math::HALFPI)
		r.x = math::HALFPI + Elev();

	const float3 d = CCamera::GetFwdFromRot(r);
	const float3 from = oldCam->SwitchFrom();
	const float dist = DistanceToGround(from, d, 0.0f);

	if (dist > 0.0f) {
		pos = from + d * dist;
		curW = tgtW = std::clamp(WidthOfDist(dist), lim.wMin, lim.wMax);
	}
	rotX = -1.0f; // the angle the old camera had counts as set
	SetRot(r);
}


/******************************************************************************/
// Lua: Spring.GetCameraState / SetCameraState

void CKardashevCamera::GetState(StateMap& sm) const
{
	CCameraController::GetState(sm); // fov, px py pz (the focus), dx dy dz
	sm["dist"] = curDist;
	sm["rx"] = rotX;
	sm["ry"] = rotY;
	sm["rz"] = 0.0f;
	sm["tiltHeld"] = rotated? 1.0f: 0.0f;
	// the zoom (C-1): the visible width at the focus, in map units
	sm["zoom"] = curW / kcam::ELMOS_A_UNIT;
	// read only
	sm["width"] = curW;
	sm["zoomTarget"] = tgtW / kcam::ELMOS_A_UNIT;
	sm["zoomMin"] = lim.wMin / kcam::ELMOS_A_UNIT;
	sm["zoomMax"] = lim.wMax / kcam::ELMOS_A_UNIT;
	sm["u"] = ShareOf(curW);
	sm["uTarget"] = ShareOf(tgtW);
	sm["dMin"] = EyeOf(lim.wMin);
	sm["dMax"] = EyeOf(lim.wMax);
	sm["rotated"] = rotated? 1.0f: 0.0f;
	sm["reverting"] = reverting? 1.0f: 0.0f;
	sm["spinAllowed"] = SpinAllowed()? 1.0f: 0.0f;
	sm["iconsHidden"] = (feel.freeRotate || looking)? 1.0f: 0.0f;
	sm["zoomLocked"] = zoomLock.on? 1.0f: 0.0f;   // CAM-002 R8: lock_zoom (set with "wheelLock")
	sm["trackUnit"] = trackUnit;
	sm["trackMode"] = trackMode;
	sm["trackEnd"] = lastEnd;
	sm["lockUnit"] = lockUnit;
}

// State keys (a bookmark or another camera state restores its view; the caller's transition time glides to it, 0 jumps):
//   px py pz, zoom (map units of width; preferred over dist when both agree), dist (eye distance), rx, ry, tiltHeld
//                                      the view; a focus moved further than PAN_TOL ends tracking (unless "track" is given);
//                                      rx, ry and tiltHeld set the view turned when off north or off the curve's angle
// Settings (never in GetState):
//   playX0 playZ0 playX1 playZ1        the playable rectangle (elmos; default the whole map)
//   minDist limitFactor limitMargin elevNear elevFar fovNear fovFar shape centreFrom stepOut tau snap glideK glideFloor
//   keyPan keyFast dragPan clearance   the feel values (Feel in the header; angles in degrees), the game's own numbers
//   panPerDist panPx ctrlFast dragGrab panInset panInsetPortrait panInsetNorthLess panInsetSouthLess zoomClamp edgeStrict
//                                      pan and the focus limit (CAM-004, parity plan 2 C-3, C-10; 0: off)
//   spinGate spinScale spinElevMin spinElevMax revertRate revertTol popWidth popSplit popElev frameExpand
//                                      rotation, the zoom pop and framing (C-7, C-8, C-9)
//   freeRotate                         1: the free camera (turns kept, the look key at any zoom, the focus off the map,
//                                      the rotate modifier with drag or keys turns and the tilt modifier with the wheel tilts)
//   glide                              1 normal, 0 every zoom instant (reduced motion)
// Commands (never in GetState):
//   restoreView (cancel any pending zoom when restoring a saved width)
//   zoomTo (eye distance, glides), zoomAt (map units of width, glides, zooming in follows the pointer: the zoom keys),
//   wheel (notches; < 0 in: follows the pointer), zoomKey (notches, never anchored), tilt (notches; < 0 toward the
//   horizon), spinX spinY (look-key mouse movement, pixels; only where the zoom allows), look (0: the look key let go),
//   turn (radians, as the rotate keys), rotate (the same), revert (turn back to north and the curve's angle),
//   reset (north and the curve's angle, gliding), wide (the whole map at once), pop (the zoom pop; its value scales the
//   close zoom), frameX0 frameZ0 frameX1 frameZ1 (frame a box, elmos), frameOutOnly (never zoom in),
//   frameTight (no frameExpand round the box),
//   panR panF (view heights right and forward, as a player's pan: ends tracking),
//   track (unit id: follow it; 0: stop; -1: toggle on the first selected unit), commander (unit id the lock arms on
//   when selected: arms now if it is selected; -1: none),
//   wheelLock (1: lock_zoom, wheel notches gated to 0 while zoom keys pass; 0: unlocked; read back as "zoomLocked")
bool CKardashevCamera::SetState(const StateMap& sm)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const auto Has = [&](const char* k) { return sm.find(k) != sm.cend(); };
	course.on = false;

	{
		bool refit = false;
		const auto SetF = [&](const char* k, float& v) { if (Has(k)) { v = sm[k]; refit = true; } };
		SetF("playX0", playRect.x); SetF("playZ0", playRect.y); SetF("playX1", playRect.z); SetF("playZ1", playRect.w);
		if (refit) {
			playRect.x = std::clamp(playRect.x, 0.0f, mapDims.mapx * SQUARE_SIZE * 1.0f);
			playRect.z = std::clamp(playRect.z, playRect.x + SQUARE_SIZE, mapDims.mapx * SQUARE_SIZE * 1.0f);
			playRect.y = std::clamp(playRect.y, 0.0f, mapDims.mapy * SQUARE_SIZE * 1.0f);
			playRect.w = std::clamp(playRect.w, playRect.y + SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE * 1.0f);
			Refit();
		}
		if (Has("glide"))
			glideScale = std::max(0.0f, sm["glide"]);

		// the feel values (CKardashevCamera::Feel; angles in degrees here)
		bool feelSet = false;
		const auto SetFeel = [&](const char* k, float& v, float lo, float hi, float scale) {
			if (Has(k)) { v = std::clamp(sm[k], lo, hi) * scale; feelSet = true; }
		};
		SetFeel("minDist", feel.minDist, 5.0f, 2000.0f, 1.0f);
		SetFeel("limitFactor", feel.limitFactor, 1.0f, 3.0f, 1.0f);
		SetFeel("limitMargin", feel.limitMargin, 0.0f, 100.0f, 1.0f);
		SetFeel("elevNear", feel.elevNear, 3.0f, 89.5f, math::DEG_TO_RAD);
		SetFeel("elevFar", feel.elevFar, 3.0f, 89.9f, math::DEG_TO_RAD);
		SetFeel("fovNear", feel.fovNear, 10.0f, 120.0f, 1.0f);
		SetFeel("fovFar", feel.fovFar, 10.0f, 120.0f, 1.0f);
		SetFeel("shape", feel.shape, 0.0f, 0.95f, 1.0f);
		SetFeel("centreFrom", feel.centreFrom, 0.0f, 1.0f, 1.0f);
		SetFeel("stepOut", feel.stepOut, 0.01f, 3.0f, 1.0f);
		SetFeel("tau", feel.tau, 0.0f, 2.0f, 1.0f);
		SetFeel("snap", feel.snap, 0.0001f, 0.5f, 1.0f);
		SetFeel("glideK", feel.glideK, 0.0f, 100.0f, 1.0f);
		SetFeel("glideFloor", feel.glideFloor, 0.0f, 20.0f, 1.0f);
		SetFeel("keyPan", feel.keyPan, 0.0f, 20.0f, 1.0f);
		SetFeel("keyFast", feel.keyFast, 1.0f, 20.0f, 1.0f);
		SetFeel("dragPan", feel.dragPan, 0.0f, 20.0f, 1.0f);
		SetFeel("clearance", feel.clearance, 0.0f, 200.0f, 1.0f);
		SetFeel("panPerDist", feel.panPerDist, 0.0f, 20.0f, 1.0f);
		SetFeel("panPx", feel.panPx, 0.0f, 50000.0f, 1.0f);
		SetFeel("ctrlFast", feel.ctrlFast, 0.0f, 1.0f, 1.0f);
		SetFeel("dragGrab", feel.dragGrab, 0.0f, 1.0f, 1.0f);
		SetFeel("panInset", feel.panInset, 0.0f, 1.0f, 1.0f);
		SetFeel("panInsetPortrait", feel.panInsetPortrait, 0.0f, 1.0f, 1.0f);
		SetFeel("panInsetNorthLess", feel.panInsetNorthLess, 0.0f, 1000.0f, 1.0f);
		SetFeel("panInsetSouthLess", feel.panInsetSouthLess, 0.0f, 1000.0f, 1.0f);
		SetFeel("zoomClamp", feel.zoomClamp, 0.0f, 1.0f, 1.0f);
		SetFeel("edgeStrict", feel.edgeStrict, 0.0f, 2.0f, 1.0f);
		SetFeel("spinGate", feel.spinGate, 0.0f, 100000.0f, 1.0f);
		SetFeel("spinScale", feel.spinScale, 1.0f, 3600.0f, 1.0f);
		SetFeel("spinElevMin", feel.spinElevMin, 0.0f, 89.9f, math::DEG_TO_RAD);
		SetFeel("spinElevMax", feel.spinElevMax, 0.0f, 89.9f, math::DEG_TO_RAD);
		SetFeel("revertRate", feel.revertRate, 0.0f, 100.0f, 1.0f);
		SetFeel("revertTol", feel.revertTol, 0.001f, 1.0f, 1.0f);
		SetFeel("popWidth", feel.popWidth, 0.1f, 10000.0f, 1.0f);
		SetFeel("popSplit", feel.popSplit, 0.0f, 1.0f, 1.0f);
		SetFeel("popElev", feel.popElev, -1.0f, 89.9f, math::DEG_TO_RAD);
		SetFeel("frameExpand", feel.frameExpand, 0.0f, 1000.0f, 1.0f);
		if (Has("freeRotate"))
			feel.freeRotate = sm["freeRotate"] != 0.0f;
		if (Has("wheelLock"))
			zoomLock.on = sm["wheelLock"] != 0.0f;   // CAM-002 R8: lock_zoom (read back as "zoomLocked")
		if (feelSet)
			Refit();             // the view keeps its width where the new limits allow
	}

	if (Has("px") || Has("pz")) {
		const float3 np(Has("px")? sm["px"]: pos.x, pos.y, Has("pz")? sm["pz"]: pos.z);
		if (std::abs(np.x - pos.x) + std::abs(np.z - pos.z) > kcam::PAN_TOL) {
			if (!Has("track"))
				StopTrack(END_SCRIPT);
			diveOn = false;
			pos = np;
		}
	}

	// the zoom: its width when given and in step with any eye distance given beside it (a state read back), else the
	// distance
	{
		float w = -1.0f;
		if (Has("zoom") && (!Has("dist") || std::abs(EyeOf(sm["zoom"] * kcam::ELMOS_A_UNIT) - sm["dist"]) <= std::max(1.0f, sm["dist"] * 0.01f)))
			w = sm["zoom"] * kcam::ELMOS_A_UNIT;
		else if (Has("dist") && std::abs(sm["dist"] - curDist) > curDist * 0.005f)
			w = WidthOfDist(sm["dist"]);
		if (w > 0.0f && (Has("restoreView") || std::abs(w - curW) > curW * 0.001f)) {
			curW = tgtW = CI::HoldZoom(w, lim.wMin, lim.wMax);
			diveOn = false;
		}
	}

	if (Has("tiltHeld") && !Has("rx") && !Has("ry")) {
		if (sm["tiltHeld"] > 0.0f)
			Turn(0.0f, 0.0f);
		else
			Revert();               // the old "release the pitch": the angle turns back (with the heading)
	} else if (Has("rx") || Has("ry")) {
		const bool pitched = Has("rx") && (Has("tiltHeld") || std::abs(sm["rx"] - rotX) > 0.005f);
		Orient(Has("ry")? sm["ry"]: rotY, pitched? sm["rx"] - math::HALFPI: -100.0f, Has("tiltHeld")? int(sm["tiltHeld"] > 0.0f): -1);
	}

	if (Has("zoomTo"))
		ZoomAt(WidthOfDist(sm["zoomTo"]), false);
	if (Has("zoomAt"))
		ZoomAt(sm["zoomAt"] * kcam::ELMOS_A_UNIT, true);
	if (Has("wheel"))
		Notches(sm["wheel"], true);
	if (Has("zoomKey"))
		Notches(sm["zoomKey"], false);
	if (Has("tilt"))
		Tilt(sm["tilt"] * kcam::TILT_STEP);
	if (Has("spinX") || Has("spinY")) {
		if (SpinAllowed()) {
			const float k = feel.spinScale * math::DEG_TO_RAD / std::max(1.0f, float(globalRendering->viewSizeX));
			looking = true;
			Turn((Has("spinX")? sm["spinX"]: 0.0f) * k, (Has("spinY")? sm["spinY"]: 0.0f) * k);
		} else if (looking) {
			// over the gate the look key lets go (and the view turns back, outside the free camera)
			looking = false;
			if (!feel.freeRotate)
				Revert();
		}
	}
	if (Has("look") && sm["look"] == 0.0f)
		looking = false;
	if (Has("turn"))
		Turn(sm["turn"], 0.0f);
	if (Has("rotate"))
		Turn(sm["rotate"], 0.0f);
	if (Has("revert"))
		Revert();
	if (Has("panR") || Has("panF")) {
		const float viewH = 2.0f * curDist * std::tan(fov * 0.5f * math::DEG_TO_RAD);
		Pan((Has("panR")? sm["panR"]: 0.0f) * viewH, (Has("panF")? sm["panF"]: 0.0f) * viewH);
	}
	if (Has("reset"))
		ResetView();
	if (Has("wide"))
		Wide();
	if (Has("pop"))
		ZoomPop((sm["pop"] > 0.0f)? sm["pop"]: 1.0f);
	if (Has("frameX0") && Has("frameZ0") && Has("frameX1") && Has("frameZ1")) {
		const float previousWidth = curW;
		Frame(sm["frameX0"], sm["frameZ0"], sm["frameX1"], sm["frameZ1"], Has("frameTight") && sm["frameTight"] > 0.0f);
		if (Has("frameOutOnly") && sm["frameOutOnly"] > 0.0f)
			curW = tgtW = std::max(previousWidth, curW);
	}

	if (Has("track")) {
		const int id = int(sm["track"]);
		if (id > 0) {
			StopTrack(END_KEY);
			StartTrack({ id }, TRACK_FOLLOW);
		} else if (id == 0) {
			StopTrack(END_KEY);
		} else {
			ToggleTrack();
		}
	}

	if (Has("commander")) {
		lockUnit = int(sm["commander"]);
		if (lockUnit >= 0 && IsSelected(lockUnit) && !(trackMode == TRACK_LOCK && trackUnit == lockUnit)) {
			StopTrack(END_KEY);
			StartTrack({ lockUnit }, TRACK_LOCK);
		}
	}

	return true;
}
