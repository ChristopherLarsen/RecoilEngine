/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01: own the shared HUD document through the RmlUi loader and the draw host shutdown hook.

#include "HudDocument.h"
#include "HudStatusPanel.h"

#include "Game/KT1/Host/HudMatchReads.h"
#include "Rml/Backends/RmlUi_Backend.h"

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
