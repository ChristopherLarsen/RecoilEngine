/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the unit pictures of the player's race made ready while the match loads. One takes 2 to 3 ms to unpack and light
// (Core/HudKit/UnitPicture.h), which the first look at a build menu paid ten at a time.

#ifndef KT1_HOST_UNIT_PICTURES_H
#define KT1_HOST_UNIT_PICTURES_H

#include <string>

namespace KT1::UnitPictures {

struct Ready { unsigned texture = 0; int width = 0, height = 0; };   // texture 0: none

void Prepare();                          // everything the local player's first unit can lead to; once a match, needs GL
Ready Make(const std::string& file);     // unpacked, lit and on the card
Ready Take(const std::string& source);   // the prepared one, which is the caller's from now on
void Drop();                             // those nobody took

} // namespace KT1::UnitPictures

#endif
