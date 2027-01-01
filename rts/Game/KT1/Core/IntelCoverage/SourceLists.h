/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"

namespace KT1::Core::IntelCoverage {

// Which sources have a sonar (ascending ids, as the source map) and whether any has a cloak field. Derived, not saved: read
// again only after a source was added, changed or removed (Old), not on every step; or each change is taken over alone (Now).
class SourceLists {
	std::vector<int32_t> sonar;
	std::vector<int32_t> cloaks;   // ascending ids, as sonar
	bool old = true;
	static void Follow(std::vector<int32_t>& list, int32_t id, bool in) {
		const auto at = std::lower_bound(list.begin(), list.end(), id);
		const bool has = at != list.end() && *at == id;
		if (in && !has) list.insert(at, id);
		else if (!in && has) list.erase(at);
	}
public:
	void Old() { old = true; }
	// kt1ruleslight 4: one source as it is now (gone: neither), in place of Old
	void Now(int32_t id, bool hasSonar, bool hasCloak) {
		if (old) return;
		Follow(sonar, id, hasSonar);
		Follow(cloaks, id, hasCloak);
	}
	template<class Sources>
	void Refresh(const Sources& sources) {
		if (!old) return;
		old = false;
		sonar.clear();
		cloaks.clear();
		for (const auto& [id, src] : sources) {
			if (src.has[SONAR]) sonar.push_back(id);
			if (src.has[CLOAK_FIELD]) cloaks.push_back(id);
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
	bool Cloak() const { return !cloaks.empty(); }
	size_t CloakCount() const { return cloaks.size(); }
	// kt1ruleslight 8: the lists are what reading every source gives
	template<class Sources>
	bool Same(const Sources& sources) const {
		SourceLists plain;
		plain.Refresh(sources);
		return old || (plain.sonar == sonar && plain.cloaks == cloaks);
	}
};

} // namespace KT1::Core::IntelCoverage
