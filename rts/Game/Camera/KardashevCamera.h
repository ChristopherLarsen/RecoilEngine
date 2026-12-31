/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// supcom: our own camera controller (Kardashev Type One), beside the stock CSpringController. Chosen with springsetting
// KardashevCamera (default 1); 0 starts the stock spring camera exactly as in Recoil. Display only: it reads units and
// the selection but changes nothing in the simulation.

#ifndef _KARDASHEV_CAMERA_H
#define _KARDASHEV_CAMERA_H

#include "CameraController.h"
#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Core/DrawHost/CameraCourse.h"
#include "System/float4.h"
#include "System/MathConstants.h"

#include <vector>

class CUnit;

class CKardashevCamera : public CCameraController
{
public:
	CKardashevCamera();
	~CKardashevCamera();

	const std::string GetName() const override { return "kardashev"; }

	void KeyMove(float3 move) override;
	void MouseMove(float3 move) override;
	void ScreenEdgeMove(float3 move) override;
	void MouseWheelMove(float move) override;
	void MouseWheelMove(float move, const float3& newDir) override { MouseWheelMove(move); }

	void Update() override;
	void Settle(float shownMs) override;
	bool Course(KT1::Core::DrawHost::CameraCourse& course) override;
	float3 GetPos() const override;
	float3 GetRot() const override { return {rotX, rotY, 0.0f}; }
	void SetPos(const float3& newPos) override;
	void SetRot(const float3& newRot) override;
	void SetDir(const float3& newDir) override;
	bool DisableTrackingByKey() override { return false; }
	void SetTrackingInfo(const float3& pos, float radius) override {}

	float3 SwitchFrom() const override { return GetPos(); }
	void SwitchTo(const CCameraController* oldCam, const bool showText) override;

	void GetState(StateMap& sm) const override;
	bool SetState(const StateMap& sm) override;

	void ConfigNotify(const std::string& key, const std::string& value);
	void ConfigUpdate();

	// the engine's track action (CUnitTracker) while this controller is active: follow the first selected unit, or stop
	void ToggleTrack();

	// parity plan 2 C-7 / icons I-12: true while the player turns the view with the look key (where the zoom allows it)
	// or the free camera is on; strategic icons hide then. Set by the active controller each frame; false while another
	// controller runs
	static bool IconsHidden() { return iconsHidden; }

	enum TrackMode { TRACK_NONE = 0, TRACK_FOLLOW = 1, TRACK_LOCK = 2 };

private:
	// the zoom is the visible ground width at the focus (parity plan 2 C-1), in elmos here, in map units (8 elmos) at the
	// Lua state's "zoom" keys; the eye distance follows from it and the horizontal fov
	struct Limits { float wMin = 40.0f; float wMax = 5000.0f; };

