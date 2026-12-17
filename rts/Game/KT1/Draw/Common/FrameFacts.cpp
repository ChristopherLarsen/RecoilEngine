/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: filling FrameFacts (see FrameFacts.h). Units only through DrawView.

#include "FrameFacts.h"
#include "Game/KT1/Host/WorldDraw.h"

#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/MiniMap.h"
#include "System/Input/KeyInput.h"
#include "Game/UI/MouseHandler.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/SupComZoomLevel.h"
#include "System/Log/ILog.h"
#include "System/Config/ConfigHandler.h"
#include "System/TimeProfiler.h"

#include <SDL_keycode.h>

CONFIG(int, KT1VisibilityCopy).defaultValue(0).headlessValue(0).minimumValue(0).maximumValue(2)
	.description("KT1 visible-unit scan: 0 live, 1 compare live and published bounds, 2 use published bounds. Serial producer.");

namespace KT1 {

void FrameFacts::Reset() {
	selection.Init(0);
	visibleBits.Init(0);
	reference.Init(0);
	exchange.Reset([](VisibilityFrame& f) { f.Init(0); });
	copyCapacity = 0;
	copyFailed = false;
	copyChecks = 0;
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

void FrameFacts::ReadLive(const DrawView& view, IdBits& bits) const {   // KT1 hot
	bits.Clear();
	UnitView u;
	for (const int id : view.UnitIds()) {
		if (!view.Unit(id, u) || u.hidden || !u.inLos) continue;
		if (CCamera::GetActive()->InView(u.drawMidPos, u.drawRadius)) bits.Set(id);
	}
}

// Still on the graphics thread: UnitView includes this draw's interpolated positions.
// Only the culling pass is isolated from live objects. Rebuild even on a repeated
// tick (camera, visibility and draw positions may differ between draws).
void FrameFacts::ReadVisible(const DrawView& view) {   // KT1 hot
	static const int mode = configHandler->GetInt("KT1VisibilityCopy");
	bool compare = false;
	if (WorldDraw::Visible(view, frame, visibleBits, compare)) {
		if (compare) {
			if (reference.Capacity() != visibleBits.Capacity()) reference.Init(visibleBits.Capacity());
			ReadLive(view, reference);
			if (!(visibleBits == reference)) {
				visibleBits.Swap(reference);
				WorldDraw::Reject("camera");
			}
		}
	} else if (mode == 0 || copyFailed) {
		ReadLive(view, visibleBits);
	} else {
		const int capacity = visibleBits.Capacity();
		if (copyCapacity != capacity) {
			exchange.Reset([capacity](VisibilityFrame& f) { f.Init(capacity); });
			if (mode == 1) reference.Init(capacity);
			copyCapacity = capacity;
		}
		{
			SCOPED_TIMER("KT1::VisibilityCapture");
			VisibilityFrame& next = exchange.Writing();
			next.Begin(frame, step);
			UnitView u;
			for (const int id: view.UnitIds()) {
				if (!view.Unit(id, u)) continue;
				const auto& p = u.drawMidPos;
				next.Add(id, u.hidden, u.inLos, p.x, p.y, p.z, u.drawRadius);
			}
			exchange.Publish();
		}
		bool current;
		{
			SCOPED_TIMER("KT1::VisibilityCull");
			const VisibilityFrame* copy = exchange.Acquire();
			const auto inView = [](const VisibilityFrame::Bounds& u) {
				return CCamera::GetActive()->InView(float3(u.x, u.y, u.z), u.radius);
			};
			current = copy != nullptr && copy->Cull(frame, step, inView, visibleBits);
		}
		if (mode == 1) {
			ReadLive(view, reference);
			if (!current || !(reference == visibleBits)) {
				visibleBits.Swap(reference);
				copyFailed = true;
			} else if (++copyChecks == 1 || (copyChecks % 1000) == 0) {
				LOG("[KT1VIS] matched=%u draw=%u step=%d visible=%d", copyChecks, frame, step, visibleBits.Count());
			}
		} else if (!current) {
			ReadLive(view, visibleBits);
			copyFailed = true;
		}
		if (copyFailed) {
			LOG_L(L_ERROR, "[KT1] visibility copy mismatch draw=%u step=%d, using live scan", frame, step);
		}
	}
	visible.clear();
	visibleBits.AppendTo(visible);
}

} // namespace KT1
