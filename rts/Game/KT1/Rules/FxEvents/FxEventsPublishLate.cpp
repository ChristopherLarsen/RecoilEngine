/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the publisher's step with KT1FxLate on (FxEventsPublish.h). The values are read at the step's end as without
// it, on all threads where they may be; what is left out of the step is filling the draw side's tables, which a picture does
// (Settle, through SnapshotBoard::Find) for the last two steps only. Synced code, outputs only.

#include <algorithm>

#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/FxEvents/FxEventsPublish.h"
#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/Threading/ThreadPool.h"

namespace KT1::Fx {

namespace {

namespace CoreFx = Core::Fx;

constexpr int CHECK_REPORT = 100;     // DESIGN: steps between two lines of the check that say it runs

uint32_t SerialAt(const std::vector<uint32_t>& serials, int id) {
	return (id >= 0 && id < static_cast<int>(serials.size())) ? serials[id] : 0u;
}

bool Same(const CoreFx::TrackSample& a, const CoreFx::TrackSample& b) {
	return a.feet == b.feet && std::equal(std::begin(a.footX), std::end(a.footX), b.footX) && std::equal(std::begin(a.footZ), std::end(a.footZ), b.footZ);
}

} // namespace

Publisher::~Publisher() { SnapshotBoard::Get().DropSettle(this); }

// the draw side is about to read
void Publisher::Settle() {
	if (!unitRows.Held()) return;     // every step with rows has unit rows
	unitRows.Settle(units);
	buildRows.Settle(builds);
	boardingRows.Settle(boarding);
	trackRows.Settle(tracks);
	muzzleRows.Settle(muzzles);
	contrailRows.Settle(contrails);
	shotRows.Settle(shots);
}

// KT1 hot
void Publisher::UnitsLate(int step) {
	const auto& list = unitHandler.GetActiveUnits();
	const int count = static_cast<int>(list.size());
	auto& rows = unitRows.Open(step, list.size());
	unitMore.resize(list.size());
	if (count > 0) Fakes::Is(list[0]);     // the first question of a game reads the defs
	for_mt_chunk(0, count, [&](const int i) {
		const CUnit& u = *list[i];
		auto& row = rows[i];
		row.id = -1;
		unitMore[i] = 0;
		unitPlace[u.id] = i;
		if (Fakes::Is(&u)) return;
		const CoreFx::UnitNeed need = NeedOf(u);
		row.id = u.id;
		row.serial = SerialAt(unitSerial, u.id);
		row.value = SampleOf(u, need, false);
		unitMore[i] = need.field != CoreFx::AmbientKind::None || need.builder || need.extractor || need.legs > 0 || need.charged || need.contrail
			|| (row.value.flags & CoreFx::UnitFlag::Carried) != 0;
	}, Core::Move::LISTEN_CHUNK);
	IntelCoverageApi::Sonars(sonars);     // few units have one: asked here, not of every unit
	for (const int32_t id : sonars) {
		if (id < 0 || id >= static_cast<int32_t>(unitPlace.size())) continue;
		const int32_t at = unitPlace[id];
		if (at >= 0 && at < count && rows[at].id == id && IntelCoverageApi::SonarWorks(id)) rows[at].value.flags |= CoreFx::UnitFlag::SonarWorks;
	}
	buildRows.Open(step, 0);
	boardingRows.Open(step, 0);
	muzzleRows.Open(step, 0);
	contrailRows.Open(step, 0);
	legged.clear();
	for (int i = 0; i < count; ++i) {
		if (unitMore[i] == 0) continue;
		const CUnit& u = *list[i];
		const CoreFx::UnitNeed need = NeedOf(u);
		AddRuleFlags(u, need, rows[i].value);
		if (need.builder) Build(u, need, step);
		if ((rows[i].value.flags & CoreFx::UnitFlag::Carried) != 0) Boarding(u);
		if (need.legs > 0) {
			FindFeet(u);
			legged.push_back(&u);
		}
		if (need.charged) Muzzle(u);
		if (need.contrail) Contrail(u);
	}
	auto& feet = trackRows.Open(step, legged.size());
	for_mt_chunk(0, static_cast<int>(legged.size()), [&](const int i) {
		const CUnit& u = *legged[i];
		feet[i] = {u.id, unitSerial[u.id], TrackOf(u)};
	}, Core::Move::LISTEN_CHUNK);
}

// KT1 hot
void Publisher::ShotsLate(int step, const CoreFx::WorldQuery& world) {
	const auto& list = projectileHandler.GetActiveProjectiles(true);
	auto& rows = shotRows.Open(step, list.size());
	for_mt_chunk(0, static_cast<int>(list.size()), [&](const int i) {
		const CProjectile& p = *list[i];
		auto& row = rows[i];
		row.id = -1;
		if (p.weapon || p.piece) row = {p.id, SerialAt(shotSerial, p.id), ShotOf(p, step, world)};
	}, Core::Move::LISTEN_CHUNK);
}

// KT1FxLate 2: every row of this step against the value the step would have put
void Publisher::CheckLate(int step, const CoreFx::WorldQuery& world) {
	int bad = 0, checked = 0;
	const auto& list = unitHandler.GetActiveUnits();
	size_t walkers = 0;
	for (size_t i = 0; i < list.size(); ++i) {
		const CUnit& u = *list[i];
		const auto& row = unitRows.Last()[i];
		++checked;
		if (Fakes::Is(&u)) { bad += row.id != -1; continue; }
		const CoreFx::UnitNeed need = NeedOf(u);
		CoreFx::UnitFxSample want = SampleOf(u, need);
		AddRuleFlags(u, need, want);
		bool same = row.id == u.id && row.serial == SerialAt(unitSerial, u.id) && row.value == want;
		if (need.legs > 0) {
			const auto& feet = trackRows.Last();
			same = same && walkers < feet.size() && feet[walkers].id == u.id && Same(feet[walkers].value, TrackOf(u));
			++walkers;
		}
		if (same) continue;
		if (++bad == 1) LOG_L(L_ERROR, "[KT1FxLate] MISMATCH unit f=%d unit=%d", step, u.id);
	}
	bad += walkers != trackRows.Last().size();
	const auto& flying = projectileHandler.GetActiveProjectiles(true);
	for (size_t i = 0; i < flying.size(); ++i) {
		const CProjectile& p = *flying[i];
		const auto& row = shotRows.Last()[i];
		if (!p.weapon && !p.piece) { bad += row.id != -1; continue; }
		++checked;
		if (row.id == p.id && row.serial == SerialAt(shotSerial, p.id) && row.value == ShotOf(p, step, world)) continue;
		if (++bad == 1) LOG_L(L_ERROR, "[KT1FxLate] MISMATCH shot f=%d shot=%d", step, p.id);
	}
	if (bad > 0 || step % CHECK_REPORT == 0) LOG("[KT1FxLate] f=%d checked=%d bad=%d", step, checked, bad);
}

} // namespace KT1::Fx
