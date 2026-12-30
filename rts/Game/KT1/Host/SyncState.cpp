/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: native synced state in the sync checksum. See SyncState.h.

#include "SyncState.h"

#include "Check.h"
#include "StepCosts.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/SimHost/EngineSync.h"
#include "Game/KT1/Core/SimHost/Ordered.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Threading/ThreadPool.h"
#ifdef SYNCCHECK
#include "System/Sync/SyncChecker.h"
#endif

namespace KT1 {
namespace {

struct Column {
	SyncState::Writer writer;
	uint32_t hash = 0;
};

Core::SimHost::Ordered<Column> columns;

// Engine-owned synced state, fed every step whether or not a system registered a column (recheck 01-005):
// ASSERT_SYNCED compiles away without SYNCDEBUG, so this is the release build's only RNG check; nothing else feeds
// the team economy (stored, storage, income, pull, expense, share, sent, received) to the checksum.
uint32_t rngHash = 0;
uint32_t economyHash = 0;
uint32_t unitsHash = 0;

bool Words() { return Core::Move::Light(Core::Move::LIGHT_HASH); }

void Feed(uint32_t hash) {
#ifdef SYNCCHECK
	CSyncChecker::Sync(hash);
#else
	(void)hash;
#endif
}

// PARITY: 01-005. SysHash is optional diagnostics. Feed the real checksum even when it is off.
// The slot table gives stable ID order without sorting or allocating each step.
uint32_t HashEngineUnits() {
	if (Words()) {   // blocks of ids on all threads, then their hashes in block order
		static std::vector<uint32_t> blocks;
		const int ids = static_cast<int>(unitHandler.MaxUnits());
		blocks.assign(Core::SimHost::HashBlocks(ids), 0);
		for_mt(0, static_cast<int>(blocks.size()), [ids](const int b) {
			blocks[b] = Core::SimHost::HashUnitBlock(b, ids, [](int id) { return unitHandler.GetUnit(id); });
		});
		Core::SimHost::StateHash h(true);
		for (const uint32_t b : blocks) h.Add(b);
		return h.Get();
	}
	Core::SimHost::StateHash h(Words());
	const unsigned count = unitHandler.MaxUnits();
	for (unsigned id = 0; id < count; ++id) {
		if (const CUnit* u = unitHandler.GetUnit(id))
			Core::SimHost::HashUnit(h, *u);
	}
	return h.Get();
}

uint32_t HashEngineRng() {
	decltype(gsRNG.GetGenState()) state = 0, sequence = 0, initSeed = 0, lastSeed = 0;
	gsRNG.GetFullState(state, sequence, initSeed, lastSeed);
	Core::SimHost::StateHash h(Words());
	Core::SimHost::HashRng(h, state, sequence);
	return h.Get();
}

// One hash over every team in id order: a few dozen floats a team, cheap at 10 Hz.
uint32_t HashEngineEconomy() {
	Core::SimHost::StateHash h(Words());
	for (int a = 0; a < teamHandler.ActiveTeams(); ++a) {
		const CTeam* t = teamHandler.Team(a);
		Core::SimHost::HashEconomy<SResourcePack>(h, a, {
			&t->res, &t->resStorage, &t->resCut,
			&t->resPull, &t->resPrevPull, &t->resIncome, &t->resPrevIncome, &t->resExpense, &t->resPrevExpense,
			&t->resShare, &t->resExcessThisFrame, &t->resDelayedShare,
			&t->resSent, &t->resPrevSent, &t->resReceived, &t->resPrevReceived, &t->resPrevExcess,
		});
	}
	return h.Get();
}

} // namespace

void SyncState::Add(const char* system, const char* column, Writer writer) {
	if (Check::InCheck(system)) return;   // shadow state: not part of sync in check mode
	columns.Add(0, std::string(system) + "/" + column, Column{std::move(writer), 0});
}

void SyncState::Close() {
	const StepCosts::Slice t(StepCosts::SPHash);
	for (auto& item : columns) {
		Core::SimHost::StateHash h(Words());
		item.value.writer(h);
		item.value.hash = h.Get();
		Feed(item.value.hash);
	}
	rngHash = HashEngineRng();
	Feed(rngHash);
	economyHash = HashEngineEconomy();
	Feed(economyHash);
	unitsHash = HashEngineUnits();
	Feed(unitsHash);
}

void SyncState::ForEachHash(const std::function<void(const std::string&, uint32_t)>& fn) {
	for (const auto& item : columns) fn(item.name, item.value.hash);
	fn("Engine/economy", economyHash);
	fn("Engine/rng", rngHash);
	fn("Engine/units", unitsHash);
}

void SyncState::Reset() {
	columns.Clear();
	rngHash = 0;
	economyHash = 0;
	unitsHash = 0;
}

} // namespace KT1
