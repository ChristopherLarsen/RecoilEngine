/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_UI_HUDHOST_STATUS_PANEL_H
#define KT1_UI_HUDHOST_STATUS_PANEL_H

#include <optional>
#include <string>

namespace KT1 {

// Update the status model on the game HUD document. Empty text is a valid, hidden native panel.
std::optional<std::string> UpdateHudStatus(bool hidden, bool buildPreview);
void ClearHudStatus();

} // namespace KT1

#endif
