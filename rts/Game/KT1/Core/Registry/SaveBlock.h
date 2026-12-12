/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core: the KT1S save block (layout in SaveChunks.h). Include only from the save and load code: a change
// here (BLOCK_VERSION) must not rebuild the rules, which see only Writer and Reader (SaveChunks.h).

#ifndef KT1_CORE_REGISTRY_SAVEBLOCK_H
#define KT1_CORE_REGISTRY_SAVEBLOCK_H

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "SaveChunks.h"

namespace KT1::Core::Registry {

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