	// the proportions and pacing the game tunes (Lua SetCameraState settings of the same names, angles in degrees there).
	// DESIGN (2026-10-30, camera feel pass 2): defaults are the game's values (code/LuaUI/config/camera.lua), so a
	// game that sends none gets the same camera
	struct Feel {
		float minDist    = 32.0f;                        // closest zoom: the visible width at the focus (elmos)
		float limitFactor = 1.2f;                        // furthest zoom: (playable side + limitMargin) x this, each axis
		float limitMargin = 4.0f;                        //   on its own, the height one through the aspect (map units; C-2)
		float elevNear   = 30.0f * math::DEG_TO_RAD;     // close: low and oblique, horizon in frame
		float elevFar    = 89.0f * math::DEG_TO_RAD;     // far: practically straight down, a flat plan
		float fovNear    = 64.0f;                        // horizontal fov close (degrees; C-4)
		float fovFar     = 60.0f;                        // horizontal fov far
		float shape      = 0.35f;                        // eases the curve's ends; slope there 1 - shape (never 0)
		float centreFrom = 0.45f;                        // above this u the framing box round the middle starts to shrink
		float stepOut    = 0.50f;                        // a notch out adds 50 % of the width; in removes 33 %
		float tau        = 0.22f;                        // glide time constant (s) when glideK is 0
		float snap       = 0.002f;                       // the glide's floor as a share of the width (log) when glideFloor is 0
		float glideK     = 0.0f;                         // > 0: C-5, the glide's rate per second of the rest (log2)
		float glideFloor = 0.0f;                         // > 0: C-5, its floor (octaves a second)
		float keyPan     = 2.0f;                         // keys and edge: view heights per second
		float keyFast    = 4.0f;                         // the fast modifier on the pan keys
		float dragPan    = 0.5f;                         // middle-drag: view pixels per pointer pixel
		float clearance  = 8.0f;                         // camera and its line to the focus stay this far above the ground; 0: off
		// CAM-004; 0 (a game that sends none) keeps the behaviour above
		float panPerDist = 0.0f;                         // > 0: keys and edge pan this many visible widths per second
		float panPx      = 0.0f;                         // > 0 (C-10, first): keys and edge pan this many view pixels a second
		float ctrlFast   = 0.0f;                         // 1: keyFast is on Ctrl and Shift does nothing
		float dragGrab   = 0.0f;                         // 1: middle-drag moves the visible width over the view width a pixel
		float panInset   = 0.0f;                         // > 0: the focus stays this share of the width inside the borders
		float panInsetPortrait = 0.0f;                   // panInset for x in a portrait view
		float panInsetNorthLess = 0.0f;                  // elmos off the z inset at the north (low z) border
		float panInsetSouthLess = 0.0f;                  // elmos off the z inset at the south border, never below 0
		float zoomClamp  = 0.0f;                         // 1 (C-3, first): the focus stays (zoom / max) x half the area inside
		float edgeStrict = 0.0f;                         // 1: no edge scroll in a window; 2: nor unfocused or with a button held
		// rotation (C-7)
		float spinGate   = 0.0f;                         // > 0: the look key turns only below this zoom (map units), or in free cam
		float spinScale  = 360.0f;                       // look: degrees per view width of mouse movement, both axes
		float spinElevMin = 3.0f * math::DEG_TO_RAD;     // look: elevation limits
		float spinElevMax = 88.0f * math::DEG_TO_RAD;
		float revertRate = 0.0f;                         // > 0: the turn back steps this fast (rad/s); 0: at once
		float revertTol  = 0.1f;                         // the turn back ends within this (rad)
		// zoom pop (C-8)
		float popWidth   = 10.0f;                        // the close view's zoom (map units), times the pop's scale
		float popSplit   = 0.5f;                         // above this zoom / max the pop goes close, else to the whole map
		float popElev    = -1.0f;                        // >= 0: the close view starts at this elevation, then turns back
		float frameExpand = 20.0f;                       // framing a box: map units added round it (C-9)
		bool freeRotate  = false;                        // the free camera (C-7): turns are kept, the look key turns at any zoom,
		                                                 // the focus may leave the map, and the rotate modifiers turn and tilt
	};

	float DistOf(float u) const;
	float UOf(float d) const;
	float WidthOfU(float u) const;
	float ShareOf(float w) const;
	float ElevCurve(float u) const;
	float FovCurve(float u) const;
	float EyeOf(float w) const;
	float WidthOfDist(float d) const;
	float Elev() const;
	float Aspect() const;
	float3 Heading() const;
	float CentreWeight(float u) const;

	void Refit();
	void Notches(float n, bool pointer);
	void ZoomAt(float w, bool anchor);
	void Tilt(float dElev);
	void Turn(float dHeading, float dElev);
	void Orient(float heading, float elev, int held);
	bool SpinAllowed() const;
	void Revert();
	void Pan(float dRight, float dFwd);
	void HeldPan(float dRight, float dFwd, float frameMs);
	void Advance(float dt);
	float KeyRate() const;
	void ResetView();
	void Wide();
	void ZoomPop(float scale);
	void Frame(float x0, float z0, float x1, float z1, bool tight = false);
	bool PointerGround(float3& g) const;

