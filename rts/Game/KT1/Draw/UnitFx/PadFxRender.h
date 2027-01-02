/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: draws the teleport pad's rifts (PadFx.h): two draw calls for all ends together.

#ifndef KT1_UNIT_FX_PAD_RENDER_H
#define KT1_UNIT_FX_PAD_RENDER_H

#include <memory>
#include <vector>

#include "Game/KT1/Draw/UnitFx/PadFx.h"

namespace KT1 {
class FrameFacts;
namespace FxDraw { struct FxGl; }
}

namespace KT1::UnitFx {

class PadRenderer {
public:
	PadRenderer();
	~PadRenderer();
	void Draw(const std::vector<PadInstance>& ends, const PadLook& look, const FrameFacts& facts, int capacity);   // makes its GL objects at the first end to draw
	void Kill();

private:
	std::unique_ptr<KT1::FxDraw::FxGl> cage, pieces;
	bool failed = false;
};

} // namespace KT1::UnitFx

#endif
