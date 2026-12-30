/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core, engine-free: how far the ground's full shader path (GroundDetail 120) fades to the 60 one. Owner 2026-12-30:
// "Lower it at higher zoom levels and when FPS is below 60". Two rules, the lower look wins: by the zoom, where the two look the
// same, and by the pictures a second alone, whatever makes them slow. Drawing only: nothing synced may read it. Values DESIGN.

#ifndef KT1_CORE_GROUND_EASE_H
#define KT1_CORE_GROUND_EASE_H

#include "AutoCut.h"

namespace KT1::Core::AutoCut {

struct GroundConfig {
	float wideFrom = 3000.0f;   // DESIGN: elmos of ground across the screen where the fade starts: the two paths differ by 1 to 6 levels of 255 (QA 2026-12-30 ground_levels.py)
	float wideTo = 5000.0f;     // DESIGN: and where only the 60 path is left: by about 1
	float below = 59.0f;        // DESIGN: pictures a second; 60 itself, as a display or a cap at 60 is never quite 60
	float above = 72.0f;        // DESIGN: what the work alone would allow, before the full path comes back; the path costs 2 ms of 16
	float span = 1.0f;          // DESIGN: seconds looked at before it goes
	float backSpan = 3.0f;      // DESIGN: seconds looked at before it comes back
	float hold = 5.0f;          // DESIGN: seconds it stays away at least
	float holdMost = 60.0f;     // DESIGN: doubled up to this when it came back and had to go again
	float relapse = 30.0f;      // DESIGN: seconds in which that counts   // KT1 lint: allow frame-literal seconds
	float fade = 3.0f;          // DESIGN: seconds from one path to the other
	float gap = 1000.0f;        // DESIGN: ms; a longer picture is a pause or another window, not a slow one
};

enum GroundPart { ByZoom = 1, ByRate = 2 };        // bits of the switch KT1GroundEase

class GroundEase {
public:
	explicit GroundEase(const GroundConfig& config = {}): cfg(config) {}
	void SetParts(int bits);                         // a part switched off fades back
	int Parts() const { return parts; }
	bool Frame(const Picture& p, float width);       // width: elmos across the screen. True: the frame rate's rule changed its mind
	float Now() const;                               // 0 the player's own path, 1 the 60 path
	bool Slow() const { return slow; }
	int Changes() const { return changes; }
	const Figures& Last() const { return last; }

private:
	bool Judge(const Picture& p);
	GroundConfig cfg;
	int parts = ByZoom | ByRate;
	std::deque<Picture> seen;
	float held = 0.0f, hold = cfg.hold;              // seconds in seen; seconds to stay away
	double clock = 0.0, changed = -1.0e9;            // KT1 lint: allow double a clock, never synced
	bool slow = false;
	int changes = 0;
	float rate = 0.0f, zoom = 0.0f;                  // each rule's share
	Figures last;
};

} // namespace KT1::Core::AutoCut

#endif
