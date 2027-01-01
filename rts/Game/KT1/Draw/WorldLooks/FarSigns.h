/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// The far view's shot signs and beam lines (Core/ShotFollower/FarShots.h): flat shapes without a texture, one instanced draw.
#pragma once

#include <memory>
#include <vector>

#include "Game/KT1/Core/ShotFollower/FarShots.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"

namespace KT1::Looks {

class FarSigns {
public:
	bool Init();   // false: they cannot be drawn; asked once
	void Kill();
	void Clear() { items.clear(); }
	// in viewport pixels, y upwards; dx, dy: any length
	void Add(Core::FarShots::Sign sign, float x, float y, float dx, float dy, float length, float width, const float (&rgb)[3], float alpha = 1.0f);
	void Draw(float viewW, float viewH);

private:
	struct Item { float place[4], shape[4], rgb[4]; };   // centre, direction; half length, half width, sign, none; colour
	std::unique_ptr<FxDraw::FxGl> gl;
	std::vector<Item> items;
	bool failed = false;
};

} // namespace KT1::Looks
