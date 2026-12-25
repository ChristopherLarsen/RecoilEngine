/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>

namespace KT1::Core::Move {
// Derived broad phase only. A set bit sends the caller to the original tests.
// The wall maps may over-report after destruction, never under-report.
// Unrelated cells sharing a word can be updated by different workers.
class Field {
	using Word = std::atomic<std::uint64_t>;
	struct Bits {
		std::unique_ptr<Word[]> data;
		void Reset(unsigned n) {
			n = (n + 63) >> 6;
			data.reset(n ? new Word[n] : nullptr);
			for (unsigned i=0; i<n; ++i) data[i].store(0, std::memory_order_relaxed);
		}
		void Set(unsigned i) { data[i>>6].fetch_or(std::uint64_t(1)<<(i&63), std::memory_order_relaxed); }
		void Clear(unsigned i) { data[i>>6].fetch_and(~(std::uint64_t(1)<<(i&63)), std::memory_order_relaxed); }
		bool Any(unsigned i, unsigned j) const {
			if ((i>>6) != (j>>6)) {
				// A span can cross a word boundary. Large footprints fall back.
				if ((j>>6) - (i>>6) > 1) return true;
				if (data[i>>6].load(std::memory_order_relaxed) >> (i&63)) return true;
				i = j & ~63u;
			}
			const auto mask = (~std::uint64_t(0) << (i&63)) & (~std::uint64_t(0) >> (63-(j&63)));
			return (data[i>>6].load(std::memory_order_relaxed) & mask) != 0;
		}
	};
	int width=0, height=0;
	Bits objects, horizontal, vertical;
public:
	bool Active() const { return width != 0; }
	void Reset(int w=0, int h=0) {
		width=w; height=h;
		objects.Reset(w*h); horizontal.Reset(w*h); vertical.Reset(w*h);
	}
	void Insert(unsigned i, bool wall) {
		if (!Active()) return;
		objects.Set(i);
		if (!wall) return;
		horizontal.Set(i);
		vertical.Set((i % width)*height + i/width);
	}
	void Vacated(unsigned i) { if (Active()) objects.Clear(i); }

	bool PossibleWall(int x, int z, int distance, bool column) const {
		const int middle = column ? z : x;
		const int end = column ? height : width;
		const int base = (column ? x : z)*end;
		return (column ? vertical : horizontal).Any(base+std::max(0,middle-distance), base+std::min(end-1,middle+distance));
	}
	bool Empty(unsigned i) const { return !objects.Any(i,i); }

	// Both the destination footprint and the optional structure-gap midpoint
	// must be clear. Including their entire bounding box is conservative.
	template<class Footprint>
	bool Clear(int x, int z, int nx, int nz, const Footprint& md) const {
		const int mx=(x+nx)/2, mz=(z+nz)/2;
		const int l=std::max(0,std::min(mx,nx)-int(md.xsizeh));
		const int r=std::min(width-1,std::max(mx,nx)+int(md.xsizeHi));
		const int t=std::max(0,std::min(mz,nz)-int(md.zsizeh));
		const int b=std::min(height-1,std::max(mz,nz)+int(md.zsizeHi));
		for (int row=t; row<=b; ++row)
			if (objects.Any(row*width+l,row*width+r)) return false;
		return true;
	}
};
}
