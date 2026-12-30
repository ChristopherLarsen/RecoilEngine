/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include <cmath>

#include "Projectile.h"
#include "ProjectileHandler.h"
#include "ProjectileMemPool.h"
#include "Game/GlobalUnsynced.h"
#include "Game/TraceRay.h"
#include "Map/Ground.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/GroundFlash.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Misc/CollisionHandler.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Rendering/Env/NanoParticles/NanoParticleSystem.h"
#include "Rendering/Env/Particles/Classes/NanoProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Game/KT1/Core/Projectiles/ProjectileSave.h"
#include "Game/KT1/Draw/FxCommon/FxRate.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Core/Move/CrowdCache.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Projectiles/ShotsAhead.h" // KT1 hook: shot test cost
#include "Game/KT1/Core/Projectiles/SweptHit.h" // KT1 hook: earliest swept hit (07-042)
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/PlasmaRepulser.h"
#include "System/Config/ConfigHandler.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "System/Cpp11Compat.hpp"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"
#include "Rendering/Env/Particles/Classes/SupComRibbonProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "System/Threading/ThreadPool.h"

#include "System/Misc/TracyDefs.h"


// reserve 5% of maxNanoParticles for important stuff such as capture and reclaim other teams' units
#define NORMAL_NANO_PRIO 0.95f
#define HIGH_NANO_PRIO 1.0f

// spread of an emission that did not come with a spread radius of its own
static constexpr float NANO_SPRAY_JITTER = 0.15f;
// elmos per frame a legacy nano projectile covers
static constexpr float NANO_PROJECTILE_SPEED = KT1::Fx::Speed(3.0f);   // KT1: elmos a step


CONFIG(int, MaxParticles).defaultValue(10000).headlessValue(0).minimumValue(0);
CONFIG(int, MaxNanoParticles).defaultValue(2000).headlessValue(0).minimumValue(0);


CR_BIND(CProjectileHandler, )
CR_REG_METADATA(CProjectileHandler, (
	CR_MEMBER(projectiles),
	CR_MEMBER_UN(flyingPieces),
	CR_MEMBER_UN(groundFlashes),
	CR_IGNORED(steppedEffects),
	CR_IGNORED(steppedFlashes),
	CR_MEMBER_UN(resortFlyingPieces),

	CR_MEMBER(maxParticles),
	CR_MEMBER(maxNanoParticles),
	CR_MEMBER(currentNanoParticles),
	CR_MEMBER_UN(frameCurrentParticles),
	CR_MEMBER_UN(frameProjectileCounts)
))



// note: stores all ExpGenSpawnable types, not just projectiles
ProjMemPool projMemPool;

CProjectileHandler projectileHandler;



void CProjectileHandler::Init()
{
	RECOIL_DETAILED_TRACY_ZONE;
	currentNanoParticles = 0;
	frameCurrentParticles = 0;
	frameProjectileCounts[false] = 0;
	frameProjectileCounts[ true] = 0;
	steppedEffects = 0;
	steppedFlashes = 0;

	resortFlyingPieces.fill(false);

	maxParticles     = configHandler->GetInt("MaxParticles");
	maxNanoParticles = configHandler->GetInt("MaxNanoParticles");

	projMemPool.clear();
	projMemPool.reserve(1024);

	for (int modelType = 0; modelType < MODELTYPE_CNT; ++modelType) {
		flyingPieces[modelType].clear();
		flyingPieces[modelType].reserve(1000);
	}

	projectiles[true ].SeedFreeKeys(0, 1 << 14, true); //seed only synced free ids.
	projectiles[false].reserve(static_cast<size_t>(maxParticles) * 2);

	CExpGenSpawnable::InitSpawnables();

	// register ConfigNotify()
	configHandler->NotifyOnChange(this, {"MaxParticles", "MaxNanoParticles"});
}

void CProjectileHandler::Kill()
{
	RECOIL_DETAILED_TRACY_ZONE;
	configHandler->RemoveObserver(this);

	{
		// synced first, to avoid callback crashes
		for (CProjectile* p: projectiles[true])
			projMemPool.free(p);

		projectiles[true].clear();
	}

	{
		for (CProjectile* p: projectiles[false])
			projMemPool.free(p);

		projectiles[false].clear();
	}

	{
		for (CGroundFlash* gf: groundFlashes)
			projMemPool.free(gf);

		groundFlashes.clear();
	}

	{
		for (auto& fpc: flyingPieces) {
			fpc.clear();
		}
	}

	CCollisionHandler::PrintStats();
}


void CProjectileHandler::ConfigNotify(const std::string& key, const std::string& value)
{
	RECOIL_DETAILED_TRACY_ZONE;
	maxParticles     = configHandler->GetInt("MaxParticles");
	maxNanoParticles = configHandler->GetInt("MaxNanoParticles");

	projectiles[false].reserve(static_cast<size_t>(maxParticles) * 2);
}


static void MAPPOS_SANITY_CHECK(const float3 v)
{
	RECOIL_DETAILED_TRACY_ZONE;
	v.AssertNaNs();
	assert(v.x >= -(float3::maxxpos * 16.0f));
	assert(v.x <=  (float3::maxxpos * 16.0f));
	assert(v.z >= -(float3::maxzpos * 16.0f));
	assert(v.z <=  (float3::maxzpos * 16.0f));
	assert(v.y >= -MAX_PROJECTILE_HEIGHT);
	assert(v.y <=  MAX_PROJECTILE_HEIGHT);
}

