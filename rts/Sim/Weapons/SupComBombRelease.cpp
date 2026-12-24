/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComBombRelease.h"
#include "Game/KT1/Core/Projectiles/StockSteps.h" // KT1 hook: SIM-10HZ, numbers set at 30 steps a second
#include "WeaponDef.h"
#include "Game/KT1/Core/Ballistics/Ballistics.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"

#include <algorithm>
#include <cstdlib>

// KT1 hook: SIM-10HZ, the numbers below were set at 30 steps a second and keep their time at another rate
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;

bool SupComBombRelease::Enabled(const WeaponDef* def)
{
	const auto it = def->customParams.find("supcom_bomb_impact");
	return (it != def->customParams.end() && !it->second.empty() && it->second != "0");
}

bool SupComBombRelease::InRange(const CUnit* owner, const float3& dropPos, const float3& tgtPos, float fallTime, float stockWindow)
{
	const float step = owner->speed.Length2D();

	// a carrier with no horizontal speed has no flight line: the stock test
	if (step < 0.001f)
		return (tgtPos.SqDistance2D(dropPos + owner->speed * fallTime) < Square(stockWindow));

	const float3 fwd = (owner->speed * XZVector) / step;
	const float3 rel = (tgtPos - (dropPos + owner->speed * fallTime)) * XZVector;

	const float along = rel.dot(fwd);
	const float cross = (rel - fwd * along).Length2D();

	return (StockSteps::InBombWindow(along, step, GAME_SPEED) && cross <= std::max(stockWindow, PerStep::Speed(fallTime, GAME_SPEED)));
}

float SupComBombRelease::Threshold(const WeaponDef* def)
{
	const auto it = def->customParams.find("bomb_drop_threshold");
	return (it != def->customParams.end()) ? static_cast<float>(std::atof(it->second.c_str())) : 0.0f;
}

float3 SupComBombRelease::LaunchVelocity(const CUnit* owner, const WeaponDef* def, const float3* aimPos)
{
	float3 v = owner->speed;

	// a bomb without a target keeps the carrier's velocity
	if (aimPos != nullptr) {
		const auto o = KT1::Core::Ballistics::BombLaunch({v.x, v.y, v.z}, {owner->pos.x, owner->pos.y, owner->pos.z}, {aimPos->x, aimPos->y, aimPos->z});
		v = float3(o.x, o.y, o.z);
	}

	// PARITY: faf-re projectile/Projectile.cpp:525-529, RotationalVelocityRange: the same draw either way on x and on z
	if (const auto it = def->customParams.find("bomb_side_speed"); it != def->customParams.end()) {
		const float r = static_cast<float>(std::atof(it->second.c_str())) / GAME_SPEED;   // elmos a second
		if (r > 0.0f) {
			v.x += (gsRNG.NextFloat() * 2.0f - 1.0f) * r;
			v.z += (gsRNG.NextFloat() * 2.0f - 1.0f) * r;
		}
	}

	return v;
}

bool SupComBombRelease::OriginalRelease(const CUnit* owner, const float3& tgtPos, float gravity, float threshold)
{
	using namespace KT1::Core::Ballistics;
	const auto vec = [](const float3& v) { return Vec{v.x, v.y, v.z}; };

	// 0.866 map units ahead; 8 elmos to the map unit
	constexpr float HEADING_MIN = 0.866f * 8.0f;
	const float speed = owner->speed.Length() * GAME_SPEED;
	const auto drop = BombDropPoint(vec(owner->speed), gravity, vec(tgtPos), vec(owner->pos));
	return BombRelease(speed, owner->unitDef->speed, vec(owner->pos), vec(owner->frontdir), drop, vec(tgtPos), threshold, HEADING_MIN);
}
