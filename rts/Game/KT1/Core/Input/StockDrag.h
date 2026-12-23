/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// RR-4: what a drag and the modifier keys mean to the engine's own order input (CGuiHandler) while our HUD is up. The engine
// turns a few pixels of travel into a circle, box or front order, and Ctrl or Alt into its group rules; the original gives the
// plain order at the press. PARITY: lua/ui/game/commandmode.lua:595-620 (only Attack has an area form; area reclaim is
// commented out). Attack's circle is ours (KT1InputQueue), and so are formation drags (KT1InputFormation). No engine include.

#pragma once

#include "Game/KT1/Core/Orders/OrderTypes.h"

namespace KT1::Core::Input {

// DESIGN: the engine's ids and option bits (static_assert in Game/UI/GuiHandler.cpp)
namespace StockOrder { constexpr int MOVE = 10, PATROL = 15, FIGHT = 16; constexpr unsigned char CTRL = 1 << 6, ALT = 1 << 7; }

// whether a drag gives, and draws, the engine's own shape: without our HUD always, with it only for our ferry route
constexpr bool KeepsStockDrag(bool hud, int order) { return !hud || order == Orders::CUSTOM_FERRY; }

// the options of an order given with the mouse: a ground order drops Ctrl and Alt (the engine's group rules)
constexpr unsigned char MouseOptions(bool hud, int order, unsigned char options) {
	const bool ground = order == StockOrder::MOVE || order == StockOrder::PATROL || order == StockOrder::FIGHT;
	return hud && ground ? static_cast<unsigned char>(options & ~(StockOrder::CTRL | StockOrder::ALT)) : options;
}

// RR-4b: an armed order goes out as the left button goes down, as the original's does (faf-re ui/UiRuntimeTypes.cpp:21649-21705);
// a site (it is dragged into a row) and our ferry route wait for the release. A move, patrol or attack-move of units is given
// before this, by the formation input (KT1InputFormation).
constexpr bool GivesAtPress(bool hud, bool leftButton, bool site, int order) {
	return hud && leftButton && !site && order > 0 && !KeepsStockDrag(hud, order);
}

} // namespace KT1::Core::Input