template<bool synced>
void CProjectileHandler::UpdateProjectilesImpl()
{
	SCOPED_TIMER("Sim::Projectiles::Update");
	const KT1::StepCosts::Slice cost(synced ? KT1::StepCosts::SPMove : KT1::StepCosts::SPEffects);

	auto& pc = projectiles[synced];
	// WARNING:
	//   we can't use iterators here because ProjectileCreated
	//   and ProjectileDestroyed events may add new projectiles
	//   to the container!
	for (size_t i = 0; i < pc.size(); /*no-op*/) {
		CProjectile* p = pc[i];

		assert(p != nullptr);
		assert(p->synced == synced);
#ifdef USING_CREG
		assert(p->synced == !!(p->GetClass()->flags & creg::CF_Synced));
#endif

		// (delayed) creation for projectiles added after CheckCollisions()
		if (p->createMe)
			CreateProjectile(p);

		// deletion (FIXME: move outside of loop)
		if (p->deleteMe) {
			DestroyProjectile(p);
			continue;
		}

		// neither
		++i;
	}

	// WARNING: same as above but for p->Update()
	if constexpr (synced) {

		SCOPED_TIMER("Sim::Projectiles::UpdateSyncedST");
		for (size_t i = 0; i < pc.size(); ++i) {
			CProjectile* p = pc[i];
			assert(p != nullptr);

			MAPPOS_SANITY_CHECK(p->pos);
			p->PreUpdate();
			p->Update();
			if (p->weapon) CSupComRibbonProjectile::OnWeaponUpdate(static_cast<CWeaponProjectile*>(p)); // supcom: ribbon trails (draw only)
			quadField.MovedProjectile(p);

			MAPPOS_SANITY_CHECK(p->pos);
		}
	}
	else {
		SCOPED_TIMER("Sim::Projectiles::UpdateUnsyncedMT");
		steppedEffects = pc.size(); // KT1: one that a spawner adds meanwhile has its first step in StepNewEffects
		StepEffects(0, steppedEffects);
	}
}

void CProjectileHandler::StepEffects(size_t from, size_t to)
{
	auto& pc = projectiles[false];
	for_mt_chunk(from, to, [&pc](int i) {
		CProjectile* p = pc[i];
		assert(p != nullptr);

		MAPPOS_SANITY_CHECK(p->pos);
		p->PreUpdate();
		p->Update();
		MAPPOS_SANITY_CHECK(p->pos);
	});
}

// KT1 hook
void CProjectileHandler::StepNewEffects()
{
	if constexpr (KT1::Fx::STOCK) return;   // drawn as its last step left it: nothing until its first
	using KT1::Fx::Rate::StepNew;
	StepNew(steppedEffects, [this] { return projectiles[false].size(); }, [this](size_t from, size_t to) { StepEffects(from, to); });
	// one that ends in this step is still drawn in it; Update removes it
	StepNew(steppedFlashes, [this] { return groundFlashes.size(); }, [this](size_t from, size_t to) {
		for (size_t i = from; i < to; ++i) groundFlashes[i]->Update();
	});
}


template<class T>
static void UPDATE_PTR_CONTAINER(T& cont) {
	if (cont.empty())
		return;

#ifndef NDEBUG
	const size_t origSize = cont.size();
#endif
	size_t size = cont.size();

	for (size_t i = 0; i < size; /*no-op*/) {
		CGroundFlash*& gf = cont[i];

		if (!gf->Update()) {
			projMemPool.free(gf);
			gf = cont[size -= 1];
			continue;
		}

		++i;
	}

	// WARNING:
	//   check if the vector was enlarged while iterating, in
	//   which case we will have missed updating newest items
	assert(cont.size() == origSize);

	cont.erase(cont.begin() + size, cont.end());
}

template<class T>
static void UPDATE_REF_CONTAINER(T& cont) {
	if (cont.empty())
		return;

#ifndef NDEBUG
	const size_t origSize = cont.size();
#endif
	size_t size = cont.size();

	for (size_t i = 0; i < size; /*no-op*/) {
		auto& p = cont[i];

		if (!p.Update()) {
			p = std::move(cont[size -= 1]);
			continue;
		}

		++i;
	}

	// WARNING: see UPDATE_PTR_CONTAINER
	assert(cont.size() == origSize);

	cont.erase(cont.begin() + size, cont.end());
}



void CProjectileHandler::CreateProjectile(CProjectile* p)
{
	RECOIL_DETAILED_TRACY_ZONE;
	p->createMe = false;

	if (p->synced || PH_UNSYNCED_PROJECTILE_EVENTS == 1)
	{
		const KT1::StepCosts::Outer t(KT1::StepCosts::SPShotNew);
		eventHandler.ProjectileCreated(p, p->GetAllyteamID());
	}

	eventHandler.RenderProjectileCreated(p);
}

void CProjectileHandler::RenderLoadedProjectiles()
{
	for (const bool synced: {false, true}) {
		KT1::Core::Projectiles::RestoreDrawEntries(projectiles[synced], [](CProjectile* p) {
			eventHandler.RenderProjectileCreated(p);
		});
	}
	steppedEffects = projectiles[false].size();
	steppedFlashes = groundFlashes.size();
}

void CProjectileHandler::DestroyProjectile(CProjectile* p)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(!p->createMe);

	eventHandler.RenderProjectileDestroyed(p);

	if (p->synced) {
		//modelUniformsStorage.DelObject(p);

		{ const KT1::StepCosts::Outer t(KT1::StepCosts::SPShotEnd); eventHandler.ProjectileDestroyed(p, p->GetAllyteamID()); }

		projectiles[true].Del(p->id);

		ASSERT_SYNCED(p->pos);
		ASSERT_SYNCED(p->id);
	} else {
	#if (PH_UNSYNCED_PROJECTILE_EVENTS == 1)
		eventHandler.ProjectileDestroyed(p, p->GetAllyteamID());
	#endif
		projectiles[false].Del(p->id);
	}

	projMemPool.free(p);
}

