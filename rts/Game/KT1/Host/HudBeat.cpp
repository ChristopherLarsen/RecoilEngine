/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "HudBeat.h"
#include "HudKit.h"
#include "Game/KT1/Core/HudKit/Beat.h"

#include "Rendering/GlobalRendering.h"
#include "System/Config/ConfigHandler.h"

CONFIG(bool, KT1HudBeat).defaultValue(false).description("The interface's glows, resource figures and unit card change together, at most 10 times a second, so the kept HUD picture is drawn anew less often.");

namespace KT1::HudKit {

std::optional<int64_t> Beat() {
	static const bool on = configHandler->GetBool("KT1HudBeat");
	static Core::HudKit::BeatClock clock;
	if (!on) return std::nullopt;
	return clock.At(static_cast<int64_t>(globalRendering->drawFrame), Now());
}

}
