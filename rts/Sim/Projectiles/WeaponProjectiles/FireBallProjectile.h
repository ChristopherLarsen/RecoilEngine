/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _FIRE_BALL_PROJECTILE_H
#define _FIRE_BALL_PROJECTILE_H

#include <algorithm>
#include "WeaponProjectile.h"

class CFireBallProjectile : public CWeaponProjectile
{
	CR_DECLARE_DERIVED(CFireBallProjectile)
	CR_DECLARE_SUB(Spark)

public:
	// creg only
	CFireBallProjectile() { }
	CFireBallProjectile(const ProjectileParams& params);

	void Draw() override;
	void Update() override;
	void Collision() override;

	int GetProjectilesCount() const override;

private:
	void EmitSpark(int back);
	void TickSparks();

private:
	struct Spark {
		CR_DECLARE_STRUCT(Spark)
		float3 pos;
		float3 speed;
		float size = 0.0f;
		int ttl = 0;
	};

	// one spark emitted per 1/30 s while checkCol, each lives N/30 s
	Spark sparks[12];

	unsigned int numSparks = 0;
};

#endif // _FIRE_BALL_PROJECTILE_H
