/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The Bulkhead look's chat: a message in its parts, and how many rows there is room for beside the chat button. No engine include.

#ifndef KT1_CORE_HUD_CHAT_SAID_H
#define KT1_CORE_HUD_CHAT_SAID_H

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Chat.h"

namespace KT1::Core::HudChat {

struct Said {
	std::string to;                      // who it is for: "all", "allies", "observers", "you"; empty: not said to anyone
	std::string name;
	std::vector<std::string> rows;       // the words; the first row starts after the mark and the name
};

// a feed line ("Ann to allies: on my way") as the mark, the name and the words, wrapped to so many characters a row
inline Said InParts(const std::string& line, const std::optional<std::string>& sender, int columns) {
	Said out;
	auto [name, words] = SplitName(line, sender);
	out.name = name;
	if (!name.empty()) for (const char* to: {"all", "allies", "observers", "you"}) {
		const std::string head = std::string("to ") + to + ":";
		if (!words.starts_with(head)) continue;
		out.to = to;
		words.erase(0, head.size());
		break;
	}
	// the mark and the name take this much of the first row, at most half of it
	const std::string room(std::min<std::size_t>(out.to.size() + out.name.size() + (out.to.empty() ? 0 : 1), std::max(columns, 0) / 2), 'x');
	out.rows = Wrap(room + " " + words, columns);
	if (!room.empty() && out.rows.front().starts_with(room)) out.rows.front().erase(0, room.size() + 1);
	return out;
}

// Rows that fit between the button and the panels at the screen's edge. In dp; low: the lines stand above the button.
inline int RoomRows(float top, float bottom, float screen, bool low, float taken, float row, int most) {
	constexpr float EDGE = 128.0f;       // DESIGN: dp; the resources stand there, and at the bottom the orders
	const float room = (low ? top : screen - bottom) - EDGE - taken;
	return std::clamp(static_cast<int>(room / std::max(row, 1.0f)), 1, most);
}

} // namespace KT1::Core::HudChat

#endif
