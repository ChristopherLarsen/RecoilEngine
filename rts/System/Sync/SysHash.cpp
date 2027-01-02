/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 per-system sync hashes (NEW-ENGINE-PLAN S3). See SysHash.h.

#include "SysHash.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/SimHost/EngineSync.h"
#include "Game/KT1/Host/SyncState.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/SupComIntFacts.h"
#include "Lua/SupComIntIndex.h"
#include "Lua/SupComTargeting.h"
#include "Map/MapDamage.h"
#include "Sim/Ecs/Helper.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/SmoothHeightMesh.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

CONFIG(float, SysHashPeriodS).defaultValue(0.0f).minimumValue(0.0f)
	.description("KT1: log [SYSHASH] per-system sync hashes every this many seconds (0 = off); also keeps a ring of the last frames for the desync dump");
CONFIG(int, SaveHashFrom).defaultValue(0).minimumValue(0)
	.description("KT1: with SaveHashTo, log a hash of each part of the save ([SAVEHASH]) at every step from this one on, and at each save and load (0 = off)");
CONFIG(int, SaveHashTo).defaultValue(0).minimumValue(0)
	.description("KT1: the last step of SaveHashFrom's range");
CONFIG(std::string, SaveHashDump).defaultValue("")
	.description("KT1: with SaveHashFrom, an existing folder that gets the bytes of SaveHashParts as <step>-<step|saved|loaded>-<part>.bin, to compare two runs field by field (empty = off)");
CONFIG(std::string, SaveHashParts).defaultValue("Economy,IntelFacts,Shields,@IntIndex,@Units")
	.description("KT1: the parts SaveHashDump writes, with commas between them");

namespace {
	constexpr int RING = 32; // frames kept for the desync dump (3.2 s at 10 Hz)

	struct Hasher {
		uint64_t h = 1469598103934665603ull; // FNV-1a 64
		void Bytes(const void* p, size_t n) {
			const auto* b = static_cast<const unsigned char*>(p);
			for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
		}
		template<typename T> void Add(const T& v) { Bytes(&v, sizeof(v)); }
		uint32_t Get() const { return uint32_t(h ^ (h >> 32)); }
	};

	struct FrameRec {
		int frame = -1;
		uint32_t units = 0, features = 0, projectiles = 0, teams = 0, rng = 0;
		std::vector<std::pair<int, uint32_t>> perUnit; // ascending unit id
	};

	std::array<FrameRec, RING> ring;
	int ringPos = 0;
	bool configRead = false;
	float periodS = 0.0f;

	void HashFrame(FrameRec& r, int frameNum) {
		r.frame = frameNum;
		r.perUnit.clear();

		{
			const std::vector<CUnit*>& units = unitHandler.GetActiveUnits();
			r.perUnit.reserve(units.size());
			for (const CUnit* u: units) {
				Hasher uh;
				uh.Add(u->id); uh.Add(u->team);
				uh.Add(u->pos.x); uh.Add(u->pos.y); uh.Add(u->pos.z);
				uh.Add(u->speed.x); uh.Add(u->speed.y); uh.Add(u->speed.z);
				uh.Add(u->frontdir.x); uh.Add(u->frontdir.y); uh.Add(u->frontdir.z);
				uh.Add(u->heading);
				uh.Add(u->health); uh.Add(u->buildProgress);
				r.perUnit.emplace_back(u->id, uh.Get());
			}
			std::sort(r.perUnit.begin(), r.perUnit.end());
			Hasher all;
			for (const auto& [id, h]: r.perUnit) { all.Add(id); all.Add(h); }
			r.units = all.Get();
		}
		{
			std::vector<int> ids(featureHandler.GetActiveFeatureIDs().begin(), featureHandler.GetActiveFeatureIDs().end());
			std::sort(ids.begin(), ids.end());
			Hasher fh;
			for (const int id: ids) {
				const CFeature* f = featureHandler.GetFeature(id);
				if (f == nullptr)
					continue;
				fh.Add(id);
				fh.Add(f->pos.x); fh.Add(f->pos.y); fh.Add(f->pos.z);
				fh.Add(f->health); fh.Add(f->reclaimLeft);
			}
			r.features = fh.Get();
		}
		{
			const auto& projs = projectileHandler.GetActiveProjectiles(true);
			std::vector<const CProjectile*> ps(projs.begin(), projs.end());
			std::sort(ps.begin(), ps.end(), [](const CProjectile* a, const CProjectile* b) { return a->id < b->id; });
			Hasher ph;
			for (const CProjectile* p: ps) {
				ph.Add(p->id);
				ph.Add(p->pos.x); ph.Add(p->pos.y); ph.Add(p->pos.z);
				ph.Add(p->speed.x); ph.Add(p->speed.y); ph.Add(p->speed.z);
			}
			r.projectiles = ph.Get();
		}
		{
			Hasher th;
			for (int a = 0; a < teamHandler.ActiveTeams(); ++a) {
				const CTeam* t = teamHandler.Team(a);
				for (const float v: t->res) th.Add(v);
				for (const float v: t->resStorage) th.Add(v);
				// recheck 01-005: the flows too, so an income/pull-only divergence at full storage shows
				for (const SResourcePack* p: {&t->resPull, &t->resIncome, &t->resExpense, &t->resShare, &t->resSent, &t->resReceived})
					for (const float v: *p) th.Add(v);
			}
			r.teams = th.Get();
		}
		{
			// recheck 01-005: the synced generator, so an RNG-only divergence shows here too
			decltype(gsRNG.GetGenState()) state = 0, sequence = 0, initSeed = 0, lastSeed = 0;
			gsRNG.GetFullState(state, sequence, initSeed, lastSeed);
			Hasher rh;
			rh.Add(state); rh.Add(sequence);
			r.rng = rh.Get();
		}
	}

