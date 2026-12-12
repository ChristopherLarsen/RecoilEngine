/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core tests (LUA-FREE H06 part 2): the native rules' save block round-trips byte for byte, and a wrong
// version, a missing chunk or a cut block is refused.

#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>

namespace {

using namespace KT1::Core::Registry;

std::string Sample() {
	Writer w;
	w.U32(7); w.I32(-3); w.F32(0.1f); w.F32(-0.0f); w.Bool(true); w.Str("stores");
	return w.Bytes();
}

} // namespace

KT1_CASE("REG-SAVE-VALUES", "every value reads back as written, a float bit for bit") {
	const std::string b = Sample();
	Reader r(b);
	KT1_CHECK(r.U32() == 7);
	KT1_CHECK(r.I32() == -3);
	const float f = r.F32();
	KT1_CHECK(f == 0.1f);
	const float z = r.F32();
	KT1_CHECK(z == 0.0f && std::signbit(z));
	KT1_CHECK(r.Bool());
	KT1_CHECK(r.Str() == "stores");
	KT1_CHECK(r.Ok() && r.AtEnd());
}

KT1_CASE("REG-SAVE-BYTES", "the bytes are little-endian and fixed: the same state gives the same block on every machine") {
	Writer w;
	w.U32(0x01020304u);
	w.F32(1.0f);
	const std::string want("\x04\x03\x02\x01\x00\x00\x80\x3f", 8);
	KT1_CHECK(w.Bytes() == want);
	const std::string a = WriteBlock({{"Economy", 1, Sample()}}), b = WriteBlock({{"Economy", 1, Sample()}});
	KT1_CHECK(a == b);
	KT1_CHECK(a.compare(0, 4, "KT1S") == 0);
}

KT1_CASE("REG-SAVE-ROUNDTRIP", "a block of several chunks reads back to the same chunks") {
	const std::vector<Chunk> in = {{"Economy", 2, Sample()}, {"UnitAnim", 1, std::string()}};
	std::vector<Chunk> out;
	std::string why;
	KT1_CHECK(ReadBlock(WriteBlock(in), out, why));
	KT1_CHECK(out.size() == 2);
	KT1_CHECK(out.size() == 2 && out[0].name == "Economy" && out[0].version == 2 && out[0].bytes == in[0].bytes);
	KT1_CHECK(out.size() == 2 && out[1].name == "UnitAnim" && out[1].bytes.empty());
	const auto read = [](Reader& r, uint32_t version) {
		return version == 2 && r.U32() == 7 && r.I32() == -3 && r.F32() == 0.1f
			&& std::signbit(r.F32()) && r.Bool() && r.Str() == "stores";
	};
	KT1_CHECK(RestoreChunk(out, "Economy", 2, 2, read).empty());
	KT1_CHECK(RestoreChunk(out, "Economy", 2, 2, [](Reader&, uint32_t) { return true; })
		== "Economy: its chunk did not read back");
}

KT1_CASE("REG-SAVE-REFUSE", "a wrong chunk version, a missing chunk, a cut block and a foreign block are refused") {
	const std::vector<Chunk> in = {{"Economy", 2, Sample()}};
	bool called = false;
	const auto read = [&called](Reader&, uint32_t) { called = true; return true; };
	KT1_CHECK(RestoreChunk(in, "Economy", 3, 3, read) == "Economy: save version 2, this engine reads 3");
	KT1_CHECK(RestoreChunk(in, "UnitAnim", 1, 1, read) == "UnitAnim: no chunk in the save");
	KT1_CHECK(!called);
	std::vector<Chunk> out;
	std::string why;
	const std::string block = WriteBlock(in);
	KT1_CHECK(!ReadBlock(block.substr(0, block.size() - 1), out, why) && !why.empty());
	KT1_CHECK(!ReadBlock(block + "x", out, why));
	KT1_CHECK(!ReadBlock(std::string("junk"), out, why));
	const std::string one("\x01", 1);
	Reader r(one);
	r.U32();
	KT1_CHECK(!r.Ok());
}

KT1_CASE("REG-SAVE-DUPLICATE", "duplicate rule and host chunk names are refused before replacing the parsed block") {
	const std::vector<Chunk> initial = {{"Economy", 2, Sample()}};
	std::vector<Chunk> out;
	std::string why;
	KT1_CHECK(ReadBlock(WriteBlock(initial), out, why));

	for (const char* name : {"Placement", "@SimHost"}) {
		const std::vector<Chunk> duplicates = {{name, 1, Sample()}, {"Orders", 1, {}}, {name, 2, {}}};
		KT1_CHECK(!ReadBlock(WriteBlock(duplicates), out, why));
		KT1_CHECK(why == std::string("duplicate KT1 chunk ") + name);
		KT1_CHECK(out.size() == 1 && out.front().name == initial.front().name &&
			out.front().version == initial.front().version && out.front().bytes == initial.front().bytes);
	}
}
