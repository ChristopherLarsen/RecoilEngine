/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

namespace KT1::Core::IntelCoverage {
// Only the presence of a sensor is derived. Never reuse power, efficiency,
// radius or contact information. Unknown and out-of-range IDs use the map.
class SensorFlags {
	enum : uint8_t { Unknown, Absent, Present };
	std::vector<uint8_t> entries;
public:
	void Reset(std::size_t count) { entries.assign(count, Unknown); }
	void Forget(int id) {
		if (id >= 0 && static_cast<std::size_t>(id) < entries.size()) entries[id] = Unknown;
	}
	template<class Lookup>
	bool NeedsAnswers(int id, Lookup lookup) {
		if (id < 0 || static_cast<std::size_t>(id) >= entries.size()) return lookup();
		auto& value = entries[id];
		if (value == Unknown) value = lookup() ? Present : Absent;
		return value == Present;
	}
};
}
