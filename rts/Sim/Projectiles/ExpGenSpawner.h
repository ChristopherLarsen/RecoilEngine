/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef EXP_GEN_SPAWNER_H
#define EXP_GEN_SPAWNER_H

#include "Projectile.h"

class IExplosionGenerator;

//! spawns a given explosion-generator after \<delay\> frames
class CExpGenSpawner : public CProjectile
{
	CR_DECLARE_DERIVED(CExpGenSpawner)
public:
	CExpGenSpawner();
	~CExpGenSpawner() {}
	void Serialize(creg::ISerializer* s);

	void Init(const CUnit* owner, const float3& offset) override;   // KT1 hook
	void Update() override;
	void FramesToSteps() override;   // KT1 hook
	void SetHitEnd(KT1::Core::Projectiles::HitEnd end) override;   // KT1 hook
	void SetMadeUnseen() override { madeUnseen = true; }   // KT1 hook

	int GetProjectilesCount() const override { return 0; }
	int FitRoom(int) override { return 0; }   // KT1 hook: no particle itself

	static bool GetMemberInfo(SExpGenSpawnableMemberInfo& memberInfo);

private:
	void Play(const float3& at, const float3& along);
	void PlayRepeats();   // KT1 hook

	int delay = 1;
	float damage = 0.0f;

	IExplosionGenerator* explosionGenerator = nullptr;

	// KT1 hook: a HitEnd, for the effect it starts
	unsigned char struck = 0;
	unsigned char cause = 0;
	bool madeUnseen = false;

	// KT1 hook: more than one repeat plays the effect that many times over repeatFrames, on a circle (Core RepeatPlan.h)
	int repeats = 1;
	int repeatFrames = 0;
	float circle = 0.0f;
	float circleUp = 0.0f;
	float repeatRandom = 0.0f;
	unsigned int repeatSeed = 0;
	int repeatsMade = 0;
	int repeatAge = 0;
};

#endif // EXP_GEN_SPAWNER_H
