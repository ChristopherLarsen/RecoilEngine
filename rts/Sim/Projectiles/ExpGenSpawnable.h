/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef EXP_GEN_SPAWNABLE_H
#define EXP_GEN_SPAWNABLE_H

#include <memory>
#include <array>
#include <tuple>

#include "Game/KT1/Core/Projectiles/HitEnd.h"
#include "Sim/Objects/WorldObject.h"
#include "Rendering/GL/RenderBuffersFwd.h"

struct SExpGenSpawnableMemberInfo;
class CUnit;

class CExpGenSpawnable : public CWorldObject
{
	CR_DECLARE_DERIVED(CExpGenSpawnable)
public:
	using AllocFunc = CExpGenSpawnable*(*)();
	using GetMemberInfoFunc = bool(*)(SExpGenSpawnableMemberInfo&);
	using SpawnableTuple = std::tuple<std::string, GetMemberInfoFunc, AllocFunc>;

	CExpGenSpawnable(const float3& pos, const float3& spd);

	~CExpGenSpawnable() override;
	virtual void Init(const CUnit* owner, const float3& offset);
	virtual void FramesToSteps();   // KT1 hook: what its effect set is in frames of 30, now per step (Core EffectRate.h); before FitRoom and Init, not called at 30
	virtual void SetHitEnd(KT1::Core::Projectiles::HitEnd) {}   // KT1 hook: the hit its effect shows; before Init
	virtual int FitRoom(int) { return 1; }   // KT1 hook: makes it fit this many particles, 1 or more; how many it takes; before Init
	virtual void SetMadeUnseen() {}   // KT1 hook: a layer that starts others, whose own layers never ask for sight; before Init
	virtual void SetWaterSurface(float) {}   // KT1 hook: a layer with atSurface over water, the water's level; before Init

	bool kt1DrawnToItsEnd = false;   // KT1 hook: RR-24, its sight was asked when it was made (Core ParticleRoom.h). Graphics only

	static bool GetSpawnableMemberInfo(const std::string& spawnableName, SExpGenSpawnableMemberInfo& memberInfo);
	static int GetSpawnableID(const std::string& spawnableName);

	static void InitSpawnables();

	//Memory handled in projectileHandler
	static CExpGenSpawnable* CreateSpawnable(int spawnableID);
	static TypedRenderBuffer<VA_TYPE_PROJ>& GetPrimaryRenderBuffer();

	// while set (per thread), AddEffectsQuad geometry lands in the given
	// buffer instead of the shared primary one; used by the multithreaded
	// alpha-pass fill in CProjectileDrawer. Pass nullptr to restore.
	static void SetGeomFillTarget(TypedRenderBuffer<VA_TYPE_PROJ>* target);
protected:
	CExpGenSpawnable();

	//update in Draw() of CGroundFlash or CProjectile
	void UpdateRotation();
	virtual bool UpdateAnimParams() = 0;

	void UpdateAnimParamsImpl(const float3& ap, float& p) const;

	template <uint32_t texIdx>
	void AddEffectsQuad(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl) const;

	static void AddEffectsQuadImpl(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl, const float3& ap, const float& p);
	static void AddEffectsQuadImpl(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl);

	static bool GetMemberInfo(SExpGenSpawnableMemberInfo& memberInfo);
	void SupComAddQuad(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl, int anim) const; // supcom: CEG tags supcomAdditive / supcomStretch (SupComCEGQuad.cpp)
	float supcomAdditive = 0.0f; // supcom: 0 = the class blend as is, 1 = fully additive (alpha scaled by 1 - this)
	float supcomStretch = 0.0f;  // supcom: lengthen along the on-screen velocity by 1 + this x speed (elmos/frame)

	// anim params for 4 textures (max) in an effect
	float3 animParams1 = { 1.0f, 1.0f, 30.0f }; // numX, numY, animLength, 
	float animProgress1 = 0.0f; // animProgress = (gf_dt % animLength) / animLength
	float3 animParams2 = { 1.0f, 1.0f, 30.0f }; // numX, numY, animLength, 
	float animProgress2 = 0.0f; // animProgress = (gf_dt % animLength) / animLength
	float3 animParams3 = { 1.0f, 1.0f, 30.0f }; // numX, numY, animLength, 
	float animProgress3 = 0.0f; // animProgress = (gf_dt % animLength) / animLength
	float3 animParams4 = { 1.0f, 1.0f, 30.0f }; // numX, numY, animLength, 
	float animProgress4 = 0.0f; // animProgress = (gf_dt % animLength) / animLength

	float3 rotParams = { 0.0f, 0.0f, 0.0f }; // speed, accel, startRot |deg/s, deg/s2, deg|

	float rotVal;
	float rotVel;

	int createFrame;

	static std::array<SpawnableTuple, 13> spawnables;
};

template <>
inline void CExpGenSpawnable::AddEffectsQuad<0>(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl) const {
	// no animation
	if (supcomAdditive != 0.0f || supcomStretch != 0.0f) { SupComAddQuad(pageNum, tl, tr, br, bl, 0); return; } // supcom
	AddEffectsQuadImpl(pageNum, tl, tr, br, bl);
}

template <>
inline void CExpGenSpawnable::AddEffectsQuad<1>(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl) const {
	if (supcomAdditive != 0.0f || supcomStretch != 0.0f) { SupComAddQuad(pageNum, tl, tr, br, bl, 1); return; } // supcom
	AddEffectsQuadImpl(pageNum, tl, tr, br, bl, animParams1, animProgress1);
}

template <>
inline void CExpGenSpawnable::AddEffectsQuad<2>(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl) const {
	if (supcomAdditive != 0.0f || supcomStretch != 0.0f) { SupComAddQuad(pageNum, tl, tr, br, bl, 2); return; } // supcom
	AddEffectsQuadImpl(pageNum, tl, tr, br, bl, animParams2, animProgress2);
}

template <>
inline void CExpGenSpawnable::AddEffectsQuad<3>(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl) const {
	if (supcomAdditive != 0.0f || supcomStretch != 0.0f) { SupComAddQuad(pageNum, tl, tr, br, bl, 3); return; } // supcom
	AddEffectsQuadImpl(pageNum, tl, tr, br, bl, animParams3, animProgress3);
}

template <>
inline void CExpGenSpawnable::AddEffectsQuad<4>(uint32_t pageNum, const VA_TYPE_TC& tl, const VA_TYPE_TC& tr, const VA_TYPE_TC& br, const VA_TYPE_TC& bl) const {
	if (supcomAdditive != 0.0f || supcomStretch != 0.0f) { SupComAddQuad(pageNum, tl, tr, br, bl, 4); return; } // supcom
	AddEffectsQuadImpl(pageNum, tl, tr, br, bl, animParams4, animProgress4);
}

#endif //EXP_GEN_SPAWNABLE_H
