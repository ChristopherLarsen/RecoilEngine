/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: what a saved game keeps of the book (LUA-FREE H06 pattern). No engine include.
//
// Saved between steps: the values and the two settings as the Lua last handed them in, the last hit on each unit, the held
// and the waiting wrecks with their serial, the marks (ours, noWreck, noOverkill), what each unit's death made, the posed
// wrecks, and the step of the last pass. A book saved inside its pass is refused at load.
// Not saved: the def facts, the other settings (rate and config), the due wheel (rebuilt from the waiting wrecks), and what
// a pass builds and clears. Load needs a book just Reset with the same def count.

#ifndef KT1_CORE_WRECKS_SAVE_H
#define KT1_CORE_WRECKS_SAVE_H

#include "Book.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Wrecks {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what WrecksSave or the rule's System writes changes

struct SaveAccess {
	static void Save(const Book& book, Registry::Writer& out);
	// maxUnits, maxFeatures: the id limits; frame: the loaded game's step (a step far from it is refused)
	static bool Load(Book& book, int maxUnits, int maxFeatures, int frame, Registry::Reader& in);
};

} // namespace KT1::Core::Wrecks

#endif
