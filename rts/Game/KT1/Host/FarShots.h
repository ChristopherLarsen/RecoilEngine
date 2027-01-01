/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 host: whether this view shows shots as the far signs (Core/ShotFollower/FarShots.h). Presentation only: synced code
// never asks.
#pragma once

namespace KT1::FarShots {

void SetReady(bool ready);   // PrjDots: the signs can be drawn. While they cannot, every shot keeps its full look
float Width();               // the visible ground width, map units, as the unit icons take it (with the detail option)
bool On();
bool SnowMap();              // read once a map

} // namespace KT1::FarShots
