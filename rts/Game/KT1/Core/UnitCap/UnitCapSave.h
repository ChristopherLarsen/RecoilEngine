/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// H06: keep the cap's bookkeeping and pending producer orders. The engine already saves team rules params and queues.

#ifndef KT1_UNIT_CAP_SAVE_H
#define KT1_UNIT_CAP_SAVE_H

#include "UnitCapCore.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::UnitCap {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: 2: a row for each refused order of a producer; 3: cap costs (15-092)

inline void Save(const Cap& cap, bool initialized, Registry::Writer& out) {
	out.Bool(initialized);
	out.I32(cap.gaia);
	out.Bool(cap.enforced);
	out.Bool(cap.strict);
	out.Bool(cap.commonMode);
	out.Bool(cap.bypass);
	out.I32(cap.lastRestoreUnit);
	out.I32(cap.lastRestoreFrame);
	out.U32(static_cast<uint32_t>(cap.exempt.size()));
	for (int32_t def : cap.exempt) out.I32(def);
	out.U32(static_cast<uint32_t>(cap.costMilli.size()));
	for (const auto& [def, m] : cap.costMilli) { out.I32(def); out.I32(m); }
	out.U32(static_cast<uint32_t>(cap.cap.size()));
	for (const auto& [team, value] : cap.cap) { out.I32(team); out.F32(value); }
	out.U32(static_cast<uint32_t>(cap.counted.size()));
	for (const auto& [unit, team] : cap.counted) {
		const auto mi = cap.unitMilli.find(unit);
		out.I32(unit); out.I32(team); out.I32(mi == cap.unitMilli.end() ? UNIT_COST : mi->second);
	}
	out.U32(static_cast<uint32_t>(cap.count.size()));
	for (const auto& [team, value] : cap.count) { out.I32(team); out.I32(value); }
	uint32_t rows = 0;
	for (const auto& [unit, list] : cap.waiting) rows += static_cast<uint32_t>(list.size());
	out.U32(rows);
	for (const auto& [unit, list] : cap.waiting) for (const Wait& w : list) {
		out.I32(unit); out.I32(w.def); out.Bool(w.hasPos);
		out.F32(w.x); out.F32(w.y); out.F32(w.z);
		out.I32(w.facing); out.I32(w.n); out.Bool(w.restored);
		out.I32(w.since); out.I32(w.restoredAt);
	}
}

inline bool Load(Cap& dest, bool& initialized, Registry::Reader& in, int32_t teams, int32_t units, int32_t defs) {
	Cap cap;
	const bool ready = in.Bool();
	cap.gaia = in.I32();
	cap.enforced = in.Bool();
	cap.strict = in.Bool();
	cap.commonMode = in.Bool();
	cap.bypass = in.Bool();
	cap.lastRestoreUnit = in.I32();
	cap.lastRestoreFrame = in.I32();
	const auto teamOk = [teams](int32_t id) { return id >= 0 && id < teams; };
	const auto unitOk = [units](int32_t id) { return id >= 0 && id < units; };
	const auto defOk = [defs](int32_t id) { return id > 0 && id <= defs; };
	if ((cap.gaia != NO_GAIA && !teamOk(cap.gaia)) || (cap.lastRestoreUnit != -1 && !unitOk(cap.lastRestoreUnit))) return false;

	uint32_t n = in.U32();
	if (!in.Fits(n, sizeof(int32_t))) return false;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t def = in.I32();
		if (!defOk(def) || !cap.exempt.insert(def).second) return false;
	}
	n = in.U32();
	if (!in.Fits(n, 2 * sizeof(int32_t))) return false;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t def = in.I32(), m = in.I32();
		if (!defOk(def) || m < 0 || !cap.costMilli.emplace(def, m).second) return false;
	}
	n = in.U32();
	if (!in.Fits(n, sizeof(int32_t) + sizeof(float))) return false;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t team = in.I32();
		const N amount = in.F32();
		if (!teamOk(team) || std::isnan(amount) || !cap.cap.emplace(team, amount).second) return false;
	}
	n = in.U32();
	if (!in.Fits(n, 3 * sizeof(int32_t))) return false;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t unit = in.I32(), team = in.I32(), m = in.I32();
		if (!unitOk(unit) || !teamOk(team) || m < 0 || !cap.counted.emplace(unit, team).second) return false;
		cap.unitMilli.emplace(unit, m);
	}
	n = in.U32();
	if (!in.Fits(n, 2 * sizeof(int32_t))) return false;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t team = in.I32(), value = in.I32();
		if (!teamOk(team) || value < 0 || !cap.count.emplace(team, value).second) return false;
	}
	n = in.U32();
	constexpr size_t waitBytes = 6 * sizeof(int32_t) + 3 * sizeof(float) + 2 * sizeof(uint8_t);  // DESIGN: Wait row above
	if (!in.Fits(n, waitBytes)) return false;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t unit = in.I32();
		Wait w;
		w.def = in.I32(); w.hasPos = in.Bool();
		w.x = in.F32(); w.y = in.F32(); w.z = in.F32();
		w.facing = in.I32(); w.n = in.I32(); w.restored = in.Bool();
		w.since = in.I32(); w.restoredAt = in.I32();
		if (!unitOk(unit) || !defOk(w.def) || w.n <= 0) return false;
		std::vector<Wait>& list = cap.waiting[unit];
		for (const Wait& r : list) if (r.SameOrder(w)) return false;
		list.push_back(w);
	}
	if (!in.Ok() || !in.AtEnd()) return false;
	dest = std::move(cap);
	initialized = ready;
	return true;
}

} // namespace KT1::Core::UnitCap

#endif
