/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include "Sim/Projectiles/Projectile.h"

class CColorMap;
struct AtlasedTexture;

class CBitmapMuzzleFlame : public CProjectile
{
	CR_DECLARE_DERIVED(CBitmapMuzzleFlame)

public:
	CBitmapMuzzleFlame();

	void Serialize(creg::ISerializer* s);

	void Draw() override;
	void Update() override;

	void Init(const CUnit* owner, const float3& offset) override;
	void FramesToSteps() override;   // KT1 hook

	int GetProjectilesCount() const override;
	float GetDrawRadius() const override;

	static bool GetMemberInfo(SExpGenSpawnableMemberInfo& memberInfo);

private:
	float GetSizeScale(float life) const;
	float GetFrames() const;   // KT1: its age as it is drawn, in frames of 30 at every rate; ttl is in the same

	AtlasedTexture* sideTexture;
	AtlasedTexture* frontTexture;

	CColorMap* colorMap;

	float size;
	float length;
	float sizeGrowth;
	float frontOffset;
	float particleSpeed;
	float particleSpeedSpread;
	float airdrag;
	float3 gravity;
	float3 firstFall = ZeroVector;   // KT1: the part of the first speed that gravity gives; read by Init only
	int ttl;

	float invttl;

	bool fixedSideDir;
};
