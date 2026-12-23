/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// When a client's own thread serves the line to the server in the game's place. No engine include.

#ifndef KT1_CORE_HUD_SESSION_LINE_KEEPER_H
#define KT1_CORE_HUD_SESSION_LINE_KEEPER_H

#include <cstdint>

namespace KT1::Core::HudSession {

constexpr int64_t GAME_HANGS_MS = 500;   // DESIGN: well under SILENT_S; above it the game has skipped several frames

constexpr bool KeepsLine(int64_t sinceGameMs) { return sinceGameMs >= GAME_HANGS_MS; }

} // namespace KT1::Core::HudSession

#endif
