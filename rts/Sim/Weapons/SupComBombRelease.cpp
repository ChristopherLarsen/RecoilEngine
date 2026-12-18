/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComBombRelease.h"
#include "WeaponDef.h"
#include "Sim/Units/Unit.h"
#include "System/SpringMath.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/UnitDef.h"
#include "Game/KT1/Core/Ballistics/Ballistics.h"

#include <cstdlib>

#include <algorithm>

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

	return (along <= 0.0f && along >= -2.0f * step && cross <= std::max(stockWindow, fallTime));
}

float SupComBombRelease::Threshold(const WeaponDef* def)
{
	const auto it = def->customParams.find("bomb_drop_threshold");   // elmos; set from the original's BombDropThreshold
	return (it != def->customParams.end()) ? std::atof(it->second.c_str()) : 0.0f;
}

bool SupComBombRelease::OriginalRelease(const CUnit* owner, const float3& tgtPos, float gravity, float threshold)
{
	// PARITY:BAL-BOMB: the original's rule, in elmos and frames. Speed gate against the unit's top speed.
	using namespace KT1::Core::Ballistics;
	const float3& p = owner->pos;
	const float3& v = owner->speed;
	const float3& f = owner->frontdir;
	const float speed = v.Length() * GAME_SPEED;
	const auto drop = BombDropPoint(Vec{v.x, v.y, v.z}, gravity, Vec{tgtPos.x, tgtPos.y, tgtPos.z}, Vec{p.x, p.y, p.z});
	// PARITY:BAL-BOMB 0.866 map units ahead; REQ OUT-0001: 8 elmos to the map unit
	constexpr float HEADING_MIN = 0.866f * 8.0f;
	return BombRelease(true, speed, owner->unitDef->speed, Vec{p.x, p.y, p.z}, Vec{f.x, f.y, f.z}, drop,
		Vec{tgtPos.x, tgtPos.y, tgtPos.z}, threshold, HEADING_MIN);
}