uint32_t CProjectileHandler::UnsyncedRandInt(uint32_t N) { return guRNG.NextInt(N); }
uint32_t CProjectileHandler::SyncedRandInt  (uint32_t N) { return gsRNG.NextInt(N); }

void CProjectileHandler::Update()
{
	{
		SCOPED_TIMER("Sim::Projectiles");

		// check if any projectiles have collided since the previous update
		{ const KT1::StepCosts::Slice t(KT1::StepCosts::SPHits); CheckCollisions(); }
		UpdateProjectiles();

		const KT1::StepCosts::Slice t(KT1::StepCosts::SPEffects); // flashes and pieces; the particles add theirs in UpdateProjectilesImpl
		UPDATE_PTR_CONTAINER(groundFlashes);
		steppedFlashes = groundFlashes.size(); // KT1

		// flying pieces; sort these every now and then
		for (int modelType = 0; modelType < MODELTYPE_CNT; ++modelType) {
			auto& fpc = flyingPieces[modelType];

			UPDATE_REF_CONTAINER(fpc);

			if (resortFlyingPieces[modelType]) {
				std::stable_sort(fpc.begin(), fpc.end());
			}
		}
	}

	// precache part of particles count calculation that else becomes very heavy
	{
		ZoneScopedNC("ProjectileHandler::CountParticles", tracy::Color::Goldenrod);
		frameCurrentParticles = 0;

		for (const CProjectile* p : projectiles[true]) {
			frameCurrentParticles += p->GetProjectilesCount();
		}
		for (const CProjectile* p : projectiles[false]) {
			frameCurrentParticles += p->GetProjectilesCount();
		}

		frameProjectileCounts[true] = projectiles[true].size();
		frameProjectileCounts[false] = projectiles[false].size();
	}
}

void CProjectileHandler::AddProjectile(CProjectile* p)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// already initialized?
	assert(p->id < 0);
	assert(p->createMe);

	if (p->synced)
		p->id = static_cast<int>(projectiles[true ].Add(p, rngFuncs[true]));
	else
		p->id = static_cast<int>(projectiles[false].Add(p)); //don't bother with shuffling unsynced ids 

	if (p->synced) {
		ASSERT_SYNCED(freeIDs.size());
		ASSERT_SYNCED(p->id);
	}

	CreateProjectile(p);
}




static bool CheckProjectileCollisionFlags(const CProjectile* p, const CUnit* u)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const unsigned int collFlags = p->GetCollisionFlags() * p->weapon;

	// only weapon-projectiles can have non-zero flags
	if (collFlags == 0)
		return true;

	// disregard everything else when this bit is set
	// (ground and feature flags are tested elsewhere)
	if ((collFlags & Collision::NONONTARGETS) != 0)
		return (static_cast<const CWeaponProjectile*>(p)->GetTargetObject() == u);

	if ((collFlags & Collision::NOCLOAKED) != 0 && u->IsCloaked())
		return false;
	if ((collFlags & Collision::NONEUTRALS) != 0 && u->IsNeutral())
		return false;

	if ((collFlags & Collision::NOFIREBASES) != 0) {
		const CUnit* owner = p->owner();
		const CUnit* trans = (owner != nullptr)? owner->GetTransporter(): nullptr;

		// check if the unit being collided with is occupied by p's owner
		if (u == trans && trans->unitDef->isFirePlatform)
			return false;
	}

	if (teamHandler.IsValidAllyTeam(p->GetAllyteamID())) {
		const bool noFriendsBit = ((collFlags & Collision::NOFRIENDLIES) != 0);
		const bool noEnemiesBit = ((collFlags & Collision::NOENEMIES   ) != 0);
		const bool friendlyFire = teamHandler.AlliedAllyTeams(p->GetAllyteamID(), u->allyteam);

		if (noFriendsBit && friendlyFire)
			return false;
		if (noEnemiesBit && !friendlyFire)
			return false;
	}

	return true;
}


// KT1 hook (07-042): the per-weapon surface gates, as in the Projectiles rule's Spec (default on, as
// before; a def turns one off with collide_surface / collide_entity / destroy_on_water = "0")
struct HitGates {
	bool collideSurface = true;
	bool collideEntity = true;
	bool destroyOnWater = true;
};

static HitGates SweptGatesOf(const CProjectile* p)
{
	HitGates gates;
	if (p == nullptr || !p->weapon)
		return gates;
	const WeaponDef* wdef = static_cast<const CWeaponProjectile*>(p)->GetWeaponDef();
	if (wdef == nullptr)
		return gates;
	gates.collideSurface = wdef->kt1CollideSurface;
	gates.collideEntity = wdef->kt1CollideEntity;
	gates.destroyOnWater = wdef->kt1DestroyOnWater;
	return gates;
}

// the hit's distance along the segment (0 when the segment starts inside the volume), elmos
static float HitDistAlong(const CollisionQuery& cq, const float3& ppos0, const float3& dirUnit)
{
	if (cq.InsideHit())
		return 0.0f;
	return std::max(0.0f, (cq.GetHitPos() - ppos0).dot(dirUnit));
}

