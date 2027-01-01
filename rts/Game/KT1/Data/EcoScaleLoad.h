/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data: reads data/kt1/ecoscale.json of the game's data set into Core/Common/EcoScale.h. Called before the definitions
// load and again when the rules load; the same file gives the same values.
#pragma once

namespace KT1::Data {
void LoadEcoScale();
}
