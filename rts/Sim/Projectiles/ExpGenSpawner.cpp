/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "ExpGenSpawner.h"

#include "ExpGenSpawnableMemberInfo.h"
#include "ExplosionGenerator.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Draw/FxCommon/FxRate.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Projectiles/RepeatPlan.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Misc/TracyDefs.h"

CR_BIND_DERIVED(CExpGenSpawner, CProjectile, )
CR_REG_METADATA(CExpGenSpawner,
(
	CR_MEMBER_BEGINFLAG(CM_Config),
		CR_MEMBER(delay),
		CR_MEMBER(damage),
		CR_IGNORED(explosionGenerator),
		CR_MEMBER(repeats),
		CR_MEMBER(repeatFrames),
		CR_MEMBER(circle),
		CR_MEMBER(circleUp),
		CR_MEMBER(repeatRandom),
	CR_MEMBER_ENDFLAG(CM_Config),
	CR_MEMBER(struck),
	CR_MEMBER(cause),
	CR_MEMBER(madeUnseen),
	CR_MEMBER(repeatSeed),
	CR_MEMBER(repeatsMade),
	CR_MEMBER(repeatAge),
	CR_SERIALIZER(Serialize)
))


CExpGenSpawner::CExpGenSpawner() : CProjectile()
{
	RECOIL_DETAILED_TRACY_ZONE;
	checkCol = false;
	deleteMe = false;
}

void CExpGenSpawner::Serialize(creg::ISerializer* s) {
	RECOIL_DETAILED_TRACY_ZONE;
	int generatorID;

	if (s->IsWriting())
		generatorID = explosionGenerator->GetGeneratorID();

	s->SerializeInt(&generatorID, sizeof(generatorID));

	if (s->IsWriting())
		return;

	// NOTE:
	//   projectiles are serialized, but ExplosionGeneratorHandler itself is not
	//   as such generator-id can be invalid when this spawner gets deserialized
	//   (if additional generators were loaded at runtime before game was saved)
	explosionGenerator = explGenHandler.GetGenerator(generatorID);
}

void CExpGenSpawner::SetHitEnd(KT1::Core::Projectiles::HitEnd end)
{
	struck = static_cast<unsigned char>(end.struck);
	cause = static_cast<unsigned char>(end.cause);
}

void CExpGenSpawner::FramesToSteps()
{
	CProjectile::FramesToSteps();
	delay = KT1::Fx::Rate::WaitSteps(delay, GAME_SPEED);
	repeatFrames = KT1::Core::Rate::Of30(repeatFrames, GAME_SPEED);
}

void CExpGenSpawner::Init(const CUnit* owner, const float3& offset)
{
	RECOIL_DETAILED_TRACY_ZONE;
	CProjectile::Init(owner, offset);

	// KT1 hook: Update runs on many threads, so the one random draw is here; an ordinary spawner draws none
	if (repeats > 1)
		repeatSeed = static_cast<unsigned int>(guRNG.NextInt());
}

void CExpGenSpawner::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (repeats > 1) {
		if ((delay--) <= 0)
			PlayRepeats();
		return;
	}
	if ((deleteMe |= ((delay--) <= 0)))
		Play(pos, dir);
}

// KT1 hook
void CExpGenSpawner::PlayRepeats()
{
	using namespace KT1::Core::Projectiles;
	static RepeatBudget budget;   // of all spawners, guarded by CProjectile::mut

	const RepeatPlan plan = {repeats, repeatFrames, circle, circleUp, repeatRandom, repeatSeed};
	int copies = RepeatsDue(plan, repeatsMade, repeatAge);
	if (copies > 0) {
		std::lock_guard<spring::mutex> lock(CProjectile::mut);
		copies = budget.Take(gs->frameNum, copies, GAME_SPEED);
	}
	for (; copies > 0; --copies) {
		const RepeatCopy c = RepeatCopyOf(plan, repeatsMade++);
		Play(pos + float3(c.x, 0.0f, c.z), c.turned ? float3(c.dirX, c.dirY, c.dirZ) : dir);
	}
	deleteMe |= RepeatOver(plan, repeatsMade, ++repeatAge, GAME_SPEED);
}

void CExpGenSpawner::Play(const float3& at, const float3& along)
{
	ExplosionHitObject hitObject;
	hitObject = static_cast<KT1::Core::Projectiles::Struck>(struck);
	hitObject = static_cast<KT1::Core::Projectiles::EndCause>(cause);
	const CCustomExplosionGenerator::MadeUnseen unseen(madeUnseen);
	explosionGenerator->Explosion(
		at,
		along,
		damage,
		0.0f,
		0.0f,
		owner(),
		hitObject,
		true
	);
}


bool CExpGenSpawner::GetMemberInfo(SExpGenSpawnableMemberInfo& memberInfo)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (CProjectile::GetMemberInfo(memberInfo))
		return true;

	CHECK_MEMBER_INFO_INT  (CExpGenSpawner, delay );
	CHECK_MEMBER_INFO_FLOAT(CExpGenSpawner, damage);
	CHECK_MEMBER_INFO_INT  (CExpGenSpawner, repeats);   // KT1 hook
	CHECK_MEMBER_INFO_INT  (CExpGenSpawner, repeatFrames);
	CHECK_MEMBER_INFO_FLOAT(CExpGenSpawner, circle);
	CHECK_MEMBER_INFO_FLOAT(CExpGenSpawner, circleUp);
	CHECK_MEMBER_INFO_FLOAT(CExpGenSpawner, repeatRandom);
	// TODO: much nicer to load cegID directly via LoadGeneratorID callback
	CHECK_MEMBER_INFO_PTR  (CExpGenSpawner, explosionGenerator, explGenHandler.LoadGenerator);

	return false;
}