// KT1 hook (air-end-1221): Collision(), and a weapon shot's effect knows that it met the ground or water
static void CollideWithSurface(CProjectile* p)
{
	if (p->weapon)
		static_cast<CWeaponProjectile*>(p)->CollideWithSurface();
	else
		p->Collision();
}

// fires one recorded hit the way the checks fired it inline before: a temporary move to the hit
// position, the collision, and (for units and features) a move back to the segment start; surface
// hits keep the hit position, as the ground check left it
static void FireHitCandidate(CProjectile* p, const ProjectileHitCandidate& cand, const float3& ppos0, bool synced)
{
	switch (cand.kind) {
		case ProjectileHitKind::Unit: {
			if (cand.hitPiece != nullptr)
				cand.unit->SetLastHitPiece(cand.hitPiece, gs->frameNum, p->synced);
			if (!cand.inside) {
				p->SetPosition(cand.hitPos);
				p->Collision(cand.unit);
				p->SetPosition(ppos0);
			} else {
				p->Collision(cand.unit);
			}
		} break;
		case ProjectileHitKind::Feature: {
			if (cand.hitPiece != nullptr)
				cand.feature->SetLastHitPiece(cand.hitPiece, gs->frameNum, p->synced);
			if (!cand.inside) {
				p->SetPosition(cand.hitPos);
				p->Collision(cand.feature);
				p->SetPosition(ppos0);
			} else {
				p->Collision(cand.feature);
			}
		} break;
		case ProjectileHitKind::Ground: {
			float3 hitPos = cand.hitPos;
			if (p->blockPreciseCol || p->speed.w <= 0.0f)
				hitPos.y = CGround::GetHeightReal(hitPos.x, hitPos.z, synced);
			p->SetPosition(hitPos);
			CollideWithSurface(p);
		} break;
		case ProjectileHitKind::Water: {
			p->SetPosition(cand.hitPos);
			CollideWithSurface(p);
		} break;
		case ProjectileHitKind::Shield: {
			// resolved by the caller, which probes the shield exactly once; kept for completeness
			cand.repulser->IncomingProjectile(static_cast<CWeaponProjectile*>(p), cand.hitPos);
		} break;
	}
}


void CProjectileHandler::CheckUnitCollisions(
	CProjectile* p,
	std::vector<CUnit*>& tempUnits,
	const float3 ppos0,
	const float3 ppos1,
	std::vector<ProjectileHitCandidate>& hits
) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!p->checkCol)
		return;
	if (!SweptGatesOf(p).collideEntity)
		return;

	const float3 segDir = ppos1 - ppos0;
	const float segLen = segDir.Length();
	const float3 dirUnit = (segLen > 0.0f) ? segDir / segLen : ZeroVector;

	CollisionQuery cq;

	// no early-out (07-042): every struck unit is recorded; the earliest along the segment wins
	for (CUnit* unit: tempUnits) {
		assert(unit != nullptr);

		// if this unit fired this projectile, always ignore
		if (unit == p->owner())
			continue;
		// the pass corridor clears this bit on the units it passes (CMB-016 R1): they stay skipped
		if (!unit->HasCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES))
			continue;

		if (!CheckProjectileCollisionFlags(p, unit))
			continue;

		if (CCollisionHandler::DetectHit(unit, unit->GetTransformMatrix(true), ppos0, ppos1, &cq)) {
			ProjectileHitCandidate cand;
			cand.kind = ProjectileHitKind::Unit;
			cand.dist = HitDistAlong(cq, ppos0, dirUnit);
			cand.hitPos = cq.GetHitPos();
			cand.unit = unit;
			cand.hitPiece = cq.GetHitPiece();
			cand.inside = cq.InsideHit();
			hits.push_back(cand);
		}
	}
}

void CProjectileHandler::CheckFeatureCollisions(
	CProjectile* p,
	std::vector<CFeature*>& tempFeatures,
	const float3 ppos0,
	const float3 ppos1,
	std::vector<ProjectileHitCandidate>& hits
) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!p->checkCol)
		return;
	if (!SweptGatesOf(p).collideEntity)
		return;

	if ((p->GetCollisionFlags() & Collision::NOFEATURES) != 0)
		return;

	const float3 segDir = ppos1 - ppos0;
	const float segLen = segDir.Length();
	const float3 dirUnit = (segLen > 0.0f) ? segDir / segLen : ZeroVector;

	CollisionQuery cq;

	// no early-out (07-042): every struck feature is recorded; the earliest along the segment wins
	for (CFeature* feature: tempFeatures) {
		assert(feature != nullptr);

		if (!feature->HasCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES))
			continue;

		if (CCollisionHandler::DetectHit(feature, feature->GetTransformMatrix(true), ppos0, ppos1, &cq)) {
			ProjectileHitCandidate cand;
			cand.kind = ProjectileHitKind::Feature;
			cand.dist = HitDistAlong(cq, ppos0, dirUnit);
			cand.hitPos = cq.GetHitPos();
			cand.feature = feature;
			cand.hitPiece = cq.GetHitPiece();
			cand.inside = cq.InsideHit();
			hits.push_back(cand);
		}
	}
}


