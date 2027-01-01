/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 frame rate log: when the rate counts as low, and the line that tells of it. No engine include (Prof/FrameLog.cpp feeds it).
//
// Pictures are gathered in windows of a quarter second. A window below the limit is slow; a spell is a run of slow windows
// with no half second of good ones in it. A spell longer than a second gets one line, as it ends, and one more each half
// minute while it lasts, so that a game that stops in the middle of a long one has still told of it.

#ifndef KT1_CORE_FRAME_LOG_SLOW_SPELL_H
#define KT1_CORE_FRAME_LOG_SLOW_SPELL_H

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>

namespace KT1::Core::FrameLog {

enum Part { STEPS, UPDATE, WORLD, HUD, REST, WAIT, PARTS };   // what the main thread did; WAIT: for the screen, the card or a cap
inline constexpr std::array<const char*, PARTS> PART_NAMES = {"steps", "update", "world", "interface", "rest", "wait"};

inline constexpr float LIMIT = 50.0f;        // REQ (bug 28): pictures a second
inline constexpr float TELL_MS = 1000.0f;    // REQ (bug 28): a spell this long or shorter is not told
inline constexpr float WINDOW_MS = 250.0f;   // DESIGN
inline constexpr float GOOD_MS = 500.0f;     // DESIGN: this much at a good rate ends a spell
inline constexpr float AGAIN_MS = 30000.0f;  // DESIGN: a line this often while a spell lasts

struct Sums {
	int pictures = 0, cardPictures = 0;
	float ms = 0.0f, worst = 0.0f, card = 0.0f;
	std::array<float, PARTS> part{};
	float pcMs = 0.0f, otherMs = 0.0f, ownMs = 0.0f;   // processor time: all there was, other programs', this game's

	void Add(const Sums& o) {
		pictures += o.pictures;
		cardPictures += o.cardPictures;
		ms += o.ms;
		worst = std::max(worst, o.worst);
		card += o.card;
		for (int p = 0; p < PARTS; ++p) part[p] += o.part[p];
		pcMs += o.pcMs;
		otherMs += o.otherMs;
		ownMs += o.ownMs;
	}
	float Rate() const { return ms > 0.0f ? static_cast<float>(pictures) * 1000.0f / ms : 0.0f; }
	float Mean(float sum) const { return pictures > 0 ? sum / static_cast<float>(pictures) : 0.0f; }
	float Card() const { return cardPictures > 0 ? card / static_cast<float>(cardPictures) : -1.0f; }
};

// The longest part of a picture. The card works beside the processor, so the longer of the two sets the rate. If neither was busy
// for half the picture, the time went into waiting: for the screen's beat, or behind another program.
inline const char* Longest(const Sums& s) {
	const float whole = s.Mean(s.ms), work = whole - s.Mean(s.part[WAIT]);
	if (std::max(work, s.Card()) < 0.5f * whole) return PART_NAMES[WAIT];   // DESIGN
	if (s.Card() > work) return "card";
	return PART_NAMES[std::max_element(s.part.begin(), s.part.begin() + WAIT) - s.part.begin()];
}

class SlowSpells {
public:
	enum class News { None, Begun, Told };   // Begun: now longer than a second, look where the camera stands. Told: write a line

	// one picture; true: a window is full, call Close
	bool Picture(float ms, const std::array<float, PARTS>& part, float cardMs) {
		++window.pictures;
		window.ms += ms;
		window.worst = std::max(window.worst, ms);
		for (int p = 0; p < PARTS; ++p) window.part[p] += part[p];
		if (cardMs >= 0.0f) {
			++window.cardPictures;
			window.card += cardMs;
		}
		return window.ms >= WINDOW_MS;
	}

	News Close(float limit, float pcMs, float otherMs, float ownMs) {
		window.pcMs = pcMs;
		window.otherMs = otherMs;
		window.ownMs = ownMs;
		const Sums full = window;
		window = {};
		if (full.Rate() >= limit) {
			if (spell.pictures == 0 && !begun) return News::None;
			good.Add(full);
			return good.ms >= GOOD_MS ? End() : News::None;
		}
		spell.Add(good);
		good = {};
		spell.Add(full);
		lowest = lowest < 0.0f ? full.Rate() : std::min(lowest, full.Rate());
		if (!begun && spell.ms > TELL_MS) {
			begun = true;
			return News::Begun;
		}
		if (spell.ms < AGAIN_MS) return News::None;
		Hand(true);
		return News::Told;
	}

	// pictures that say nothing (loading, a hidden window): what has begun ends here
	News Stop() {
		window = {};
		return End();
	}

	// the spell a Told is about
	const Sums& Spell() const { return told; }
	float Lowest() const { return toldLowest; }
	float Before() const { return toldBefore; }   // ms of the same spell already told
	bool GoesOn() const { return goesOn; }

private:
	News End() {
		const bool tell = begun && spell.pictures > 0;
		if (tell) Hand(false);
		spell = good = {};
		lowest = -1.0f;
		before = 0.0f;
		begun = false;
		return tell ? News::Told : News::None;
	}
	void Hand(bool on) {
		told = spell;
		toldLowest = lowest;
		toldBefore = before;
		goesOn = on;
		before += spell.ms;
		spell = {};
		lowest = -1.0f;
	}

	Sums window, spell, good, told;
	float lowest = -1.0f, before = 0.0f, toldLowest = 0.0f, toldBefore = 0.0f;
	bool begun = false, goesOn = false;
};

struct Place {   // as the spell became one
	int step = 0, units = 0, zoom = -1;
	float dist = -1.0f, x = 0.0f, z = 0.0f, speed = 1.0f;
	bool paused = false, focus = true, limited = false;
};

inline std::string MatchTime(int step, int stepsPerSecond) {
	const int s = std::max(step, 0) / stepsPerSecond;
	char text[32];
	std::snprintf(text, sizeof(text), "%d:%02d", s / 60, s % 60);
	return text;
}

inline std::string Line(const SlowSpells& spells, const Place& at, int stepsPerSecond, int freeMb) {
	const Sums& s = spells.Spell();
	char text[640];
	std::snprintf(text, sizeof(text),
		"slow for %.1f s%s: %.0f fps (lowest %.0f), match %s, longest part %s; a picture %.1f ms (worst %.0f): steps %.1f, update %.1f, "
		"world %.1f, interface %.1f, rest %.1f, wait %.1f; card %.1f; %d units, zoom %d (%.0f) at %.0f,%.0f, speed %.1f%s%s%s",
		(spells.Before() + s.ms) / 1000.0f, spells.GoesOn() ? " and going on" : "", s.Rate(), spells.Lowest(), MatchTime(at.step, stepsPerSecond).c_str(),
		Longest(s), s.Mean(s.ms), s.worst, s.Mean(s.part[STEPS]), s.Mean(s.part[UPDATE]), s.Mean(s.part[WORLD]), s.Mean(s.part[HUD]),
		s.Mean(s.part[REST]), s.Mean(s.part[WAIT]), s.Card(), at.units, at.zoom, at.dist, at.x, at.z, at.speed,
		at.paused ? ", paused" : "", at.focus ? "" : ", window without focus", at.limited ? ", effects limited" : "");
	std::string line = text;
	if (s.pcMs > 0.0f) {
		std::snprintf(text, sizeof(text), "; other programs %.0f %% of the processor, game %.0f %%", 100.0f * s.otherMs / s.pcMs, 100.0f * s.ownMs / s.pcMs);
		line += text;
	}
	if (freeMb >= 0) line += ", " + std::to_string(freeMb) + " MB memory free";
	return line;
}

} // namespace KT1::Core::FrameLog

#endif
