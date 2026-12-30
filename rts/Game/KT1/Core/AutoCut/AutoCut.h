/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core, engine-free: gives up looks one step at a time when pictures get slow, and brings them back when there is
// clear room (owner 2026-12-30: "auto sacrifice visuals to maintain FPS ... above 30 FPS"). It only acts while drawing is the
// limit: when the simulation is, a cut wins nothing. Never water, never the black map border. Drawing only: nothing synced
// may read any of this. Values DESIGN unless a line says otherwise.

#ifndef KT1_CORE_AUTO_CUT_H
#define KT1_CORE_AUTO_CUT_H

#include "Cuts.h"

#include <deque>

namespace KT1::Core::AutoCut {

enum Step { None, Ground, SmallShadows, Marks, Particles, Animation, GroundLow, NoShadows, Count };   // cheapest to see first
constexpr int TOP = Count - 1;
const char* Name(int level);
Cuts At(int level);                                  // every step up to this one
Cuts Toward(const Cuts& now, const Cuts& wanted, float seconds);   // distances slide, so nothing pops

struct Picture {                // milliseconds
	float wall = 0.0f;          // from the picture before it
	float sim = 0.0f;           // the match's steps in it
	float idle = 0.0f;          // the wait for the display or a frame cap
	float gpu = -1.0f;          // the graphics card's work; below 0: not known
	bool extra = false;         // gpu may hold extra pictures the display thread drew during the steps
};

struct Config {
	float cutBelow = 36.0f;     // DESIGN: pictures a second; cuts start before 30 is reached
	float backAbove = 45.0f;    // DESIGN: what the work alone would allow, before a look comes back
	float cutSpan = 0.75f;      // DESIGN: seconds looked at before a cut
	float backSpan = 3.0f;      // DESIGN: seconds looked at before a look comes back
	float settle = 0.25f;       // DESIGN: seconds left out after a change
	float hold = 6.0f;          // DESIGN: seconds a step is kept at least before a look comes back
	float holdMost = 120.0f;    // DESIGN: doubled up to this when a look that came back had to go again
	float relapse = 30.0f;      // DESIGN: seconds in which a new cut counts as that   // KT1 lint: allow frame-literal seconds
	float gap = 1000.0f;        // DESIGN: ms; a longer picture is a pause or another window, not a slow one
	float busyShare = 0.6f;     // DESIGN: less work than this share of a picture: a cap or the display sets the rate
	// Shares of the time, from the benchmark's windows: bases and close fights have the simulation at 0.25 to 0.52 and the card at
	// 0.85 to 0.91; fights and marches of 2,000 a side 0.72 to 0.83 and 0.28 to 0.55. Between the two pairs nothing changes.
	float cardLimits = 0.70f;   // DESIGN: the card works this share or more: drawing is the limit
	float simLight = 0.50f;     // DESIGN: or the simulation takes less than this
	float cardFree = 0.60f;     // DESIGN: the card works less than this,
	float simLimits = 0.60f;    // DESIGN: and the simulation more than this: the simulation is the limit
};

struct Figures { float rate = 0.0f, room = 0.0f, sim = 0.0f, gpu = -1.0f; bool extra = false; };   // a second, a second, share, share
// the newest pictures of a span of seconds, without their longest one if asked; false: not enough pictures yet
bool Look(const std::deque<Picture>& seen, float span, bool dropLongest, Figures& out);

class Controller {
public:
	explicit Controller(const Config& config = {}): cfg(config) {}
	bool Frame(const Picture& p);                    // true: the level changed
	bool SetOn(bool on);                             // the player's switch; off gives everything back at once
	bool On() const { return on; }
	int Level() const { return level; }
	int CutCount() const { return cuts; }
	int BackCount() const { return backs; }
	const Figures& Last() const { return last; }     // of the last look
	float Hold() const { return hold; }

private:
	bool Move(int by);
	Config cfg;
	bool on = true;
	int level = 0, cuts = 0, backs = 0;
	std::deque<Picture> seen;
	float held = 0.0f;                               // seconds in seen
	double clock = 0.0, changed = -1.0e9, back = -1.0e9;   // KT1 lint: allow double a clock, never synced
	bool cameBack = false;
	float hold = cfg.hold;
	Figures last;
};

} // namespace KT1::Core::AutoCut

#endif