void CProjectileHandler::CheckShieldCollisions(
	CProjectile* p,
	std::vector<CPlasmaRepulser*>& tempRepulsers,
	const float3 ppos0,
	const float3 ppos1,
	std::vector<ProjectileHitCandidate>& hits
) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!p->checkCol)
		return;
	// skip unsynced and non-weapon projectiles
	if (!p->weapon)
		return;

	CWeaponProjectile* wpro = static_cast<CWeaponProjectile*>(p);
	const WeaponDef* wdef = wpro->GetWeaponDef();

	const unsigned int interceptType = wdef->interceptedByShieldType;
	const unsigned int projAllyTeam = p->GetAllyteamID();

	// bail early
	if (interceptType == 0)
		return;

	const float3 segDir = ppos1 - ppos0;
	const float segLen = segDir.Length();
	const float3 dirUnit = (segLen > 0.0f) ? segDir / segLen : ZeroVector;

	CollisionQuery cq;

	// a candidate only (07-042): IncomingProjectile acts on the shield (power, repulse), so it is
	// probed exactly once, by the caller, and only when this shield is the earliest hit
	for (CPlasmaRepulser* repulser: tempRepulsers) {
		assert(repulser != nullptr);

		if (!repulser->CanIntercept(interceptType, projAllyTeam))
			continue;

		// we sometimes get false inside hits due to the movement of the shield
		// a very hacky solution is to nudge the start of the intersecting ray
		// back (proportional to how far the shield moved last frame) so as to
		// increase its length.
		// it's not 100% accurate so there's a bit of a FIXME here to do a real
		// solution (keep track in the projectile which shields it's in)
		const float3 rpvec  = ppos0 - ppos1;
		const float3 rppos0 = ppos0 + rpvec * repulser->GetDeltaDist();
		const float3 cvpos  = repulser->weaponMuzzlePos - repulser->owner->relMidPos;

		// shield volumes are always spherical, transform directly
		// (CollisionHandler will cancel out the relmidpos offset)
		if (!CCollisionHandler::DetectHit(repulser->owner, &repulser->collisionVolume, CMatrix44f{cvpos}, rppos0, ppos1, &cq))
			continue;

		if (cq.InsideHit() && repulser->IgnoreInteriorHit(wpro))
			continue;

		ProjectileHitCandidate cand;
		cand.kind = ProjectileHitKind::Shield;
		cand.dist = HitDistAlong(cq, ppos0, dirUnit);
		cand.hitPos = cq.GetHitPos();
		cand.repulser = repulser;
		cand.inside = cq.InsideHit();
		hits.push_back(cand);
	}
}

// KT1: how far around a shot the things are gathered that its move can touch
static float GatherReach(const CProjectile* p, const float3& move)
{
	return std::max(p->speed.w, move.Length()) * (1.0f + KT1::Core::Projectiles::SEGMENT_EXTEND_FRAC) + KT1::Core::Projectiles::SHORT_SPHERE_ELMOS + p->radius;
}

// KT1: the shots that meet nothing this step, found on all threads before the turns (Core/Projectiles/ShotsAhead.h)
namespace {
struct ShotAhead {
	const CProjectile* shot = nullptr;   // null: test it in its turn
	float3 pos, move;
	float reach = 0.0f;
	// what is near it, in the lists of the thread that looked; thread -1: nothing near, nothing met
	int thread = -1;
	std::array<uint32_t, 2> units{}, features{}, repulsers{};
};
std::vector<ShotAhead> shotsAhead;

struct NearLists {
	std::vector<CUnit*> units;
	std::vector<CFeature*> features;
	std::vector<CPlasmaRepulser*> repulsers;
	void Clear() { units.clear(); features.clear(); repulsers.clear(); }
};
std::array<NearLists, ThreadPool::MAX_THREADS> nearLists;
int stLists = 0, stListsWrong = 0;
int stShots = 0, stAhead = 0, stWrong = 0;   // check mode's counts

bool AheadHolds(const ShotAhead& a, const CProjectile* p, const float3& move)
{
	return a.shot == p && a.pos.same(p->pos) && a.move.same(move) && a.reach == GatherReach(p, move)
		&& !KT1::Core::Projectiles::placedNear.Any(a.pos.x, a.pos.z, a.reach);
}

// check mode: the lists found ahead against a look in the shot's turn, which is what the turn then uses
void CheckNearLists(const CProjectile* p, float reach, std::vector<CUnit*>& units, std::vector<CFeature*>& features, std::vector<CPlasmaRepulser*>& repulsers)
{
	static NearLists now;
	now.Clear();
	quadField.GetUnitsAndFeaturesColVol(p->pos, reach, now.units, now.features, &now.repulsers);
	stLists++;
	if (now.units == units && now.features == features && now.repulsers == repulsers)
		return;
	stListsWrong++;
	LOG_L(L_ERROR, "[KT1Light] MISMATCH near lists f=%d shot=%d units %d/%d wrecks %d/%d shields %d/%d", gs->frameNum, p->id,
		int(units.size()), int(now.units.size()), int(features.size()), int(now.features.size()), int(repulsers.size()), int(now.repulsers.size()));
	units = now.units;
	features = now.features;
	repulsers = now.repulsers;
}
} // namespace

void CProjectileHandler::FindShotsAhead()
{
	const auto& shots = projectiles[true];
	shotsAhead.assign(shots.size(), {});
	const bool lists = KT1::Core::Move::Light(KT1::Core::Move::LIGHT_NEAR);
	if (lists) {
		for (NearLists& l : nearLists) l.Clear();
	}
	for_mt_chunk(0, int(shots.size()), [&](const int i) {
		const CProjectile* p = shots[i];
		if (!p->checkCol || p->deleteMe)
			return;
		const float3 move = p->NextMove();
		const float reach = GatherReach(p, move);
		if (lists) {
			const int thread = ThreadPool::GetThreadNum();
			NearLists& l = nearLists[thread];
			ShotAhead a{p, p->pos, move, reach, thread};
			a.units[0] = l.units.size(); a.features[0] = l.features.size(); a.repulsers[0] = l.repulsers.size();
			quadField.ListNearColVol(p->pos, reach, l.units, l.features, l.repulsers);
			a.units[1] = l.units.size(); a.features[1] = l.features.size(); a.repulsers[1] = l.repulsers.size();
			if (a.units[0] != a.units[1] || a.features[0] != a.features[1] || a.repulsers[0] != a.repulsers[1]) {
				shotsAhead[i] = a;
				return;
			}
		} else if (!quadField.NothingNearColVol(p->pos, reach)) {
			return;
		}
		static thread_local std::vector<ProjectileHitCandidate> ground;
		ground.clear();
		CheckGroundCollisions(shots[i], p->pos, p->pos + move, true, ground);
		if (ground.empty())
			shotsAhead[i] = {p, p->pos, move, reach};
	}, KT1::Core::Move::LISTEN_CHUNK);
}

