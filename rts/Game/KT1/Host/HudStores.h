/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the economy panel's last figures for the alerts (hud_alerts.lua read WG.hudEconomy.State). Empty while that panel is off.

#ifndef KT1_HOST_HUD_STORES_H
#define KT1_HOST_HUD_STORES_H

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace KT1 {

struct HudStore { float current = 0.0f, capacity = 0.0f, spend = 0.0f, net = 0.0f; };
inline std::optional<std::array<HudStore, 2>> hudStores;   // Material, Power


// the clicked units that are not mine (HudSelect), which the selection everyone reads has after the engine's own
inline std::vector<int> hudInspected;
// the HUD's new alert rows since the sound manager's last step (it clears them)
struct HudAlertRow { std::string text, level; bool placed = false; float x = 0.0f, z = 0.0f; };
inline std::vector<HudAlertRow> hudAlertFeed;
// the last few of them, the newest first, for the clock's hover box
inline std::vector<std::string> hudNews;

} // namespace KT1

#endif
