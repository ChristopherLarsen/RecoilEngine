/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComCarriers.h.

#include "SupComCarriers.h"

#include <algorithm>
#include <cstdint>

#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

CONFIG(bool, SupComCarrierCheck).defaultValue(false).description("supcom: compare the carrier list with the full walk every frame and log differences (PERF-REVIEW-C C-3 check mode)");

namespace {
	std::vector<uint64_t> seq(MAX_UNITS, 0);   // insertion number by unit id
	std::vector<uint8_t> in(MAX_UNITS, 0);     // 1: in carriers
	std::vector<CUnit*> carriers;              // unordered
	std::vector<CUnit*> ordered;               // scratch, activeUnits order
	uint64_t counter = 0;
	bool stale = true;

	bool CheckOn() { static const bool on = configHandler->GetBool("SupComCarrierCheck"); return on; }

	void Remove(const CUnit* u) {
		if (!in[u->id])
			return;
		in[u->id] = 0;
		const auto it = std::find(carriers.begin(), carriers.end(), u);
		if (it != carriers.end()) {
			*it = carriers.back();
			carriers.pop_back();
		}
	}

	void Rebuild(const std::vector<CUnit*>& activeUnits) {
		std::fill(in.begin(), in.end(), 0);
		carriers.clear();
		counter = 0;
		for (CUnit* u: activeUnits) {
			seq[u->id] = ++counter;
			if (!u->transportedUnits.empty()) {
				in[u->id] = 1;
				carriers.push_back(u);
			}
		}
		stale = false;
	}
}

void SupComCarriers::Added(const CUnit* u)
{
	if (stale)
		return; // the rebuild numbers every unit
	seq[u->id] = ++counter; // membership is left to Changed (an id is out of the list once Deleted ran)
}

void SupComCarriers::Changed(CUnit* u)
{
	if (stale)
		return;
	if (u->transportedUnits.empty()) {
		Remove(u);
	} else if (!in[u->id]) {
		in[u->id] = 1;
		carriers.push_back(u);
	}
}

void SupComCarriers::Deleted(const CUnit* u)
{
	if (!stale)
		Remove(u);
}

void SupComCarriers::Stale() { stale = true; }

const std::vector<CUnit*>& SupComCarriers::InOrder(const std::vector<CUnit*>& activeUnits)
{
	if (stale)
		Rebuild(activeUnits);

	ordered.assign(carriers.begin(), carriers.end());
	std::sort(ordered.begin(), ordered.end(), [](const CUnit* a, const CUnit* b) { return seq[a->id] < seq[b->id]; });

	if (CheckOn()) {
		std::vector<CUnit*> full;
		for (CUnit* u: activeUnits) {
			if (!u->transportedUnits.empty())
				full.push_back(u);
		}
		if (full != ordered)
			LOG_L(L_WARNING, "[SupComCarriers] mismatch: %u carriers by the full walk, %u in the list", unsigned(full.size()), unsigned(ordered.size()));
	}

	return ordered;
}
