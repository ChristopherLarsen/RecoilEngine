/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01: bind native status data into the shared HUD document without taking over its Lua panels.

#include "HudStatusPanel.h"

#include "Game/Camera/CameraController.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Core/HudHost/Status.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/UI/GuiHandler.h"
#include "Rml/Backends/RmlUi_Backend.h"
// KT1 lint: allow draw-sim-include plain command metadata from unsynced GuiHandler; there is no live simulation read
#include "Sim/Units/CommandAI/CommandDescription.h"

#include <string_view>
#include <utility>

namespace KT1 {
namespace {

constexpr const char* MODEL = "kt1_hud_status";
constexpr const char* OWNED = "data-kt1-hud-status";
// The same adjacent spans and CSS as hud_status.lua. Interpolation creates text, so order names are never parsed as markup.
constexpr const char* MARKUP =
	R"(<span class="st-part" data-model="kt1_hud_status" data-if="order != ''">{{ order }}</span>)"
	R"(<span class="st-part" data-model="kt1_hud_status" data-if="free_camera != ''">{{ free_camera }}</span>)"
	R"(<span class="st-part" data-model="kt1_hud_status" data-if="build_keys != ''">{{ build_keys }}</span>)";

Core::HudHost::StatusParts parts;

Rml::Element* Panel(Rml::Context& context) {
	Rml::ElementDocument* doc = context.GetDocument("hud");
	return doc == nullptr ? nullptr : doc->GetElementById("status");
}

Rml::DataModelHandle Attach(Rml::Context& context, Rml::Element& panel) {
	if (panel.HasAttribute(OWNED)) return context.GetDataModel(MODEL).GetModelHandle();
	// A closed document may leave its model behind in the shared context.
	context.RemoveDataModel(MODEL);
	auto model = context.CreateDataModel(MODEL);
	if (!model) return {};
	if (!model.Bind("order", &parts.order) || !model.Bind("free_camera", &parts.freeCamera) ||
	    !model.Bind("build_keys", &parts.buildKeys)) {
		context.RemoveDataModel(MODEL);
		return {};
	}

	const auto previous = panel.GetInnerRML();
	panel.SetInnerRML(MARKUP);
	if (panel.GetNumChildren() != 3) {   // DESIGN (UI-519): one span for each of the three status parts
		panel.SetInnerRML(previous);
		context.RemoveDataModel(MODEL);
		return {};
	}
	panel.SetAttribute(OWNED, true);
	auto handle = model.GetModelHandle();
	handle.DirtyAllVariables();
	return handle;
}

Core::HudHost::StatusParts ReadStatus(bool hidden, bool buildPreview) {
	if (hidden) return {};
	int command = 0;
	std::string_view commandName;
	if (guihandler != nullptr && guihandler->inCommand >= 0 && guihandler->inCommand < int(guihandler->commands.size())) {
		const auto& description = guihandler->commands[guihandler->inCommand];
		command = description.id;
		commandName = description.name;
	}
	const std::string mode = camHandler == nullptr ? std::string() : camHandler->GetCurrentController().GetName();
	return Core::HudHost::Status(hidden, command, commandName, mode, buildPreview);
}

} // namespace

std::optional<std::string> UpdateHudStatus(bool hidden, bool buildPreview) {
	const Rule* rule = Registry::Get().Find("HudHost");
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return std::nullopt;
	auto* context = RmlGui::GetContext("hud");
	auto* panel = context == nullptr ? nullptr : Panel(*context);
	if (panel == nullptr) return std::nullopt;

	auto model = Attach(*context, *panel);
	if (!model) return std::nullopt;
	auto next = ReadStatus(hidden, buildPreview);
	if (parts != next) {
		parts = std::move(next);
		model.DirtyAllVariables();
	}
	return parts.Line();
}

void ClearHudStatus() {
	auto* context = RmlGui::GetContext("hud");
	if (context != nullptr) {
		if (auto* panel = Panel(*context); panel != nullptr && panel->HasAttribute(OWNED)) {
			panel->SetInnerRML("");
			panel->RemoveAttribute(OWNED);
		}
		context->RemoveDataModel(MODEL);
	}
	parts = {};
}

} // namespace KT1
