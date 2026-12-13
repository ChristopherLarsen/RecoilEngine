/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the pure parts of the Lifecycle system. Engine-free.

#ifndef KT1_CORE_LIFECYCLE_H
#define KT1_CORE_LIFECYCLE_H

#include <cstdlib>
#include <string>
#include <vector>

namespace KT1::Core::Lifecycle {

// a unit code is of a family when it is the family or continues it with '-' (T1-PD-X is of T1-PD)
inline bool OfFamily(const std::string& code, const std::vector<std::string>& families) {
	for (const std::string& f : families) {
		if (code.compare(0, f.size(), f) == 0 && (code.size() == f.size() || code[f.size()] == '-')) return true;
	}
	return false;
}

// the value of "name:number" for `name`, or of a family of it; 0: not listed
inline float ValueOf(const std::string& name, const std::vector<std::string>& entries) {
	for (const std::string& e : entries) {
		const size_t colon = e.rfind(':');
		if (colon == std::string::npos) continue;
		if (OfFamily(name, {e.substr(0, colon)})) return static_cast<float>(std::atof(e.c_str() + colon + 1));
	}
	return 0.0f;
}

// 16-bit headings (65536 a turn): `want` rounded to the nearest whole `step` away from `from`; step 0: `want`
inline short SnapHeading(short from, short want, int step) {
	if (step <= 0) return want;
	const int delta = static_cast<short>(want - from);
	const int sum = delta + step / 2;
	const int turns = (sum >= 0 ? sum : sum - (step - 1)) / step;   // floors, as the original does
	return static_cast<short>(from + turns * step);
}

} // namespace KT1::Core::Lifecycle

#endif
