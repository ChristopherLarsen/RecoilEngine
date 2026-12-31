/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AutoCut Core: AutoCut.h.

#include "AutoCut.h"

#include <algorithm>

namespace KT1::Core::AutoCut {
namespace {

constexpr float MS = 1000.0f;   // DESIGN: of a second
constexpr float SLIDE = 0.5f;   // DESIGN: share a distance changes in a second

float Slide(float now, float wanted, float seconds) {
	const float most = SLIDE * seconds;
	return now + std::clamp(wanted - now, -most, most);
}

} // namespace

const char* Name(int level) {
	constexpr const char* NAMES[Count] = {"none", "ground detail", "small shadows", "distant ground marks", "distant particles",
		"distant animation", "low ground detail", "shadows"};
	return level >= 0 && level < Count ? NAMES[level] : "?";
}

Cuts At(int level) {
	Cuts c;
	if (level >= Ground) c.groundTier = 1;               // DESIGN: GroundDetail 60, not noticed in the blind test of 2026-12-29
	if (level >= SmallShadows) c.shadowMinPx = 48.0f;    // DESIGN: a small tank at zoom 820, where shadows end anyway
	if (level >= Marks) c.markReach = 0.5f;              // DESIGN: not noticed even with every mark off
	if (level >= Particles) c.effectReach = 0.6f;        // DESIGN
	if (level >= Animation) c.animScale = 2.0f;          // DESIGN
	if (level >= GroundLow) c.groundTier = 2;            // DESIGN: GroundDetail 30
	if (level >= NoShadows) c.shadows = false;
	return c;
}

const char* MarksName(int level) {
	constexpr const char* NAMES[MarksCount] = {"none", "tracks and scorch marks", "building plates"};
	return level >= 0 && level < MarksCount ? NAMES[level] : "?";
}

Cuts MarksAt(int level) {
	Cuts c;
	if (level >= NoTraces) c.traces = 0.0f;
	if (level >= NoPlates) c.plates = 0.0f;
	return c;
}

Cuts Toward(const Cuts& now, const Cuts& wanted, float seconds) {
	Cuts c = wanted;
	c.markReach = Slide(now.markReach, wanted.markReach, seconds);
	c.traces = Slide(now.traces, wanted.traces, seconds);
	c.plates = Slide(now.plates, wanted.plates, seconds);
	c.effectReach = Slide(now.effectReach, wanted.effectReach, seconds);
	return c;
}

bool Controller::Look(float span, bool dropLongest, Figures& out) const {
	Picture sum, longest;
	out.extra = false;
	sum.gpu = 0.0f;
	int n = 0;
	bool card = true;
	for (auto p = seen.rbegin(); p != seen.rend() && sum.wall < span * MS; ++p) {
		sum.wall += p->wall;
		sum.sim += p->sim;
		sum.idle += p->idle;
		out.extra |= p->extra;
		if (p->gpu < 0.0f) card = false;
		else sum.gpu += p->gpu;
		if (p->wall > longest.wall) longest = *p;
		++n;
	}
	if (sum.wall < span * MS || n < 3) return false;   // DESIGN: pictures a look needs
	if (dropLongest) {                                 // one hitch is no slow stretch
		sum.wall -= longest.wall;
		sum.sim -= longest.sim;
		sum.idle -= longest.idle;
		if (card) sum.gpu -= longest.gpu;
		--n;
	}
	if (sum.wall <= 0.0f) return false;
	// the card works beside the main thread, so the longer of the two is the work
	const float work = std::clamp(std::max(sum.wall - sum.idle, card ? sum.gpu : 0.0f), 1.0f, sum.wall);
	out.rate = static_cast<float>(n) * MS / sum.wall;
	out.room = static_cast<float>(n) * MS / work;
	out.sim = sum.sim / sum.wall;
	out.gpu = card ? sum.gpu / sum.wall : -1.0f;
	return true;
}

bool Controller::Move(int by) {
	level += by;
	(by > 0 ? cuts : backs) += 1;
	if (by > 0) {
		if (cameBack) hold = clock - back < cfg.relapse ? std::min(hold * 2.0f, cfg.holdMost) : cfg.hold;   // DESIGN: twice as long each time
		cameBack = false;
	} else {
		cameBack = true;
		back = clock;
	}
	changed = clock;
	seen.clear();
	held = 0.0f;
	return true;
}

bool Controller::SetOn(bool want) {
	if (on == want) return false;
	on = want;
	seen.clear();
	held = 0.0f;
	hold = cfg.hold;
	cameBack = false;
	const bool had = level != 0;
	level = 0;
	return had;
}

bool Controller::Frame(const Picture& p) {
	if (!on || !(p.wall > 0.0f)) return false;
	if (p.wall > cfg.gap) {
		seen.clear();
		held = 0.0f;
		return false;
	}
	clock += p.wall / MS;
	if (clock - changed < cfg.settle) return false;
	seen.push_back(p);
	held += p.wall / MS;
	while (seen.size() > 1 && held - seen.front().wall / MS >= cfg.backSpan) {
		held -= seen.front().wall / MS;
		seen.pop_front();
	}

	Figures f;
	if (level < cfg.top && Look(cfg.cutSpan, true, f)) {
		last = f;
		// extra pictures keep the card busy just while the steps run long, so then only the simulation's share tells
		const bool drawing = cfg.rateOnly || (f.gpu >= cfg.cardLimits && !f.extra) || f.sim < cfg.simLight;
		if (f.rate < cfg.cutBelow && f.room < cfg.cutBelow / cfg.busyShare && drawing) return Move(1);
	}
	if (level > 0 && clock - changed >= hold && Look(cfg.backSpan, false, f)) {
		last = f;
		const bool simulation = !cfg.rateOnly && f.sim > cfg.simLimits && (f.gpu < cfg.cardFree || f.extra);
		if (f.room > cfg.backAbove || simulation) return Move(-1);
	}
	return false;
}

} // namespace KT1::Core::AutoCut
