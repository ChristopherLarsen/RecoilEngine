/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"

namespace KT1::Core::IntelCoverage {

// Which sources have a sonar (ascending ids, as the source map) and whether any has a cloak field. Derived, not saved: read
// again only after a source was added, changed or removed (Old), not on every step.
class SourceLists {
	std::vector<int32_t> sonar;
	bool cloak = false, old = true;
public:
	void Old() { old = true; }
	template<class Sources>
	void Refresh(const Sources& sources) {
		if (!old) return;
		old = false;
		sonar.clear();
		cloak = false;
		for (const auto& [id, src] : sources) {
			if (src.has[SONAR]) sonar.push_back(id);
			cloak = cloak || src.has[CLOAK_FIELD];
		}
	}
	const std::vector<int32_t>& Sonar() const { return sonar; }
	// the sonars as they are now, for a reader outside the pass: reads the sources itself while the list is old, and leaves it so
	template<class Sources>
	void SonarNow(const Sources& sources, std::vector<int32_t>& out) const {
		if (!old) { out = sonar; return; }
		out.clear();
		for (const auto& [id, src] : sources)
			if (src.has[SONAR]) out.push_back(id);
	}
	bool Cloak() const { return cloak; }
};

} // namespace KT1::Core::IntelCoverage