void CProjectileHandler::CheckUnitFeatureCollisions(bool synced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const bool ahead = synced && KT1::Core::Move::ListensAhead(KT1::Core::Move::LISTEN_SHOTS, projectiles[true].size());
	const bool checks = ahead && KT1::Core::Move::ListenChecks();
	const uint32_t terrain = KT1::Core::Move::terrainVersion;
	if (ahead) {
		const KT1::StepCosts::Slice t(KT1::StepCosts::PHGather);
		FindShotsAhead();
		KT1::Core::Projectiles::placedNear.Begin();
	}

	static std::vector<CUnit*> tempUnits;
	static std::vector<CFeature*> tempFeatures;
	static std::vector<CPlasmaRepulser*> tempRepulsers;
	static std::vector<ProjectileHitCandidate> hits;

	//can't use iterators here, because instructions inside the loop modify projectiles[synced]
	for (size_t i = 0; i < projectiles[synced].size(); ++i) {
		CProjectile* p = projectiles[synced][i];

		if (!p->checkCol) continue;
		if ( p->deleteMe) continue;

		const float3 ppos0 = p->pos;
		const float3 move = p->NextMove(); // KT1 mean-move: the way it goes this step
		const float3 ppos1 = p->pos + move;
		const bool known = ahead && i < shotsAhead.size() && AheadHolds(shotsAhead[i], p, move);
		const bool misses = known && shotsAhead[i].thread < 0 && terrain == KT1::Core::Move::terrainVersion;
		const bool listed = known && shotsAhead[i].thread >= 0 && KT1::Core::Projectiles::placedNear.ListsHold();
		if (misses && !checks)
			continue;
		// const float3 ppos1 = p->pos + p->dir * (p->speed.w + p->radius);

		// DS-000010: units and features take the original's stretched segment (1.05% each end; a 1.05 mu
		// sphere on a short move); ground, water and shields keep the exact move
		KT1::Core::Projectiles::V3 e0, e1;
		KT1::Core::Projectiles::EntitySegment({ppos0.x, ppos0.y, ppos0.z}, {move.x, move.y, move.z}, e0, e1);
		const float3 epos0{e0.x, e0.y, e0.z};
		const float3 epos1{e1.x, e1.y, e1.z};
		{
			const KT1::StepCosts::Slice t(KT1::StepCosts::PHGather);
			if (listed) {
				const ShotAhead& a = shotsAhead[i];
				const NearLists& l = nearLists[a.thread];
				tempUnits.assign(l.units.begin() + a.units[0], l.units.begin() + a.units[1]);
				tempFeatures.assign(l.features.begin() + a.features[0], l.features.begin() + a.features[1]);
				tempRepulsers.assign(l.repulsers.begin() + a.repulsers[0], l.repulsers.begin() + a.repulsers[1]);
			} else {
				quadField.GetUnitsAndFeaturesColVol(p->pos, GatherReach(p, move), tempUnits, tempFeatures, &tempRepulsers);
			}
		}
		if (listed && KT1::Core::Move::Light(KT1::Core::Move::LIGHT_CHECK))
			CheckNearLists(p, GatherReach(p, move), tempUnits, tempFeatures, tempRepulsers);

		const bool nothingNear = tempUnits.empty() && tempFeatures.empty() && tempRepulsers.empty();

		// record every hit on the segment, in the incumbent order the original stamps them
		// (water, terrain, then entities; ties keep the incumbent), across all four checks
		hits.clear();
		{ const KT1::StepCosts::Slice t(KT1::StepCosts::PHGround); CheckGroundCollisions(p, ppos0, ppos1, synced, hits); }
		{ const KT1::StepCosts::Slice t(KT1::StepCosts::PHShields); CheckShieldCollisions(p, tempRepulsers, ppos0, ppos1, hits); tempRepulsers.clear(); }
		{ const KT1::StepCosts::Slice t(KT1::StepCosts::PHUnits); CheckUnitCollisions(p, tempUnits, epos0, epos1, hits); tempUnits.clear(); }
		{ const KT1::StepCosts::Slice t(KT1::StepCosts::PHWrecks); CheckFeatureCollisions(p, tempFeatures, epos0, epos1, hits); tempFeatures.clear(); }

		if (checks) {
			stShots++;
			stAhead += misses;
			if (misses && !(nothingNear && hits.empty())) {
				stWrong++;
				LOG_L(L_ERROR, "[KT1Crowd] MISMATCH shots ahead f=%d shot=%d near=%d hits=%d", gs->frameNum, p->id, int(!nothingNear), int(hits.size()));
			}
		}

		// fire only the earliest hit (07-042); a shield that does not act (vetoed, or too weak to
		// absorb or repulse) leaves the projectile flying, so the next earliest is considered
		const KT1::StepCosts::Slice t(KT1::StepCosts::PHStrike, !hits.empty());
		while (!hits.empty()) {
			const int win = KT1::Core::Projectiles::EarliestHit(hits);
			if (win < 0)
				break;

			const ProjectileHitCandidate cand = hits[win];
			if (cand.kind == ProjectileHitKind::Shield) {
				CWeaponProjectile* wpro = static_cast<CWeaponProjectile*>(p);
				const float3 oldSpeed = p->speed;
				const float3 oldDir = p->dir;
				const bool destroyed = cand.repulser->IncomingProjectile(wpro, cand.hitPos);
				if (destroyed || !p->checkCol || p->deleteMe)
					break;
				// repulsed: some projectiles only steer (dir) instead of changing speed
				if ((p->speed - oldSpeed).SqLength() > 0.0f || (p->dir - oldDir).SqLength() > 0.0f)
					break; // the shield acted
				hits.erase(hits.begin() + win);
				continue;
			}

			FireHitCandidate(p, cand, ppos0, synced);
			break;
		}
		hits.clear();
	}

	if (ahead)
		KT1::Core::Projectiles::placedNear.End();
	constexpr int REPORT_EVERY = 10 * GAME_SPEED;   // DESIGN: a test's line
	if (ahead && KT1::Core::Move::Light(KT1::Core::Move::LIGHT_CHECK) && gs->frameNum % REPORT_EVERY == 0)
		LOG("[KT1Light] near lists f=%d %s: %d of %d differ", gs->frameNum, (stListsWrong == 0)? "all the same": "DIFFERENT", stListsWrong, stLists);
	if (checks && gs->frameNum % REPORT_EVERY == 0)
		LOG("[ShotAhead] f=%d %s: %d of %d shots differ, %d shots left to their turn", gs->frameNum, (stWrong == 0)? "all the same": "DIFFERENT", stWrong, stAhead, stShots - stAhead);
}

