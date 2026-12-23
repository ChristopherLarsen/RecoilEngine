/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelCoverage core cases: the kept list of sonar sources equals a walk over every source.

#include <map>
#include <vector>

#include "Game/KT1/Core/IntelCoverage/SourceLists.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::IntelCoverage;

bool AsWalk(const SourceLists& lists, const std::map<int32_t, Source>& sources) {
	std::vector<int32_t> sonar;
	bool cloak = false;
	for (const auto& [id, s] : sources) {
		if (s.has[SONAR]) sonar.push_back(id);
		cloak |= s.has[CLOAK_FIELD];
	}
	return lists.Sonar() == sonar && lists.Cloak() == cloak;
}

} // namespace

KT1_CASE("INTEL-SOURCE-LISTS", "sonar sources in id order and any cloak field, after a source is added, resized, dead and gone") {
	std::map<int32_t, Source> sources;
	SourceLists lists;
	const auto changed = [&] {
		lists.Old();
		lists.Refresh(sources);
		return AsWalk(lists, sources);
	};
	lists.Refresh(sources);
	KT1_CHECK(lists.Sonar().empty() && !lists.Cloak());
	for (const int32_t id : {40, 7, 300, 12}) {
		sources[id].Resize(VISION, 20);
		if (id != 12) sources[id].Resize(SONAR, 80);
		KT1_CHECK(changed());
	}
	KT1_CHECK((lists.Sonar() == std::vector<int32_t>{7, 40, 300}));
	sources[12].Resize(CLOAK_FIELD, 24);
	KT1_CHECK(changed() && lists.Cloak());
	sources[40].Resize(SONAR, 0);
	KT1_CHECK(changed() && lists.Sonar().size() == 2);
	sources[7] = DeathSight(sources[7]);   // a killed unit keeps its sight only
	KT1_CHECK(changed() && lists.Sonar().size() == 1);
	sources.erase(12);
	KT1_CHECK(changed() && !lists.Cloak());
}

KT1_CASE("INTEL-SOURCE-LISTS-KEPT", "nothing is read again while no source changed") {
	std::map<int32_t, Source> sources;
	sources[5].Resize(SONAR, 80);
	SourceLists lists;
	lists.Refresh(sources);
	sources[6].Resize(SONAR, 80);
	lists.Refresh(sources);
	KT1_CHECK(lists.Sonar().size() == 1);
	lists.Old();
	lists.Refresh(sources);
	KT1_CHECK(lists.Sonar().size() == 2);
}
