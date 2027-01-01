/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// Dialogs: one at a time. Closing one may first close only a page inside it (the explanation of an option), which is right for Esc.
// A dialog that opens over it needs all of it gone.
#ifndef KT1_CORE_HUDHOST_DIALOGS_H
#define KT1_CORE_HUDHOST_DIALOGS_H

namespace KT1::Core::HudHost {

// open: whether the old dialog still stands; close: what Esc does to it
template<class Open, class Close> void CloseWhole(const Open& open, const Close& close) {
	constexpr int LAYERS = 3;   // DESIGN: the dialog and what may lie over it; a dialog that refuses must not hang the game
	for (int i = 0; i < LAYERS && open(); ++i) close();
}

} // namespace KT1::Core::HudHost
#endif
