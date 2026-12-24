/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "GeoThermSmokeProjectile.h"
#include "Game/KT1/Draw/FxCommon/FxRate.h"
#include "Sim/Features/Feature.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/Wind.h"

#include "System/Misc/TracyDefs.h"


CR_BIND_DERIVED(CGeoThermSmokeProjectile, CSmokeProjectile, )

CR_REG_METADATA(CGeoThermSmokeProjectile, (
	CR_MEMBER(geo)
))


CGeoThermSmokeProjectile::CGeoThermSmokeProjectile(
	const float3& pos,
	const float3& spd,
	int ttl,
	const CFeature* geo
)
	: CSmokeProjectile(nullptr, pos, spd, ttl, 6, KT1::Fx::Speed(0.35f), 0.8f)
	, geo(geo)
{ }

void CGeoThermSmokeProjectile::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	UpdateDir();

	// NOTE:
	//   speed.w is never changed from its initial value (!), otherwise the
	//   particles would just keep accelerating even when wind == ZeroVector
	//   due to UpVector being added each frame --> if |speed| grows LARGER
	//   than speed.w then newSpeed will be adjusted downward and vice versa
	// KT1: the up and the wind are a frame's, so the rule is played once for each frame of 30 in the step
	const float frameSpeed = speed.w / KT1::Fx::FRAMES;
	float3 v = float3(speed) / KT1::Fx::FRAMES;
	for (int i = KT1::Fx::Rate::FramesAStep(GAME_SPEED); i > 0; --i) {
		v += UpVector;
		v += XZVector * (envResHandler.GetCurrentWindVec() / KT1::Core::PerStep::SET_AT);

		const float curSpeed = fastmath::sqrt_builtin(v.SqLength());
		const float newSpeed = frameSpeed * (frameSpeed / curSpeed);

		v = (dir = (v / curSpeed)) * newSpeed;
	}
	CWorldObject::SetVelocity(v * KT1::Fx::FRAMES);
	CSmokeProjectile::Update();
}

void CGeoThermSmokeProjectile::UpdateDir()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (geo == nullptr)
		return;

	const CSolidObject* obj = geo->solidOnTop;

	if (obj == nullptr)
		return;
	if (!obj->HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS))
		return;

	float3 geoVector = pos - obj->pos;

	if (geoVector.SqLength() == 0.0f)
		return;
	if (geoVector.SqLength() >= (obj->radius * obj->radius))
		return;

	geoVector *= (obj->radius * fastmath::isqrt_nosse(geoVector.SqLength()));

	SetPosition(pos * KT1::Fx::Keep(0.3f) + (obj->pos + geoVector) * KT1::Fx::Ease(0.7f));

	if (geoVector.y >= (obj->radius * 0.4f))
		return;

	// escape sideways if covered by geothermal object (unreliable)
	const float3 orthoDir = float3(geoVector.z, 0.0f, -geoVector.x);
	const float3 newDir = (geoVector.cross(orthoDir)).ANormalize();

	SetVelocityAndSpeed(newDir * speed.w);
}

void CGeoThermSmokeProjectile::GeoThermDestroyed(const CFeature* geo)
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (CProjectile* p: projectileHandler.GetActiveProjectiles(false)) {
		CGeoThermSmokeProjectile* geoPuff = dynamic_cast<CGeoThermSmokeProjectile*>(p);

		if (geoPuff == nullptr)
			continue;
		if (geoPuff->geo != geo)
			continue;

		geoPuff->geo = nullptr;
	}
}

