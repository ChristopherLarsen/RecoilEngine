/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: what each picture took: the whole, the match's steps, waits and the graphics card's work. For FxGuard's choice whether
// drawing or the simulation is the limit. Main thread. Nothing is timed on the card while nobody watches.

#ifndef KT1_HOST_PICTURE_CLOCK_H
#define KT1_HOST_PICTURE_CLOCK_H

#include "Game/KT1/Core/AutoCut/AutoCut.h"

namespace KT1::PictureClock {
	void Watch(bool on);             // off frees the card's queries
	void Step(float ms);             // Game.cpp SimFrame: a step's time
	void Idle(float ms);             // a frame cap's wait
	void CardBegin();                // Game.cpp Draw, first and last command to the card
	void CardEnd();
	Core::AutoCut::Picture Take();   // once a picture: the time since the last call
}

#endif
