/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: what the pictures leave out now to stay above 30 a second (Core/AutoCut). Written by FxGuard once a picture on the main
// thread, before anything is drawn; the same for the whole picture. Drawing only: nothing synced may read it.

#ifndef KT1_HOST_PICTURE_CUTS_H
#define KT1_HOST_PICTURE_CUTS_H

#include "Game/KT1/Core/AutoCut/Cuts.h"

namespace KT1::PictureCuts {
	using Core::AutoCut::Cuts;
	inline Cuts now;
	inline const Cuts& Now() { return now; }
}

#endif
