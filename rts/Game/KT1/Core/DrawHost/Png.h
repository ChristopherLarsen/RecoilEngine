/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a picture as a PNG file in memory, without the image library: that one works under one lock for the whole engine.

#ifndef KT1_CORE_DRAWHOST_PNG_H
#define KT1_CORE_DRAWHOST_PNG_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace KT1::Core::DrawHost::Png {

using Bytes = std::vector<uint8_t>;

inline uint32_t Crc(const uint8_t* data, size_t size, uint32_t crc = 0) {
	static const std::array<uint32_t, 256> table = [] {
		std::array<uint32_t, 256> t{};
		for (uint32_t n = 0; n < t.size(); ++n) {
			uint32_t c = n;
			for (int bit = 0; bit < 8; ++bit) c = (c & 1u) != 0u ? 0xEDB88320u ^ (c >> 1) : c >> 1;   // PNG's own polynomial
			t[n] = c;
		}
		return t;
	}();
	crc = ~crc;
	for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
	return ~crc;
}

inline void Number(Bytes& out, uint32_t v) {
	for (const int shift: {24, 16, 8, 0}) out.push_back(static_cast<uint8_t>(v >> shift));
}

inline void Chunk(Bytes& out, const char (&name)[5], const Bytes& data) {
	Number(out, static_cast<uint32_t>(data.size()));
	const size_t from = out.size();
	out.insert(out.end(), name, name + 4);
	out.insert(out.end(), data.begin(), data.end());
	Number(out, Crc(out.data() + from, out.size() - from));
}

// The rows as PNG wants them before packing: top row first, no alpha, each byte less the one above it. Pixels: RGBA, bottom row first.
inline Bytes Rows(const uint8_t* rgba, int wide, int high) {
	const size_t stride = static_cast<size_t>(wide) * 4;
	Bytes out;
	out.reserve((static_cast<size_t>(wide) * 3 + 1) * static_cast<size_t>(high));
	for (int y = high - 1; y >= 0; --y) {
		const uint8_t* row = rgba + stride * static_cast<size_t>(y);
		const uint8_t* above = y == high - 1 ? nullptr : row + stride;
		out.push_back(above != nullptr ? 2 : 0);   // PNG filter: up, none
		for (size_t x = 0; x < stride; x += 4)
			for (size_t c = x; c < x + 3; ++c) out.push_back(static_cast<uint8_t>(row[c] - (above != nullptr ? above[c] : 0)));
	}
	return out;
}

// packed: Rows(), as a zlib stream
inline Bytes File(int wide, int high, const Bytes& packed) {
	Bytes head;
	Number(head, static_cast<uint32_t>(wide));
	Number(head, static_cast<uint32_t>(high));
	for (const uint8_t b: {8, 2, 0, 0, 0}) head.push_back(b);   // 8 bits, RGB, zlib, filters by row, not interlaced
	Bytes out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
	out.reserve(packed.size() + 64);
	Chunk(out, "IHDR", head);
	Chunk(out, "IDAT", packed);
	Chunk(out, "IEND", {});
	return out;
}

} // namespace KT1::Core::DrawHost::Png

#endif
