/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core: GroundEase.h.

#include "GroundEase.h"

#include <algorithm>

namespace KT1::Core::AutoCut {
namespace {

constexpr float MS = 1000.0f;   // DESIGN: of a second

} // namespace

void GroundEase::SetParts(int bits) {
	if (((parts ^ bits) & ByRate) != 0) {
		seen.clear();
		held = 0.0f;
		hold = cfg.hold;
		slow = false;
	}
	parts = bits;
}

bool GroundEase::Judge(const Picture& p) {
	clock += p.wall / MS;
	seen.push_back(p);
	held += p.wall / MS;
	while (seen.size() > 1 && held - seen.front().wall / MS >= cfg.backSpan) {
		held -= seen.front().wall / MS;
		seen.pop_front();
	}
	Figures f;
	if (!slow) {
		if (!Look(seen, cfg.span, true, f) || f.rate >= cfg.below) return false;
		hold = changes > 0 && clock - changed < cfg.relapse ? std::min(hold * 2.0f, cfg.holdMost) : cfg.hold;   // DESIGN: twice as long each time
	} else {
		// a display or a cap at 60 never lets the rate itself above 60, so the room is what the work alone would allow
		if (clock - changed < hold || !Look(seen, cfg.backSpan, true, f) || f.rate < cfg.below || f.room <= cfg.above) return false;
	}
	last = f;
	slow = !slow;
	changed = clock;
	++changes;
	seen.clear();
	held = 0.0f;
	return true;
}

bool GroundEase::Frame(const Picture& p, float width) {
	zoom = 0.0f;
	if ((parts & ByZoom) != 0 && cfg.wideTo > cfg.wideFrom) {
		const float t = std::clamp((width - cfg.wideFrom) / (cfg.wideTo - cfg.wideFrom), 0.0f, 1.0f);
		zoom = t * t * (3.0f - 2.0f * t);   // DESIGN: smooth at both ends
	}
	if (!(p.wall > 0.0f)) return false;
	bool turned = false;
	if (p.wall > cfg.gap) {
		seen.clear();
		held = 0.0f;
	} else if ((parts & ByRate) != 0) {
		turned = Judge(p);
	}
	const float most = std::min(p.wall, cfg.gap) / MS / cfg.fade;
	rate += std::clamp((slow ? 1.0f : 0.0f) - rate, -most, most);
	return turned;
}

float GroundEase::Now() const { return std::max(rate, zoom); }

} // namespace KT1::Core::AutoCut
