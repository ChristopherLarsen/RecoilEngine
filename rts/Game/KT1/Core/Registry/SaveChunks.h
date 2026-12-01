/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core: the native rules' part of a saved game (LUA-FREE H06 part 2). No engine include.
//
// One block after the engine's own state: the magic "KT1S", a block version, the chunk count, then per chunk its rule
// name, its save version and its bytes. Every number is little-endian whatever the machine, and a float is written as
// its bit pattern, so the same state gives the same bytes on every machine (byte-stable).
//
// A rule that declares Persist::Saved writes its chunk with a Writer and reads it back with a Reader. On load the host
// refuses a running Saved rule whose chunk is missing or has another version. The block reader also refuses duplicate
// names and truncated chunks before any rule loads.

#ifndef KT1_CORE_REGISTRY_SAVECHUNKS_H
#define KT1_CORE_REGISTRY_SAVECHUNKS_H

#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Registry {

class Writer {
public:
	void U8(uint8_t v) { bytes.push_back(static_cast<char>(v)); }
	void U32(uint32_t v) { for (int i = 0; i < 4; ++i) U8(static_cast<uint8_t>(v >> (8 * i))); }
	void I32(int32_t v) { U32(static_cast<uint32_t>(v)); }
	void F32(float v) { uint32_t b; std::memcpy(&b, &v, sizeof b); U32(b); }
	void U64(uint64_t v) { U32(static_cast<uint32_t>(v)); U32(static_cast<uint32_t>(v >> 32)); }
	void I64(int64_t v) { U64(static_cast<uint64_t>(v)); }
	// KT1 lint: allow double the save bytes of a double field, copied bit for bit (no arithmetic)
	void F64(double v) { uint64_t b; std::memcpy(&b, &v, sizeof b); U64(b); }
	void Bool(bool v) { U8(v ? 1 : 0); }
	void Str(const std::string& s) { U32(static_cast<uint32_t>(s.size())); bytes += s; }
	const std::string& Bytes() const { return bytes; }
private:
	std::string bytes;
};

// reads what a Writer wrote; past the end every read gives 0 and Ok() turns false (the caller refuses the chunk)
class Reader {
public:
	explicit Reader(const std::string& b) : bytes(b) {}
	explicit Reader(std::string&&) = delete;   // it keeps a reference: never over a temporary
	uint8_t U8() { if (pos >= bytes.size()) { ok = false; return 0; } return static_cast<uint8_t>(bytes[pos++]); }
	uint32_t U32() { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(U8()) << (8 * i); return v; }
	int32_t I32() { return static_cast<int32_t>(U32()); }
	float F32() { const uint32_t b = U32(); float v; std::memcpy(&v, &b, sizeof v); return v; }
	uint64_t U64() { const uint64_t lo = U32(); return lo | (static_cast<uint64_t>(U32()) << 32); }
	int64_t I64() { return static_cast<int64_t>(U64()); }
	// KT1 lint: allow double the save bytes of a double field, copied bit for bit (no arithmetic)
	double F64() { const uint64_t b = U64(); double v; std::memcpy(&v, &b, sizeof v); return v; }
	bool Bool() { return U8() != 0; }
	std::string Str() {
		const uint32_t n = U32();
		if (!ok || n > bytes.size() - pos) { ok = false; return {}; }
		std::string s = bytes.substr(pos, n);
		pos += n;
		return s;
	}
	bool Ok() const { return ok; }
	bool AtEnd() const { return pos == bytes.size(); }
	size_t Left() const { return bytes.size() - pos; }
	// a count of items of at least `each` bytes: false (and !Ok) when the bytes left cannot hold them
	bool Fits(size_t count, size_t each) { if (each != 0 && count > Left() / each) ok = false; return ok; }
private:
	const std::string& bytes;
	size_t pos = 0;
	bool ok = true;
};

struct Chunk {
	std::string name;
	uint32_t version = 0;
	std::string bytes;
};

constexpr uint32_t BLOCK_MAGIC = 0x5331544B;   // DESIGN: "KT1S" read as little-endian bytes
constexpr uint32_t BLOCK_VERSION = 1;          // DESIGN: bump when the block layout (not a rule's chunk) changes

inline std::string WriteBlock(const std::vector<Chunk>& chunks) {
	Writer w;
	w.U32(BLOCK_MAGIC);
	w.U32(BLOCK_VERSION);
	w.U32(static_cast<uint32_t>(chunks.size()));
	for (const Chunk& c : chunks) { w.Str(c.name); w.U32(c.version); w.Str(c.bytes); }
	return w.Bytes();
}

// false with a reason when the block is not one this engine reads
inline bool ReadBlock(const std::string& block, std::vector<Chunk>& out, std::string& why) {
	Reader r(block);
	if (r.U32() != BLOCK_MAGIC || !r.Ok()) { why = "no KT1 block (a save from an engine without H06)"; return false; }
	const uint32_t v = r.U32();
	if (v != BLOCK_VERSION) { why = "KT1 block version " + std::to_string(v) + ", this engine reads " + std::to_string(BLOCK_VERSION); return false; }
	const uint32_t n = r.U32();
	std::vector<Chunk> chunks;
	std::set<std::string> names;
	for (uint32_t i = 0; i < n && r.Ok(); ++i) {
		Chunk c;
		c.name = r.Str();
		c.version = r.U32();
		c.bytes = r.Str();
		if (!r.Ok()) break;
		if (!names.insert(c.name).second) {
			why = "duplicate KT1 chunk " + c.name;
			return false;
		}
		chunks.push_back(std::move(c));
	}
	if (!r.Ok() || !r.AtEnd()) { why = "the KT1 block is cut short or has bytes past its end"; return false; }
	out = std::move(chunks);
	return true;
}

// A running Saved rule must have a supported chunk and consume it in full.
template<typename Load>
std::string RestoreChunk(const std::vector<Chunk>& chunks, const std::string& name,
		uint32_t minVersion, uint32_t maxVersion, Load load) {
	for (const Chunk& c : chunks) {
		if (c.name != name) continue;
		if (c.version < minVersion || c.version > maxVersion) {
			const std::string versions = minVersion == maxVersion ? std::to_string(maxVersion)
				: std::to_string(minVersion) + " through " + std::to_string(maxVersion);
			return name + ": save version " + std::to_string(c.version) + ", this engine reads " + versions;
		}
		Reader reader(c.bytes);
		if (!load(reader, c.version) || !reader.Ok() || !reader.AtEnd())
			return name + ": its chunk did not read back";
		return {};
	}
	return name + ": no chunk in the save";
}

} // namespace KT1::Core::Registry

#endif
