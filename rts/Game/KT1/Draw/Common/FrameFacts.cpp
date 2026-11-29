/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: filling FrameFacts (see FrameFacts.h). Units only through DrawView.

#include "FrameFacts.h"

#include "Game/Camera.h"
#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/MiniMap.h"
#include "Game/UI/MouseHandler.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/SupComZoomLevel.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace {
constexpr int CHECK_LOG_FRAMES = 300;   // DESIGN: kt1_facts_check logs its totals this often
constexpr uint8_t ALL_PLANES = 0x3F, SIDE_PLANES = 0x0F;   // DESIGN: CCamera's masks (all; a shadow camera: no near, far)
} // namespace

void FrameFacts::Reset() {
	if (checking && checked > 0)
		LOG("[KT1] FrameFacts check: %i compared, %i differences, %i late reads (total)", checked, differing, late);
	demand.Reset();
	units = nullptr;
	checkBits.Init(0);
	checking = false;
	checked = differing = late = 0;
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
	forced = false;
}

void FrameFacts::Refresh(uint32_t drawFrame, const DrawView& view) {
	if (valid && frame == drawFrame) return;
	const int capacity = view.UnitCapacity();
	if (visibleBits.Capacity() != capacity) {   // the first frame of a game
		selection.Init(capacity);
		visibleBits.Init(capacity);
		visible.reserve(capacity);
		const auto& options = CGameSetup::GetModOptions();
		const auto it = options.find("kt1_facts_check");
		checking = it != options.end() && it->second == "1";
		if (checking) checkBits.Init(capacity);
	}
	frame = drawFrame;
	valid = true;

	ReadCamera();
	ReadZoom();
	step = view.Step();
	stepFraction = globalRendering->timeOffset;
	ReadPointer(view);
	selection.Update(selectedUnitsHandler.selectedUnits);

	ViewPlanes now;
	const CCamera* active = CCamera::GetActive();
	for (size_t i = 0; i < now.planes.size(); ++i) now.planes[i] = active->GetFrustumPlane(i);
	now.tested = active->GetCamType() == CCamera::CAMTYPE_SHADOW ? SIDE_PLANES : ALL_PLANES;
	units = &view;
	const bool eager = demand.NewFrame(now);
	if (checking) ReadVisible(now, checkBits);   // check: the walk at the fill; the set is left for its first reader
	else if (eager) demand.Build([this](const ViewPlanes& from) { BuildVisible(from); });
}

void FrameFacts::NeedVisible() const {
	if (units == nullptr) return;
	const bool first = !demand.Ready();
	demand.Read([this](const ViewPlanes& from) { BuildVisible(from); });
	if (checking && first) Compare();
}

void FrameFacts::BuildVisible(const ViewPlanes& from) const {
	ReadVisible(from, visibleBits);
	visible.clear();
	visibleBits.AppendTo(visible);
}

// a read after its frame has ended is counted apart: the units have moved on since the walk at the fill
void FrameFacts::Compare() const {
	if (globalRendering->drawFrame != frame) { ++late; return; }
	if (!(visibleBits == checkBits)) {
		if (differing == 0)
			LOG_L(L_WARNING, "[KT1] FrameFacts check: drawn frame %u differs: %i units, %i at the fill", frame,
			      visibleBits.Count(), checkBits.Count());
		++differing;
	}
	if (++checked % CHECK_LOG_FRAMES == 0)
		LOG("[KT1] FrameFacts check: %i compared, %i differences, %i late reads", checked, differing, late);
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

void FrameFacts::ReadVisible(const ViewPlanes& from, IdBits& into) const {   // KT1 hot
	CCamera::Frustum frustum;
	for (size_t i = 0; i < from.planes.size(); ++i) frustum.planes[i] = from.planes[i];
	into.Clear();
	UnitView u;
	for (const int id : units->UnitIds()) {
		if (!units->Unit(id, u) || u.hidden || !u.inLos) continue;
		if (frustum.IntersectSphere(u.drawMidPos, u.drawRadius, from.tested)) into.Set(id);
	}
}

} // namespace KT1
