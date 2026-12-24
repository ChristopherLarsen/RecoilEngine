/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles: the engine side the flight rules ask (Core/Projectiles World). LUA-FREE S22.

#ifndef KT1_RULES_PROJECTILES_WORLD_H
#define KT1_RULES_PROJECTILES_WORLD_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Projectiles/ProjectileState.h"

namespace KT1::ProjectilesSide {

class EngineWorld : public Core::Projectiles::World {
public:
	using V3 = Core::Projectiles::V3;
	bool ShotPosition(int32_t pro, V3& p) override;
	bool ShotVelocity(int32_t pro, V3& v) override;
	void SetShotVelocity(int32_t pro, const V3& v) override;
	void StepShotVelocity(int32_t pro, const V3& v, float ceiling) override;
	void SetShotGravity(int32_t pro, float g) override;
	int32_t ShotTtl(int32_t pro) override;
	bool ShotSpent(int32_t pro) override;
	void SetShotTtl(int32_t pro, int32_t steps) override;
	Core::Projectiles::ShotTarget TargetOf(int32_t pro) override;
	bool UnitValid(int32_t unit) override;
	bool UnitDead(int32_t unit) override;
	bool UnitPosition(int32_t unit, V3& p) override;
	bool UnitMid(int32_t unit, V3& p) override;
	bool UnitVelocity(int32_t unit, V3& v) override;
	int32_t AllyTeam(int32_t unit) override;
	float Radius(int32_t unit) override;
	float Heading(int32_t unit) override;
	void UnitBox(int32_t unit, float& sx, float& sy, float& sz, float& cy, float& cz) override;
	bool Passable(int32_t unit) override;
	// Spring.GetUnitsInCylinder for a synced full-read handle: the quad field's order, mid points within r, no fakes
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override;
	bool Collides(int32_t unit) override;
	void SetCollides(int32_t unit, bool on) override;
	float Ground(float x, float z) override;
	float Random() override;
	int32_t Retarget(int32_t pro) override;
	bool LauncherGone(int32_t pro) override;
	void Detonate(int32_t pro) override;
	std::vector<bool> passable;   // by unit def id: mobile and not a wall
};

} // namespace KT1::ProjectilesSide

#endif