	void LogRec(const FrameRec& r) {
		LOG("[SYSHASH] f=%d units=%08x features=%08x projectiles=%08x teams=%08x n=%u rng=%08x",
			r.frame, r.units, r.features, r.projectiles, r.teams, unsigned(r.perUnit.size()), r.rng);
	}
}

// A match that was loaded must hold, step for step, what the match it was saved from holds. Each part a save is made of is hashed by itself, so
// the first part that differs names where the load lost something, long before a unit moves another way. Three parts are not in the save as such
// but are what the rules read: sight, orders, guns
void KT1::SysHash::SaveHash(int frameNum, const char* when)
{
	static const int from = configHandler->GetInt("SaveHashFrom");
	static const int to = configHandler->GetInt("SaveHashTo");
	if (from <= 0 || (when == nullptr && (frameNum < from || frameNum > to)))
		return;

	std::ostringstream line;
	line << "[SAVEHASH] f=" << frameNum << " at=" << (when != nullptr ? when : "step") << std::hex;
	static const std::string dump = configHandler->GetString("SaveHashDump");
	static const std::string parts = "," + configHandler->GetString("SaveHashParts") + ",";
	const auto add = [&](const std::string& name, const std::string& bytes) {
		if (!dump.empty() && parts.find("," + name + ",") != std::string::npos) {
			std::ofstream out(dump + "/" + std::to_string(frameNum) + "-" + (when != nullptr ? when : "step") + "-" + name + ".bin", std::ios::binary);
			out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		}
		Hasher h;
		h.Bytes(bytes.data(), bytes.size());
		line << ' ' << name << '=' << h.Get();
	};
	const auto stream = [&add](const char* name, const auto& write) {
		std::stringstream out;
		write(out);
		add(name, out.str());
	};
	stream("@Moves", [](std::stringstream& out) { Sim::SaveComponents(out); });
	stream("@Paths", [](std::stringstream& out) { pathManager->SaveState(out); });
	stream("@Smooth", [](std::stringstream& out) { smoothGround.SaveState(out); });
	stream("@Craters", [](std::stringstream& out) { mapDamage->SaveState(out); });
	stream("@IntIndex", [](std::stringstream& out) { SupComIntIndex::SaveState(out); });
	stream("@IntFacts", [](std::stringstream& out) { SupComIntFacts::SaveState(out); });
	stream("@Targeting", [](std::stringstream& out) { SupComTargeting::SaveState(out); });
	line << " @Cells=" << quadField.OrderDigest();
	// what the economy and the intel ask of a unit itself
	stream("@Units", [](std::stringstream& out) {
		const auto put = [&out](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
		for (unsigned id = 0; id < unitHandler.MaxUnits(); ++id) {
			const CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr) continue;
			const int32_t flags = (u->activated ? 1 : 0) | (u->kt1Stored ? 2 : 0) | (u->beingBuilt ? 4 : 0) | (u->IsStunned() ? 8 : 0);
			put(int32_t(u->id)); put(int32_t(u->unitDef->id)); put(int32_t(u->team)); put(flags);
			put(int32_t(u->GetTransporter() != nullptr ? u->GetTransporter()->id : -1));
			put(float(u->buildProgress)); put(float(u->health)); put(int32_t(u->realLosRadius));
		}
	});

	Hasher order, sight, queues, guns;
	for (const CUnit* u: unitHandler.GetActiveUnits())
		order.Add(u->id);   // the list in its own order
	for (unsigned id = 0; id < unitHandler.MaxUnits(); ++id) {
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr)
			continue;
		sight.Add(u->id);
		for (int a = 0; a < teamHandler.ActiveAllyTeams(); ++a) sight.Add(u->losStatus[a]);
		sight.Add(u->IsNeutral()); sight.Add(u->IsStunned()); sight.Add(u->fireState);

		queues.Add(u->id);
		if (u->commandAI != nullptr) {
			for (const Command& c: u->commandAI->commandQue) {
				queues.Add(c.GetID()); queues.Add(c.GetTag()); queues.Add(c.GetOpts());
				for (unsigned p = 0; p < c.GetNumParams(); ++p) queues.Add(float(c.GetParam(p)));
			}
		}
		if (u->moveType != nullptr) {
			queues.Add(u->moveType->goalPos.x); queues.Add(u->moveType->goalPos.z);
			queues.Add(int(u->moveType->progressState)); queues.Add(u->moveType->GetMaxWantedSpeed());
		}
		const auto target = [&guns](const SWeaponTarget& t) {
			guns.Add(int(t.type)); guns.Add(t.isUserTarget); guns.Add(t.type == Target_Unit && t.unit != nullptr ? t.unit->id : -1);
		};
		guns.Add(u->id);
		target(u->curTarget);
		for (const CWeapon* w: u->weapons) {
			target(w->GetCurrentTarget());
			guns.Add(w->reloadStatus); guns.Add(w->nextSalvo); guns.Add(w->salvoLeft); guns.Add(w->angleGood);
			guns.Add(w->wantedDir.x); guns.Add(w->wantedDir.y); guns.Add(w->wantedDir.z);
		}
	}
	line << " @UnitOrder=" << order.Get() << " @Sight=" << sight.Get() << " @Orders=" << queues.Get() << " @Guns=" << guns.Get();
	KT1::Registry::ForEachChunk(add);
	LOG("%s", line.str().c_str());
}