void CProjectileHandler::CheckGroundCollisions(
	CProjectile* p,
	const float3 ppos0,
	const float3 ppos1,
	bool synced,
	std::vector<ProjectileHitCandidate>& hits
) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!p->checkCol)
		return;

	const HitGates gates = SweptGatesOf(p);
	if (!gates.collideSurface)
		return;

	// NOTE:
	//   if <p> is a MissileProjectile and does not have
	//   selfExplode set, tbis will cause it to never be
	//   removed (!)
	if (p->GetCollisionFlags() & Collision::NOGROUND)
		return;

	// don't collide with ground yet if last update scheduled a bounce
	if (p->weapon && static_cast<const CWeaponProjectile*>(p)->HasScheduledBounce())
		return;

	// NOTE:
	//   don't add p->radius to the segment (nor to groundHeight), or most (esp. modelled)
	//   projectiles will collide with the ground one or more frames too early
	const float3 segDir = ppos1 - ppos0;
	const float segLen = segDir.Length();
	const float3 dirUnit = (segLen > 0.0f) ? segDir / segLen : ZeroVector;

	// the water crossing first (the incumbent stamp): a crossing in either direction destroys,
	// unless the weapon ignores water or must not destroy on it
	if (gates.destroyOnWater && !p->ignoreWater) {
		const float waterY = CGround::GetWaterLevel(ppos0.x, ppos0.z, synced);
		float waterDist = CGround::LinePlaneCol(ppos0, dirUnit, segLen, waterY);
		if (!(waterDist >= 0.0f && waterDist <= segLen)) {
			// leaving the water (or a parallel graze) is no LinePlaneCol hit: test the crossing
			waterDist = KT1::Core::Projectiles::WaterCrossDist(
				KT1::Core::Projectiles::V3{ppos0.x, ppos0.y, ppos0.z},
				KT1::Core::Projectiles::V3{ppos1.x, ppos1.y, ppos1.z}, waterY);
		}
		if (waterDist >= 0.0f && waterDist <= segLen) {
			ProjectileHitCandidate cand;
			cand.kind = ProjectileHitKind::Water;
			cand.dist = waterDist;
			cand.hitPos = ppos0 + dirUnit * waterDist;
			hits.push_back(cand);
		}
	}

	// the terrain line-test along the whole segment, even when the endpoint is still above the
	// ground (a ridge crossing the segment mid-flight is a hit, not a tunnel)
	const float groundDist = CGround::LineGroundCol(ppos0, ppos1, synced);
	if (groundDist >= 0.0f && std::isfinite(groundDist)) {
		const float dist = (segLen > 0.0f) ? std::clamp(groundDist, 0.0f, segLen) : 0.0f;
		ProjectileHitCandidate cand;
		cand.kind = ProjectileHitKind::Ground;
		cand.dist = dist;
		cand.hitPos = ppos0 + dirUnit * dist;
		hits.push_back(cand);
	}
}

void CProjectileHandler::CheckCollisions()
{
	SCOPED_TIMER("Sim::Projectiles::Collisions");

	// both passes record on the same segment and fire the earliest hit only (07-042)
	CheckUnitFeatureCollisions(true ); // changes simulation state
	CheckUnitFeatureCollisions(false); // does not change simulation state
}



void CProjectileHandler::AddFlyingPiece(
	int modelType,
	const S3DModelPiece* piece,
	const CMatrix44f& m,
	const float3 pos,
	const float3 speed,
	const float2 pieceParams,
	const int2 renderParams
) {
	RECOIL_DETAILED_TRACY_ZONE;
	flyingPieces[modelType].emplace_back(piece, m, pos, speed, pieceParams, renderParams);
	resortFlyingPieces[modelType] = true;
}


