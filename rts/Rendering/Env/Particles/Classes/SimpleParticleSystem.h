/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SIMPLE_PARTICLE_SYSTEM_H
#define SIMPLE_PARTICLE_SYSTEM_H

#include "Sim/Projectiles/Projectile.h"
#include "Rendering/Textures/TextureAtlas.h"
#include "System/float3.h"

class CUnit;
class CColorMap;

class CSimpleParticleSystem : public CProjectile
{
	CR_DECLARE_DERIVED(CSimpleParticleSystem)
	CR_DECLARE_SUB(Particle)

public:
	CSimpleParticleSystem();
	virtual ~CSimpleParticleSystem() { particles.clear(); }

	void Serialize(creg::ISerializer* s);

	void Draw() override;
	void Update() override;
	void Init(const CUnit* owner, const float3& offset) override;
	void FramesToSteps() override;   // KT1 hook

	int GetProjectilesCount() const override;
	int FitRoom(int room) override;   // KT1 hook

	static bool GetMemberInfo(SExpGenSpawnableMemberInfo& memberInfo);

	/// Kardashev effect log (kt1_fxlog=1): the values one element was made with (frames and elmos), read only
	struct FxLogValues { int n; float life, lifeSpread, size, sizeSpread, growth, growthSpread; };
	FxLogValues LogValues() const { return {numParticles, particleLife, particleLifeSpread, particleSize, particleSizeSpread, sizeGrowth, sizeGrowthSpread}; }

protected:
	float3 emitVector;
	float3 emitMul;
	float3 gravity;
	float particleSpeed;
	float particleSpeedSpread;

	float emitRot;
	float emitRotSpread;

	AtlasedTexture* texture;
	CColorMap* colorMap;
	bool directional;
	bool evenCone; ///< KT1: the spread is as wide whichever way emitVector points (Core/Common/EvenCone.h)

	float particleLife;
	float particleLifeSpread;
	float particleSize;
	float particleSizeSpread;
	float airdrag;
	float sizeGrowth;
	float sizeGrowthSpread; ///< KT1: each particle grows by sizeGrowth and a random share of this; 0 draws no random number
	float sizeMod;

	int numParticles;
	float3 firstFall = ZeroVector;   // KT1: the part of the first speed that gravity gives (Core EffectRate.h); read by Init only

	struct Particle
	{
		CR_DECLARE_STRUCT(Particle)

		float3 pos;
		float3 speed;

		float rotVal;
		float rotVel;

		float life;
		float decayrate;
		float size;
		float sizeGrowth;
		float sizeMod;
	};

	Particle Between(const Particle& p) const;   // KT1

protected:
	 std::vector<Particle> particles;
};

#endif // SIMPLE_PARTICLE_SYSTEM_H
