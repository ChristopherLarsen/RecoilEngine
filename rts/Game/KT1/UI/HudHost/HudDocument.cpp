/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01: own the shared HUD document through the RmlUi loader and the draw host shutdown hook.

#include "HudDocument.h"
#include "HudHostBridge.h"
#include "HudStatusPanel.h"

#include "Game/KT1/KT1Registry.h"
#include "Rml/Backends/RmlUi_Backend.h"

namespace KT1 {
namespace {

constexpr const char* HUD = "hud";
constexpr const char* PATH = "LuaUI/hud/hud.rml";
constexpr const char* OWNER = "data-kt1-hud-document";

Rml::ObserverPtr<Rml::Element> document;

} // namespace

bool OpenHudDocument(lua_State* L, int widgetIndex) {
	const Rule* rule = Registry::Get().Find("HudHost");
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return false;
	auto* context = RmlGui::GetContext(HUD);
	if (context == nullptr) return false;
	if (auto* existing = context->GetDocument(HUD)) return existing == document.get();

	// Register with the Lua binding lifecycle as the Lua panels attach listeners to this document.
	auto* opened = RmlGui::LoadLuaTrackedDocument(*context, PATH, L, widgetIndex);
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

Rml::ElementDocument* OwnedHudDocument() {
	auto* context = RmlGui::GetContext(HUD);
	auto* opened = context == nullptr ? nullptr : context->GetDocument(HUD);
	return opened == document.get() ? opened : nullptr;
}

bool CloseHudDocument() {
	ResetHudPanelVisibility();
	auto* opened = OwnedHudDocument();
	document.reset();
	if (opened == nullptr) return false;

	ClearHudStatus();
	opened->Close();
	return true;
}

} // namespace KT1
