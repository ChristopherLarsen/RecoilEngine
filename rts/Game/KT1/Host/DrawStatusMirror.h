/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Serial migration step. Only the draw host's view, inside native phases from
// Genesis onwards, uses this table. Independent UI queries keep live semantics.
#ifndef KT1_HOST_DRAWSTATUSMIRROR_H
#define KT1_HOST_DRAWSTATUSMIRROR_H

#include "Game/KT1/Core/DrawHost/LatestFrame.h"
#include "Game/KT1/Core/DrawHost/StatusFrame.h"
#include "Game/KT1/Host/DrawView.h"

namespace KT1 {

class DrawStatusMirror {
public:
	void Capture(const DrawView& view);
	void Reset();

	// Restore the previous binding on a nested phase or an early return.
	class Scope {
	public:
		Scope(DrawView& view, DrawStatusMirror* source);
		~Scope();
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
	private:
		DrawView& view;
		DrawStatusMirror* previous;
	};

private:
	friend class DrawView;
	using Frame = StatusFrame<UnitStatus>;
	bool Read(const DrawView& view, int id, UnitStatus& out);
	static StatusKey Key(const DrawView& view);

	LatestFrame<Frame> exchange;
	const Frame* published = nullptr;
	int capacity = 0;
	int mode = 0;
	bool threaded = false;
	bool failed = false;
	uint32_t captures = 0;
	uint64_t reads = 0;
	uint64_t hits = 0;
};

} // namespace KT1
#endif
