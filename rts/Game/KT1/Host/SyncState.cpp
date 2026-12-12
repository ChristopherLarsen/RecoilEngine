/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: native synced state in the sync checksum. See SyncState.h.

#include "SyncState.h"

#include "Check.h"
#include "Game/KT1/Core/SimHost/EngineSync.h"
#include "Game/KT1/Core/SimHost/Ordered.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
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

void Feed(uint32_t hash) {
#ifdef SYNCCHECK
	CSyncChecker::Sync(hash);
#else
	(void)hash;
#endif
}

uint32_t HashEngineRng() {
	decltype(gsRNG.GetGenState()) state = 0, sequence = 0, initSeed = 0, lastSeed = 0;
	gsRNG.GetFullState(state, sequence, initSeed, lastSeed);
	Core::SimHost::StateHash h;
	Core::SimHost::HashRng(h, state, sequence);
	return h.Get();
}

// One hash over every team in id order: a few dozen floats a team, cheap at 10 Hz.
uint32_t HashEngineEconomy() {
	Core::SimHost::StateHash h;
	for (int a = 0; a < teamHandler.ActiveTeams(); ++a) {
		const CTeam* t = teamHandler.Team(a);
		Core::SimHost::HashEconomy<SResourcePack>(h, a, {
			&t->res, &t->resStorage,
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
	for (auto& item : columns) {
		Core::SimHost::StateHash h;
		item.value.writer(h);
		item.value.hash = h.Get();
		Feed(item.value.hash);
	}
	rngHash = HashEngineRng();
	Feed(rngHash);
	economyHash = HashEngineEconomy();
	Feed(economyHash);
}

void SyncState::ForEachHash(const std::function<void(const std::string&, uint32_t)>& fn) {
	for (const auto& item : columns) fn(item.name, item.value.hash);
	fn("Engine/economy", economyHash);
	fn("Engine/rng", rngHash);
}

void SyncState::Reset() {
	columns.Clear();
	rngHash = 0;
	economyHash = 0;
}

} // namespace KT1