	void StartTrack(std::vector<int> set, int mode);
	std::vector<int> SortedSelection() const;
	int FirstLive(const std::vector<int>& set) const;
	bool TrackDrawPos(const CUnit* u, float3& p) const;
	void StopTrack(int reason);
	bool TrackFocus(float dt, float3& focus);

	float3 ClampFocus(float3 p, float w) const;
	float ClearElev(const float3& f, float d, float e) const;
	float EyeAboveObjects(const float3& f, const float3& d, float dist) const;

private:
	float rotX = 2.677f;          // pitch as the engine reads it (pi/2 + elevation below the horizon)
	float rotY = 0.0f;            // heading (0: north up)
	float curW = -1.0f;           // zoom: the visible width at the focus (elmos); < 0 until the first fit
	float tgtW = -1.0f;           // where the glide goes (notches accumulate here)
	float curDist = 1000.0f;      // the eye's distance from the focus (elmos)
	float curMeasure = 1000.0f;   // the width the zoom thresholds are compared with (elmos)
public:
	// the zoom measure the draw passes switch on (SupComZoomLevel, view settings): the visible width at the focus, in
	// elmos. PARITY: the original's (Core::Input::CameraZoom); the eye distance is 0.79 to 0.87 of it
	float GetSupComDist() const override { return curMeasure; }
	float GetSupComMaxDist() const override { return lim.wMax; }   // PARITY (icons I-2, GetMaxZoom): the switch clamp, the furthest zoom itself, no aspect
	bool SupComIconsHidden() const override { return IconsHidden(); }   // PARITY (icons I-12, camera C-7): look key or free camera
private:
	bool rotated = false;         // the view is turned or tilted off the zoom's own north and angle (C-7)
	bool reverting = false;       // it is turning back
	float spinElev = 0.0f;        // the elevation while rotated
	bool looking = false;         // the look key is held and the zoom allows turning (Lua "look")
	float glideScale = 1.0f;      // 0: every zoom is instant (reduced motion)
	KT1::Core::Input::ZoomLock zoomLock;   // CAM-002 R8: lock_zoom; wheel notches gated while on (Lua "wheelLock")

	Feel feel;
	Limits lim;
	float fitAspect = 0.0f;
	float4 playRect;              // x0, z0, x1, z1 in elmos
	bool refitNeeded = true;

	// wheel or key in: the focus is scaled toward the ground under the pointer while the glide runs (C-6)
	bool diveOn = false;

	// tracking and the lock
	int trackUnit = -1;
	int trackMode = TRACK_NONE;
	int lastEnd = 0;              // why the last track ended (state key "trackEnd")
	std::vector<int> trackSet;    // the followed set (unit ids, sorted); its first live unit is followed
	float3 trackLast;             // the followed unit's last drawn position (held while it cannot be seen)
	KT1::Core::Input::CameraShot trackShot;
	float3 trackShotLast;
	int lockUnit = -1;            // the unit the lock arms on while selected (the player's commander; set by Lua)
	bool lockWasSelected = false;

	float lastTick = -1.0f;

	KT1::Core::DrawHost::CameraCourse course;   // from the last frame (Course), until the next one settles it
	float settledMs = 0.0f;                     // how much of it was shown
	float heldRight = 0.0f, heldFwd = 0.0f;     // the pan held by keys and edge this frame, elmos a second

	// player options (springsettings)
	float wheelSens = 1.0f;
	float panSpeed = 1.0f;
	float rotSpeed = 1.0f;
	bool invertPan = false;
	bool edgePan = true;
	bool arrowPan = true;
	float panFastScale = 1.0f;    // KardashevCamPanFastScale
	float edgeSpeed = 1.0f;       // KardashevCamEdgeSpeed
	float edgeBand = 1.0f;        // KardashevCamEdgeBand (pixels)
	float scrollWheelSpeed = 25.0f;

	static inline bool iconsHidden = false;
};

#endif // _KARDASHEV_CAMERA_H
