/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01: own the shared HUD document through the RmlUi loader and the draw host shutdown hook.

#include "HudDocument.h"
#include "HudStatusPanel.h"

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/Game.h"
#include "Game/UI/MiniMap.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"

#include <SDL_mouse.h>

namespace KT1 {
namespace {

constexpr const char* HUD = "hud";
constexpr const char* OWNER = "data-kt1-hud-document";

Rml::ObserverPtr<Rml::Element> document;
Core::HudHost::Look look = Core::HudHost::Look::Glass;
Core::HudPlaces::MapFace mapFace;

bool Open(Rml::Context& context, Core::HudHost::Look wanted, lua_State* L, int widgetIndex) {
	// Register with the Lua binding lifecycle as the Lua panels attach listeners to this document.
	auto* opened = RmlGui::LoadLuaTrackedDocument(context, Core::HudHost::DocumentPath(wanted), L, widgetIndex);
	if (opened == nullptr) return false;
	if (opened->GetId() != HUD || opened->GetElementById("status") == nullptr) {
		opened->Close();
		return false;
	}
	document = opened->GetObserverPtr();
	opened->SetAttribute(OWNER, true);
	opened->Show();
	return true;
}

} // namespace

bool OpenHudDocument(lua_State* L, int widgetIndex, Core::HudHost::Look wanted) {
	auto* context = RmlGui::GetContext(HUD);
	if (context == nullptr) return false;
	if (auto* existing = context->GetDocument(HUD)) return existing == document.get();
	const auto opened = Core::HudHost::OpenLook(wanted, [&](Core::HudHost::Look one) { return Open(*context, one, L, widgetIndex); });
	if (!opened) return false;
	look = *opened;
	return true;
}

Core::HudHost::Look HudLook() { return look; }
bool Bulkhead() { return look == Core::HudHost::Look::Bulkhead; }

Rml::ElementDocument* OwnedHudDocument() {
	auto* context = RmlGui::GetContext(HUD);
	auto* opened = context == nullptr ? nullptr : context->GetDocument(HUD);
	return opened == document.get() ? opened : nullptr;
}

const Core::HudPlaces::MapFace& HudMapFace() { return mapFace; }
// Only a new left/right press after Rml first refusal, before the HUD polls
// buttons or a game widget, drawing mode or the native map receives it.
bool PressMapTrim(int x, int y, int button, bool busy, bool& consumed) {
	if (!Bulkhead() || busy || (button != SDL_BUTTON_LEFT && button != SDL_BUTTON_RIGHT)) return false;
	if (game == nullptr || game->hideInterface || globalRendering->dualScreenMode) return false;
	if (minimap == nullptr || !minimap->RendersCachedMap() || minimap->GetMinimized() || minimap->GetSlaveMode()) return false;
	// Single-screen mapBox has xmin = pos.x and ymax = viewSizeY - 1 - pos.y.
	const int up = globalRendering->viewSizeY - 1 - y - minimap->GetPosY();
	if (!mapFace.Trimmed(x - minimap->GetPosX(), up, minimap->GetSizeX(), minimap->GetSizeY())) return false;
	auto* hud = OwnedHudDocument();
	if (hud == nullptr || hud->IsClassSet("edit")) return false;
	auto* frame = hud->GetElementById("pan-map");
	if (frame == nullptr || !frame->IsVisible(true)) return false;
	consumed = true;
	return true;
}

// Rml saw the down. Finish only its matching pair, even outside the map
// or after a look change. An opposite-button capture still owns its release.
bool ReleaseMapTrim(int x, int y, int button, bool& consumed) {
	if (!consumed) return false;
	consumed = false;
	RmlGui::ProcessMouseRelease(x, y, button);
	return true;
}

void SetHudMapFace(const Core::HudPlaces::MapFace& face) { mapFace = face; }

bool HudHidesMinimapButton() { return document.get() != nullptr || HudMatch::ModOption("frontend") == "1"; }

bool CloseHudDocument() {
	auto* opened = OwnedHudDocument();
	document.reset();
	look = Core::HudHost::Look::Glass;
	mapFace = {};
	if (opened == nullptr) return false;

	ClearHudStatus();
	opened->Close();
	return true;
}

} // namespace KT1
