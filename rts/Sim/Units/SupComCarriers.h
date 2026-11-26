/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
/* SupCom (PERF-REVIEW-C C-3, 2026-11-25): the units that carry at least one transportee, so
 * CUnitHandler::UpdatePostAnimation walks only them instead of every active unit (for a unit that carries nothing,
 * CUnit::UpdateTransportees does nothing). The walk keeps the active-unit order: activeUnits is in insertion order
 * (push_back in InsertActiveUnit, order-keeping erase in DeleteUnit), and each unit gets an insertion number when it is
 * added, so the carriers sorted by that number are in activeUnits order. A load or a new game marks the list stale; it is
 * then rebuilt once from activeUnits. Config SupComCarrierCheck (default false) also runs the full walk's selection each
 * frame and logs any difference ([SupComCarriers] mismatch). Included only by Unit.cpp and UnitHandler.cpp. */
#ifndef SUPCOM_CARRIERS_H
#define SUPCOM_CARRIERS_H

#include <vector>

class CUnit;

namespace SupComCarriers {
	/// CUnitHandler::InsertActiveUnit, after the push_back
	void Added(const CUnit* u);
	/// after every change of u->transportedUnits (attach, detach, transportee killed, release)
	void Changed(CUnit* u);
	/// CUnitHandler::DeleteUnit, before the unit is freed
	void Deleted(const CUnit* u);
	/// a load (CUnit::PostLoad) or a new game (CUnitHandler::Init): rebuild from activeUnits at the next walk
	void Stale();
	/// the carriers in activeUnits order (rebuilt from activeUnits when stale)
	const std::vector<CUnit*>& InOrder(const std::vector<CUnit*>& activeUnits);
}

#endif