void CProjectileHandler::AddNanoParticle(
	const float3 startPos,
	const float3 endPos,
	const UnitDef* unitDef,
	int teamNum,
	bool highPriority
) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!AllowNanoParticleSpawn(highPriority))
		return;
	if (!unitDef->showNanoSpray)
		return;

	float3 dif = endPos - startPos;
	const float l = fastmath::apxsqrt2(dif.SqLength());

	dif /= l;

	if (NanoParticles::system.Enabled()) {
		NanoParticles::system.SpawnSpray(startPos, dif, l, NANO_SPRAY_JITTER, GetNanoParticleColor(unitDef, teamNum), teamNum, unitDef->buildSpeed, false);
		return;
	}

	// KT1: called once a step, so a step at another rate than 30 makes as many as its frames did, each as far on its way
	for (int i = 0; i < KT1::Fx::Rate::FramesAStep(GAME_SPEED); ++i) {
		const float3 along = dif + (guRNG.NextVector() * NANO_SPRAY_JITTER);

		projMemPool.alloc<CNanoProjectile>(startPos + along * i, KT1::Fx::Speed(along), int(KT1::Fx::Steps(l)), GetNanoParticleColor(unitDef, teamNum));
	}
}

bool CProjectileHandler::AllowNanoParticleSpawn(bool highPriority) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// the standalone effect budgets its own spawns; see NanoParticles::System::AllowSpawn
	if (NanoParticles::system.Enabled())
		return NanoParticles::system.AllowSpawn(highPriority);

	const float priority = mix(NORMAL_NANO_PRIO, HIGH_NANO_PRIO, highPriority);
	const float emitProb = 1.0f - GetNanoParticleSaturation(priority);

	return (emitProb >= guRNG.NextFloat());
}

SColor CProjectileHandler::GetNanoParticleColor(const UnitDef* unitDef, int teamNum)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const     float3 udColor = unitDef->nanoColor;
	constexpr float  udAlpha = 20 / 256.0f; // denom=255 is not constexpr-able

	const     uint8_t* tColor = (teamHandler.Team(teamNum))->color;
	constexpr uint8_t  tAlpha = udAlpha * 256;

	const SColor colors[2] = {
		{udColor.r, udColor.g, udColor.b, udAlpha},
		{tColor[0], tColor[1], tColor[2],  tAlpha},
	};

	return colors[globalRendering->teamNanospray];
}

void CProjectileHandler::AddNanoParticle(
	const float3 startPos,
	const float3 endPos,
	const UnitDef* unitDef,
	int teamNum,
	float radius,
	bool inverse,
	bool highPriority,
	const NanoParticles::SpawnParams& spawnParams
) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!AllowNanoParticleSpawn(highPriority))
		return;
	if (!unitDef->showNanoSpray)
		return;

	float3 dif = endPos - startPos;
	const float len = fastmath::apxsqrt2(dif.SqLength());
	const float jitterFraction = radius / len;

	dif /= len;

	if (NanoParticles::system.Enabled()) {
		NanoParticles::system.SpawnSpray(startPos, dif, len, jitterFraction, GetNanoParticleColor(unitDef, teamNum), teamNum, unitDef->buildSpeed, inverse, spawnParams);
		return;
	}

	const SColor color = GetNanoParticleColor(unitDef, teamNum);

	for (int i = 0; i < KT1::Fx::Rate::FramesAStep(GAME_SPEED); ++i) {   // KT1: as above
		const float3 along = dif + (guRNG.NextVector() * jitterFraction);
		const float gone = NANO_PROJECTILE_SPEED * i / KT1::Fx::FRAMES;

		if (!inverse) {
			projMemPool.alloc<CNanoProjectile>(startPos + along * gone, along * NANO_PROJECTILE_SPEED, int(len / NANO_PROJECTILE_SPEED), color);
		} else {
			projMemPool.alloc<CNanoProjectile>(startPos + along * (len - gone), -along * NANO_PROJECTILE_SPEED, int(len / NANO_PROJECTILE_SPEED), color);
		}
	}
}

float CProjectileHandler::GetParticleSaturation(bool randomized) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int curParticles = GetCurrentParticles();

	// use the random mult to weaken the max limit a little
	// so the chance is better spread when being close to the limit
	// i.e. when there are rockets that spam CEGs this gives smaller CEGs still a chance
	const float total = std::max(1.0f, maxParticles * 1.0f);
	const float fract = curParticles / total;
	const float rmult = 1.0f + (int(randomized) * 0.3f * guRNG.NextFloat());

	return (fract * rmult);
}

int CProjectileHandler::GetCurrentParticles() const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// use precached part of particles count calculation that else becomes very heavy
	// example where it matters: (in ZK) /cheat /give 20 armraven -> shoot ground
	for (size_t i = frameProjectileCounts[true], e = projectiles[true].size(); i < e; ++i) {
		frameCurrentParticles += projectiles[true][i]->GetProjectilesCount();
	}
	frameProjectileCounts[true ] = projectiles[true ].size();

	for (size_t i = frameProjectileCounts[false], e = projectiles[false].size(); i < e; ++i) {
		frameCurrentParticles += projectiles[false][i]->GetProjectilesCount();
	}
	frameProjectileCounts[false] = projectiles[false].size();

	int partCount = frameCurrentParticles;
	for (const auto& c: flyingPieces) {
		for (const auto& fp: c) {
			partCount += fp.GetDrawCallCount();
		}
	}
	partCount += groundFlashes.size();
	return partCount;
}