void KT1::SysHash::Frame(int frameNum)
{
	SaveHash(frameNum);
	if (!configRead) {
		periodS = configHandler->GetFloat("SysHashPeriodS");
		configRead = true;
	}
	if (periodS <= 0.0f)
		return;

	FrameRec& r = ring[ringPos];
	ringPos = (ringPos + 1) % RING;
	HashFrame(r, frameNum);

	const int every = std::max(1, int(periodS * GAME_SPEED + 0.5f));
	if ((frameNum % every) == 0) {
		LogRec(r);
		// recheck 01-005: the sync checker's columns (Engine/rng, Engine/economy, registered ones) for sync_columns.py
		std::string line = KT1::Core::SimHost::SyncStateLineBegin(frameNum);
		KT1::SyncState::ForEachHash([&line](const std::string& c, uint32_t h) { KT1::Core::SimHost::SyncStateLineAdd(line, c, h); });
		LOG("%s", line.c_str());
	}
}

void KT1::SysHash::DumpRing(int desyncFrame)
{
	if (periodS <= 0.0f) {
		LOG("[SYSHASH] desync at f=%d: SysHashPeriodS is 0, no ring kept", desyncFrame);
		return;
	}
	LOG("[SYSHASH] desync at f=%d: ring of %d frames follows", desyncFrame, RING);
	for (int k = 0; k < RING; ++k) {
		const FrameRec& r = ring[(ringPos + k) % RING];
		if (r.frame < 0)
			continue;
		LogRec(r);
		for (const auto& [id, h]: r.perUnit)
			LOG("[SYSHASHU] f=%d id=%d h=%08x", r.frame, id, h);
	}
}
