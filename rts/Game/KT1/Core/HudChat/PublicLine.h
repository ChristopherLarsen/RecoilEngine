/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_HUD_CHAT_PUBLIC_LINE_H
#define KT1_CORE_HUD_CHAT_PUBLIC_LINE_H

#include <string_view>
#include <utility>

namespace KT1::Core::HudChat {

// A public body can look exactly like the engine's formatted private line.
// Log sinks and AddConsoleLine are synchronous, but the queue between them
// is not. Carry one bit on the actual row, never a second queue of guesses.
class PublicLog {
	inline static thread_local const PublicLog* current = nullptr;
	const PublicLog* previous;
	std::string_view label, body;
public:
	PublicLog(std::string_view prefix, std::string_view text): previous(std::exchange(current, this)), label(prefix), body(text) {}
	~PublicLog() { current = previous; }
	PublicLog(const PublicLog&) = delete;
	PublicLog& operator=(const PublicLog&) = delete;
	static bool Matches(std::string_view raw) {
		return current && raw.starts_with(current->label) && raw.substr(current->label.size()) == current->body;
	}
};

// Only HudChat reads this. Console strings and Lua call-in arguments stay unchanged.
class PublicDelivery {
	inline static thread_local std::string_view current;
	std::string_view previous;
public:
	PublicDelivery(bool tagged, std::string_view raw): previous(std::exchange(current, tagged ? raw : std::string_view{})) {}
	~PublicDelivery() { current = previous; }
	PublicDelivery(const PublicDelivery&) = delete;
	PublicDelivery& operator=(const PublicDelivery&) = delete;
	static bool Matches(std::string_view raw) { return !current.empty() && raw == current; }
};

} // namespace KT1::Core::HudChat

#endif
