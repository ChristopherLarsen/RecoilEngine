/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef TORPEDO_PROJECTILE_H
#define TORPEDO_PROJECTILE_H

#include "WeaponProjectile.h"

class CTorpedoProjectile : public CWeaponProjectile
{
	CR_DECLARE_DERIVED(CTorpedoProjectile)
public:
	// creg only
	CTorpedoProjectile() { }
	CTorpedoProjectile(const ProjectileParams& params);

	void Update() override;
	void Draw() override;

	int GetProjectilesCount() const override { return 8; }

	void SetIgnoreError(bool b) { ignoreError = b; }

private:
	float3 UpdateTargetingPos();
	float3 UpdateTargetingDir(const float3& targetObjVel);

private:
	bool ignoreError;

	float tracking;
	float maxSpeed;
	int nextBubble;
	int waterSteps;      // KT1: steps since water entry for a water_entry_ramp shot fired from above; -1: no ramp
	bool startedAbove;   // KT1: created above the water (the original calls OnEnterWater only then)

	float texx;
	float texy;
};


#endif /* TORPEDO_PROJECTILE_H */
