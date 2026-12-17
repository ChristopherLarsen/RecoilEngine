/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_HOST_WORLDDRAW_H
#define KT1_HOST_WORLDDRAW_H

#include <cstdint>

namespace KT1 {
class IdBits;
class DrawView;
struct UnitStatus;

namespace WorldDraw {
	void Start(const DrawView& view);
	void Shutdown();
	void StepComplete();
	void DrawReady();
	bool Bind(const DrawView& view, uint32_t draw);
	bool Read(const DrawView& view, int id, UnitStatus& out);
	bool Visible(const DrawView& view, uint32_t draw, IdBits& out, bool& compare);
	void Reject(const char* reason);
}
}
#endif
