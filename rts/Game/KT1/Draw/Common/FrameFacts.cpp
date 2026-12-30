/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: filling FrameFacts (see FrameFacts.h). Units only through DrawView.

#include "FrameFacts.h"

#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/MiniMap.h"
#include "Game/KT1/Host/ReadAhead.h"
#include "System/Input/KeyInput.h"
#include "Game/UI/MouseHandler.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/SupComZoomLevel.h"
#include "System/Log/ILog.h"

#include <SDL_keycode.h>

namespace KT1 {

void FrameFacts::Reset() {
	selection.Init(0);
	visibleBits.Init(0);
	visible.clear();
	pointer = PointerFacts{};
	camFacts = CameraFacts{};
	zoomLevel = ZOOM_UNKNOWN;
	zoomDist = -1.0f;
	stepFraction = 0.0f;
	step = 0;
	frame = 0;
	valid = false;
	walked = false;
	told = false;
	forced = false;
}

void FrameFacts::Refresh(uint32_t drawFrame, const DrawView& view, bool walkVisible) {
	if (valid && frame == drawFrame) return;
	const int capacity = view.UnitCapacity();
	if (visibleBits.Capacity() != capacity) {   // the first frame of a game
		selection.Init(capacity);
		visibleBits.Init(capacity);
		visible.reserve(capacity);
	}
	frame = drawFrame;
	valid = true;

	ReadAhead::NextPicture();
	ReadCamera();
	ReadZoom();
	step = view.Step();
	stepFraction = globalRendering->timeOffset;
	ReadPointer(view);
	pointer.alt = KeyInput::GetKeyModState(KMOD_ALT);
	pointer.ctrl = KeyInput::GetKeyModState(KMOD_CTRL);
	pointer.meta = KeyInput::GetKeyModState(KMOD_GUI);
	pointer.shift = KeyInput::GetKeyModState(KMOD_SHIFT);
	selection.Update(selectedUnitsHandler.selectedUnits);
	walked = walkVisible;
	if (walked) {
		ReadVisible(view);
	} else {
		visibleBits.Clear();
		visible.clear();
	}
}

void FrameFacts::WalkLate(const DrawView& view) {
	if (walked || !valid) return;
	walked = true;
	ReadVisible(view);
}

void FrameFacts::NeedWalked() const {
	if (walked || !valid || told) return;
	told = true;
	LOG_L(L_ERROR, "[KT1] FrameFacts: the units in view were read in drawn frame %u without them; a draw system that "
	               "reads them declares ReadsVisibleUnits()", frame);
}

void FrameFacts::ReadCamera() {
	camFacts.pos = CCamera::GetActive()->GetPos();
	camFacts.forward = CCamera::GetActive()->GetDir();
	camFacts.right = CCamera::GetActive()->GetRight();
	camFacts.up = CCamera::GetActive()->GetUp();
	camFacts.viewProj = CCamera::GetActive()->GetViewProjectionMatrix();
	camFacts.tanHalfHFov = CCamera::GetActive()->GetTanHalfFov() * CCamera::GetActive()->GetAspectRatio();   // the camera's fov is vertical
	camFacts.viewW = globalRendering->viewSizeX;
	camFacts.viewH = globalRendering->viewSizeY;
}

// The one place that knows the zoom level.
void FrameFacts::ReadZoom() {
	zoomLevel = SupComZoomLevel::Get();
	zoomDist = SupComZoomLevel::Dist();
}

void FrameFacts::ReadPointer(const DrawView& view) {
	pointer.x = forced ? forcedX : (mouse->lastx - globalRendering->viewPosX);
	pointer.y = forced ? forcedY : (globalRendering->viewSizeY - mouse->lasty - 1);
	const int wx = pointer.x + globalRendering->viewPosX;
	const int wy = globalRendering->viewSizeY - 1 - pointer.y;
	pointer.overMiniMap = minimap != nullptr && !minimap->GetMinimized() && minimap->IsInside(wx, wy);
	pointer.hit = view.Trace(pointer.x, pointer.y);
}

void FrameFacts::ReadVisible(const DrawView& view) {   // KT1 hot
	visibleBits.Clear();
	const std::vector<int>& ids = view.UnitIds();
	const CCamera* cam = CCamera::GetActive();
	const auto shows = [&view, cam](int id) {
		UnitView u;
		return view.Unit(id, u) && !u.hidden && u.inLos && cam->InView(u.drawMidPos, u.drawRadius);
	};
	if (ReadAhead::For(ids.size())) {
		inView.resize(ids.size());
		ReadAhead::Each(ids.size(), [&](size_t i) { inView[i] = shows(ids[i]) ? 1 : 0; });
		for (size_t i = 0; i < ids.size(); ++i) {
			if (inView[i] != 0) visibleBits.Set(ids[i]);
			if (ReadAhead::Checks() && shows(ids[i]) != (inView[i] != 0)) ReadAhead::Mismatch("units in view", i);
		}
	} else {
		for (const int id : ids)
			if (shows(id)) visibleBits.Set(id);
	}
	visible.clear();
	visibleBits.AppendTo(visible);
}

} // namespace KT1
