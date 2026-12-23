/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

// The Lua helpers that look inside units, features and projectiles. Kept apart from LuaUtils.h, which
// most Lua sources include, so that a change to those types does not rebuild them all.

#include "LuaUtils.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/Features/Feature.h"
#include "Sim/Units/Unit.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"


static inline bool CanControlUnit(const lua_State* L, const CUnit* unit)
{
	const int ctrlTeam = CtrlTeam(L);

	if (ctrlTeam < 0)
		return (ctrlTeam == CEventClient::AllAccessTeam);

	return (ctrlTeam == unit->team);
}

static inline bool CanControlFeature(const lua_State* L, const CFeature* feature)
{
	return CanControlFeatureAllyTeam(L, feature->allyteam);
}


static inline const LocalModelPiece* ParseObjectConstLocalModelPiece(lua_State* L, const CSolidObject* obj, int pieceArg)
{
	assert(obj != nullptr);

	const unsigned int pieceIdx = luaL_checkint(L, pieceArg) - 1;

	// automatically false if LM was not initialized
	if (!obj->localModel.HasPiece(pieceIdx))
		return nullptr;

	return (obj->localModel.GetPiece(pieceIdx));
}

static inline LocalModelPiece* ParseObjectLocalModelPiece(lua_State* L, CSolidObject* obj, int pieceArg)
{
	return (const_cast<LocalModelPiece*>(ParseObjectConstLocalModelPiece(L, obj, pieceArg)));
}


template<>
const inline CUnit* LuaUtils::IdToObject(int id, const char* func)
{
	return unitHandler.GetUnit(id);
}

template<>
const inline CFeature* LuaUtils::IdToObject(int id, const char* func)
{
	return featureHandler.GetFeature(id);
}

template<>
const inline CProjectile* LuaUtils::IdToObject(int id, const char* func)
{
	const CProjectile* p = projectileHandler.GetProjectileBySyncedID(id);
	if (p == nullptr)
		return nullptr;

	assert(p->synced);

	if (p->piece)
		return nullptr;

	if (!p->weapon)
		return nullptr;

	return p;
}

template<>
const inline UnitDef* LuaUtils::IdToObject(int id, const char* func)
{
	return unitDefHandler->GetUnitDefByID(id);
}

template<>
const inline FeatureDef* LuaUtils::IdToObject(int id, const char* func)
{
	return featureDefHandler->GetFeatureDefByID(id);
}

template<>
const inline CUnit* LuaUtils::SolIdToObject(int id, const char* func)
{
	const CUnit* obj = IdToObject<CUnit>(id, func);

	if (obj == nullptr)
		SolLuaError("[LuaUtils::%s] Non-existing %s (%d) is supplied", func ? func : __func__, "UnitID", id);

	return obj;
}

template<>
const inline CFeature* LuaUtils::SolIdToObject(int id, const char* func)
{
	const CFeature* obj = IdToObject<CFeature>(id, func);

	if (obj == nullptr)
		SolLuaError("[LuaUtils::%s] Non-existing %s (%d) is supplied", func ? func : __func__, "FeatureID", id);

	return obj;
}

template<>
const inline CProjectile* LuaUtils::SolIdToObject(int id, const char* func)
{
	const CProjectile* obj = IdToObject<CProjectile>(id, func);

	if (obj == nullptr)
		SolLuaError("[LuaUtils::%s] Non-existing %s (%d) is supplied", func ? func : __func__, "ProjectileID", id);

	return obj;
}

template<>
const inline UnitDef* LuaUtils::SolIdToObject(int id, const char* func)
{
	const UnitDef* obj = IdToObject<UnitDef>(id, func);

	if (obj == nullptr)
		SolLuaError("[LuaUtils::%s] Non-existing %s (%d) is supplied", func ? func : __func__, "UnitDefID", id);

	return obj;
}

template<>
const inline FeatureDef* LuaUtils::SolIdToObject(int id, const char* func)
{
	const FeatureDef* obj = IdToObject<FeatureDef>(id, func);

	if (obj == nullptr)
		SolLuaError("[LuaUtils::%s] Non-existing %s (%d) is supplied", func ? func : __func__, "FeatureDefID", id);

	return obj;
}
