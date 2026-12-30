/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: a picture as a PNG file (Core/DrawHost/Png.h)

#include "../KT1Test.h"

#include <cstring>
#include <string>

#include "Game/KT1/Core/DrawHost/Png.h"

namespace Png = KT1::Core::DrawHost::Png;

namespace {

uint32_t Read(const Png::Bytes& b, size_t at) {
	return (uint32_t{b[at]} << 24) | (uint32_t{b[at + 1]} << 16) | (uint32_t{b[at + 2]} << 8) | uint32_t{b[at + 3]};
}

} // namespace

KT1_CASE("DRAWHOST-PNG-ROWS", "a picture's rows for a PNG: top row first, no alpha, each byte less the one above") {
	// two by two, bottom row first as the card gives it
	const uint8_t picture[] = {10, 20, 30, 1, 40, 50, 60, 2,   5, 25, 30, 3, 250, 0, 0, 4};
	const Png::Bytes want = {0, 5, 25, 30, 250, 0, 0,   2, 5, 251, 0, 46, 50, 60};
	KT1_CHECK(Png::Rows(picture, 2, 2) == want);
}

KT1_CASE("DRAWHOST-PNG-FILE", "a PNG file: its signature, three chunks of the right length and checksum, nothing after them") {
	const Png::Bytes packed = {1, 2, 3, 4, 5};
	const Png::Bytes file = Png::File(5120, 2880, packed);
	const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
	KT1_CHECK(std::memcmp(file.data(), signature, sizeof(signature)) == 0);
	size_t at = 8;
	std::string names;
	while (at + 12 <= file.size()) {
		const size_t size = Read(file, at);
		names.append(file.begin() + at + 4, file.begin() + at + 8);
		KT1_CHECK_EQ(Read(file, at + 8 + size), Png::Crc(file.data() + at + 4, size + 4));
		at += size + 12;
	}
	KT1_CHECK_EQ(at, file.size());
	KT1_CHECK_EQ(names, std::string("IHDRIDATIEND"));
	KT1_CHECK_EQ(Read(file, 16), 5120u);
	KT1_CHECK_EQ(Read(file, 20), 2880u);
	KT1_CHECK_EQ(Read(file, file.size() - 4), 0xAE426082u);   // the checksum every PNG ends with
}
