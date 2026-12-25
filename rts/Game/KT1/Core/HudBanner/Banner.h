/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The one title banner of the HUD (UI-SCAN PNG-033 to 038): a title, and sometimes a line under it, that grows out of
// the control it belongs to, holds, and shrinks back into it. A new one replaces the last. No engine include.
// PARITY: lua.nx2 lua/ui/game/announcement.lua:35-150 (the rules) and lua/ui/game/announcement/AbstractAnnouncement.lua
// (the order of the phases and their seconds); the wording is ours.

#ifndef KT1_CORE_HUD_BANNER_BANNER_H
#define KT1_CORE_HUD_BANNER_BANNER_H

#include "../HudKit/Format.h"

#include <algorithm>
#include <optional>
#include <string>

namespace KT1::Core::HudBanner {

constexpr float GROW = 0.4f, SHRINK = 0.4f;          // PARITY: seconds out of the control and back into it
constexpr float TEXT_IN = 0.2f, TEXT_OUT = 0.4f;     // PARITY: seconds the words take to come and go
constexpr float HOLD_TITLE = 1.4f, HOLD_TEXT = 2.2f; // PARITY: seconds read, without and with a line under the title (+ TEXT_IN)
constexpr float ABOVE_CENTRE = 250.0f;               // PARITY: the banner's place, this far above the screen's centre (dp)

struct Request {
	std::string title, text;   // text: empty for a title alone; '\n' breaks a line
	std::string goal;          // the element it grows from; empty or unseen: the top centre of the screen
	bool result = false;       // a match result, which comes with the end card instead of waiting behind it
};

// back: how far from the control (0) to its place (1), and the panel's opacity; words: the text's opacity
struct Frame { float back = 0.0f, words = 0.0f; };

inline float Life(bool withText) { return GROW + TEXT_IN + (withText ? HOLD_TEXT : HOLD_TITLE) + TEXT_OUT + SHRINK; }

// PARITY: announcement.lua:52-60: nothing is announced over the score dialog (ours: the end card)
inline bool Skipped(const Request& request, bool endCard) { return endCard && !request.result; }

class Banner {
public:
	// false: skipped; the banner that runs stays
	bool Show(Request request, bool endCard, float now) {
		if (Skipped(request, endCard)) return false;
		current = std::move(request);
		since = now;
		++shown;
		return true;
	}
	// nothing once it has shrunk away
	std::optional<Frame> At(float now) const {
		if (!current) return std::nullopt;
		const bool withText = !current->text.empty();
		const float age = std::max(0.0f, now - since), end = Life(withText);
		if (age >= end) return std::nullopt;
		if (age < GROW) return Frame{age / GROW, 0.0f};
		if (age >= end - SHRINK) return Frame{(end - age) / SHRINK, 0.0f};
		const float read = age - GROW, out = end - SHRINK - age;
		return Frame{1.0f, std::clamp(std::min(read / TEXT_IN, out / TEXT_OUT), 0.0f, 1.0f)};
	}
	const Request* Current() const { return current ? &*current : nullptr; }
	int Shown() const { return shown; }   // counts the banners: the markup is written once for each

private:
	std::optional<Request> current;
	float since = 0.0f;
	int shown = 0;
};

struct Box { float x = 0, y = 0, width = 0, height = 0; };   // top left corner, y down

inline Box Between(const Box& from, const Box& to, float part) {
	const auto mix = [part](float a, float b) { return a + (b - a) * part; };
	return {mix(from.x, to.x), mix(from.y, to.y), mix(from.width, to.width), mix(from.height, to.height)};
}

inline std::string Markup(const Request& request) {
	std::string out = "<div class=\"bn-words\" id=\"bn-words\"><div class=\"bn-title\">" + HudKit::Esc(request.title) + "</div>";
	if (!request.text.empty()) {
		out += "<div class=\"bn-text\">";
		for (const char c: HudKit::Esc(request.text)) out += c == '\n' ? std::string("<br/>") : std::string(1, c);
		out += "</div>";
	}
	return out + "</div>";
}

} // namespace KT1::Core::HudBanner

#endif
