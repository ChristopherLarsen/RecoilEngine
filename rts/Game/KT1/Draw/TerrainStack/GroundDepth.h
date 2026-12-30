/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: the depth of the ground for ground marks and soft particles, drawn instead of copied (setting KT1DepthRedraw).
// Copying depth out of an anti-aliased window makes the graphics card unpack all of it first (about 2 ms at 5120x2880);
// drawing the same triangles again into the plain texture takes a tenth of that.

#ifndef KT1_GROUND_DEPTH_H
#define KT1_GROUND_DEPTH_H

namespace KT1::GroundDepth {

// right after the ground, before anything stands on it. False: not done, the caller copies as before
bool Draw();
void Kill();

} // namespace KT1::GroundDepth

#endif
