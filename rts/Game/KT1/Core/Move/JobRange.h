/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>

namespace KT1::Core::Move {
	// Group adjacent jobs without changing entity indices, event keys or barriers.
	inline int JobCount(int n, int width) { return n/width + (n%width!=0); }
	template<class Run>
	inline void RunGroup(int n,int width,int group,const Run& run) {
		const int begin=group*width;
		const int end=begin+std::min(n-begin,width);
		for (int i=begin;i<end;++i) run(i);
	}
}
