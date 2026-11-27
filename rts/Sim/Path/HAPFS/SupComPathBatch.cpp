/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComPathBatch.h"

#include "System/SupComSimSwitch.h"
#include "System/Threading/ThreadPool.h"
#include "System/Log/ILog.h"

#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace SupComPathBatch {
	namespace {
		struct Key {
			std::uint32_t blockSize;
			std::int32_t sx, sz, gx, gz;
			std::uint32_t radiusBits;
			std::int32_t pathType;
			std::uint32_t synced;
			bool operator==(const Key& o) const {
				return blockSize == o.blockSize && sx == o.sx && sz == o.sz && gx == o.gx && gz == o.gz &&
					radiusBits == o.radiusBits && pathType == o.pathType && synced == o.synced;
			}
		};
		struct KeyHash {
			size_t operator()(const Key& k) const {
				std::uint64_t h = 1469598103934665603ull;
				const std::uint32_t v[] = { k.blockSize, std::uint32_t(k.sx), std::uint32_t(k.sz), std::uint32_t(k.gx), std::uint32_t(k.gz), k.radiusBits, std::uint32_t(k.pathType), k.synced };
				for (std::uint32_t x: v) { h ^= x; h *= 1099511628211ull; }
				return size_t(h);
			}
		};
		Key MakeKey(unsigned int blockSize, int2 s, int2 g, float r, int pathType, bool synced) {
			std::uint32_t rb;
			std::memcpy(&rb, &r, sizeof(rb));
			return Key{ blockSize, s.x, s.y, g.x, g.y, rb, pathType, synced ? 1u : 0u };
		}

		// main thread only (Active() is false elsewhere)
		std::unordered_map<Key, HAPFS::CPathCache::CacheItem, KeyHash> items;
		bool active = false;
		int on = -1;
		unsigned int hits = 0, misses = 0, requests = 0;
		long long diagNs[4][D_NPARTS]; long long diagN[4][7];
	}

	bool On() {
		if (on < 0)
			on = SupComSimSwitch::Get("PathBatchCache", true) ? 1 : 0;
		return (on != 0);
	}

	bool Active() {
		return active && ThreadPool::GetThreadNum() == 0;
	}

	Scope::Scope(): active(On()) {
		if (!active)
			return;
		items.clear();
		hits = misses = requests = 0;
		std::memset(diagNs, 0, sizeof(diagNs));
		std::memset(diagN, 0, sizeof(diagN));
		SupComPathBatch::active = true;
	}

	Scope::~Scope() {
		if (!active)
			return;
		SupComPathBatch::active = false;
		items.clear();
	}

	const HAPFS::CPathCache::CacheItem* Find(unsigned int blockSize, int2 strtBlock, int2 goalBlock, float goalRadius, int pathType, bool synced) {
		const auto it = items.find(MakeKey(blockSize, strtBlock, goalBlock, goalRadius, pathType, synced));
		if (it == items.end()) {
			++misses;
			return nullptr;
		}
		++hits;
		return &it->second;
	}

	void Add(unsigned int blockSize, const IPath::Path& path, IPath::SearchResult result, int2 strtBlock, int2 goalBlock, float goalRadius, int pathType, bool synced) {
		HAPFS::CPathCache::CacheItem ci;
		ci.result = result;
		ci.path = path;
		ci.strtBlock = strtBlock;
		ci.goalBlock = goalBlock;
		ci.goalRadius = goalRadius;
		ci.pathType = pathType;
		items.emplace(MakeKey(blockSize, strtBlock, goalBlock, goalRadius, pathType, synced), std::move(ci));
	}

	bool diagRefine = false;
	void DiagAdd(int level, int part, long long ns) { diagNs[level][part] += ns; }
	void DiagCount(int level, int what, long long n) { diagN[level][what] += n; }
	void DiagLog(int frame) {
		static const char* names[] = {"max", "med", "low", "refine"};
		for (int l = 0; l < 4; l++) {
			if (diagN[l][0] == 0) continue;
			LOG("[PathDiag] frame %d %s: calls %lld shared %lld batch %lld searches %lld tested %lld ok %lld squares %lld | ms start %.2f shared %.2f hit %.2f search %.2f finish %.2f",
				frame, names[l], diagN[l][0], diagN[l][1], diagN[l][2], diagN[l][3], diagN[l][4], diagN[l][5], diagN[l][6],
				diagNs[l][D_START] * 1e-6, diagNs[l][D_SHARED] * 1e-6, diagNs[l][D_HIT] * 1e-6, diagNs[l][D_SEARCH] * 1e-6, diagNs[l][D_FINISH] * 1e-6);
		}
		std::memset(diagNs, 0, sizeof(diagNs));
		std::memset(diagN, 0, sizeof(diagN));
	}

	void Counts(unsigned int& h, unsigned int& m, unsigned int& r) { h = hits; m = misses; r = requests; }
	void CountRequest() { ++requests; }
}
