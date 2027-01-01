/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the save a recorded match was resumed from. The recording holds the save's path and a stamp of its content, so that
// a save written over since (the quick save has one name) is not taken for it. No engine include.

#ifndef KT1_CORE_FRONT_RESUMED_FROM_H
#define KT1_CORE_FRONT_RESUMED_FROM_H

#include <cstdint>
#include <string>
#include <string_view>

namespace KT1::Core::Front {

// A save is one gzip stream: its last 8 bytes are the checksum and the length of what it holds (RFC 1952), so they name the content
// without unpacking it
constexpr size_t SAVE_TAIL = 8;

// "" when there is no such file
inline std::string SaveStamp(std::string_view tail, uint64_t size) {
	if (tail.size() != SAVE_TAIL) return {};
	constexpr const char* DIGITS = "0123456789abcdef";
	std::string out;
	for (const char c : tail) {
		const auto b = static_cast<unsigned char>(c);
		out += DIGITS[b >> 4];
		out += DIGITS[b & 15];
	}
	return out + "-" + std::to_string(size);
}

// What a recording's start needs: `save` and `recorded` from its script, `now` the stamp of the file at that path.
// A recording made before the stamps has none: then the file has only to be there.
enum class ResumedFrom { Fits, Gone, Overwritten };
inline ResumedFrom CheckResumed(std::string_view save, std::string_view recorded, std::string_view now) {
	if (save.empty()) return ResumedFrom::Fits;
	if (now.empty()) return ResumedFrom::Gone;
	return recorded.empty() || recorded == now ? ResumedFrom::Fits : ResumedFrom::Overwritten;
}

} // namespace KT1::Core::Front

#endif
