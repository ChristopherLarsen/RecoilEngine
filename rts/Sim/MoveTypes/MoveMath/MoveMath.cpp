/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "MoveMath.h"
#include "Game/KT1/Core/Move/AdjacentSlope.h" // DS-000255
#include "Game/KT1/Core/Move/FootprintStep.h" // DS-000153
#include "Game/KT1/Core/Move/PathProbe.h"
#include "Game/KT1/Core/Move/ShipDepth.h"
#include "Game/KT1/Core/Move/ShoreSlope.h" // DS-000027
#include "Game/KT1/Core/Move/SpeedChoices.h" // KT1 hook: march cost
#include "Game/KT1/Core/Move/TrafficChecks.h" // DS-000151
#include "SupComPathFast.h" // supcom

#include "Map/Ground.h"
#include "Map/MapInfo.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Misc/YardmapStatusEffectsMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h" // KT1 hook: 03-056 raised-platform mover gate/footprint
#include "Sim/Objects/SolidObject.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h" // KT1 hook: march cost
#include "Sim/Units/UnitTypes/SupComFactoryPad.h" // supcom
#include "Game/KT1/Rules/Common/FactoryDeck.h" // KT1 hook: 03-056 raised platforms, Muster Gate R3
#include "System/Platform/Threading.h"
#include "System/SpringMath.h"

#include "System/Misc/TracyDefs.h"
#include "System/SupComSimSwitch.h" // supcom

#include <algorithm>

bool CMoveMath::noHoverWaterMove = false;
float CMoveMath::waterDamageCost = 0.0f;

static constexpr float STEEP_MARGIN = 1e-3f; // DESIGN: any value above the limit blocks the square

MoveTypes::CheckCollisionQuery::CheckCollisionQuery(const CSolidObject* ref)
	: unit(ref)
	, moveDef(ref->moveDef)
	, pos(ref->pos)
	, physicalState(ref->physicalState)
{
	if (moveDef != nullptr)
		inExitOnlyZone = moveDef->IsInExitOnly(ref->pos);
	// supcom (FAC-002 v7 R13): a unit still inside the factory that built it (exitFactoryId is cleared once it is out) may cross
	// that factory's exit-only yard squares on any side, as an exiting unit does; the exit is not limited to the yard's open side
	if (moveDef != nullptr && static_cast<const CUnit*>(ref)->exitFactoryId >= 0)
		inExitOnlyZone = true;
}

MoveTypes::CheckCollisionQuery::CheckCollisionQuery(const MoveDef* refMoveDef, float3 testPos)
	: moveDef(refMoveDef)
	, pos(testPos.cClampInBounds())
{
	UpdateElevationForPos(pos);
}

void MoveTypes::CheckCollisionQuery::UpdateElevationForPos(int2 sqr) {
	const float mapHeight = readMap->GetMaxHeightMapSynced()[sqr.y * mapDims.mapx + sqr.x];
	pos.y = std::max(mapHeight, -moveDef->waterline);

	bool inWater = (pos.y < 0.f);
	if (inWater)
		SetPhysicalStateBit(CSolidObject::PhysicalState::PSTATE_BIT_INWATER);
	else
		ClearPhysicalStateBit(CSolidObject::PhysicalState::PSTATE_BIT_INWATER);
}

float CMoveMath::yLevel(const MoveDef& moveDef, int xSqr, int zSqr)
{
	RECOIL_DETAILED_TRACY_ZONE;
	switch (moveDef.speedModClass) {
		case MoveDef::Tank: // fall-through
		case MoveDef::KBot:  { return (CGround::GetHeightReal      (xSqr * SQUARE_SIZE, zSqr * SQUARE_SIZE) + 10.0f); } break;
		case MoveDef::Hover: { return (CGround::GetHeightAboveWater(xSqr * SQUARE_SIZE, zSqr * SQUARE_SIZE) + 10.0f); } break;
		case MoveDef::Ship:  { return (CGround::GetWaterLevel(xSqr * SQUARE_SIZE, zSqr * SQUARE_SIZE)); } break;
	}

	return 0.0f;
}

float CMoveMath::yLevel(const MoveDef& moveDef, const float3& pos)
{
	RECOIL_DETAILED_TRACY_ZONE;
	switch (moveDef.speedModClass) {
		case MoveDef::Tank: // fall-through
		case MoveDef::KBot:  { return (CGround::GetHeightReal      (pos.x, pos.z) + 10.0f); } break;
		case MoveDef::Hover: { return (CGround::GetHeightAboveWater(pos.x, pos.z) + 10.0f); } break;
		case MoveDef::Ship:  { return (CGround::GetWaterLevel(pos.x, pos.z)); } break;
	}

	return 0.0f;
}



/* calculate the local speed-modifier for this MoveDef */
// supcom (DS-000255): the slope limit is the rise along a square's edges, as in the original (KT1::Core::Move::AdjacentRise), not
// the face normals of a 2x2 block, which blocked diagonal slopes the original lets through. Switch SupComAdjacentSlope, default 1
bool CMoveMath::SupComAdjacentSlopeOn()
{
	static const SupComSimSwitch::Switch on{"SupComAdjacentSlope", true};
	return on;
}

// supcom (MOV-009 v10 R11, DS-000027): the slope a class sees in a square. Under water the slope limit holds as
// on land (v7's shore exemption is superseded): only a class that floats keeps a steep square, and only where the water over
// its highest corner meets its floating minimum. The slope is clamped to the limit, so the speed term stays bounded.
float CMoveMath::ClassSlope(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare)
{
	const float slope = readMap->GetSlopeMapSynced()[(xSquare >> 1) + (zSquare >> 1) * mapDims.hmapx];

	if (SupComAdjacentSlopeOn() && moveDef.speedModClass != MoveDef::Ship) {
		const float* top = readMap->GetCornerHeightMapSynced() + xSquare + zSquare * mapDims.mapxp1;
		const float* bottom = top + mapDims.mapxp1;

		// the slope map only gives the speed term here
		if (!KT1::Core::Move::TooSteep(KT1::Core::Move::AdjacentRise(top[0], top[1], bottom[0], bottom[1]), SQUARE_SIZE, moveDef.maxSlope))
			return std::min(slope, moveDef.maxSlope);

		if (moveDef.supcomShoreSlope) {
			const float highest = std::max(std::max(top[0], top[1]), std::max(bottom[0], bottom[1]));
			if (KT1::Core::Move::SteepCellPassable(moveDef.speedModClass == MoveDef::Hover, highest))
				return moveDef.maxSlope;
		}

		return std::max(slope, moveDef.maxSlope + STEEP_MARGIN);
	}

	if (!moveDef.supcomShoreSlope || slope <= moveDef.maxSlope)
		return slope;

	const float* corners = readMap->GetCornerHeightMapSynced();
	const unsigned x0 = xSquare & ~1u, z0 = zSquare & ~1u;
	const unsigned x1 = std::min(x0 + 2, unsigned(mapDims.mapx)), z1 = std::min(z0 + 2, unsigned(mapDims.mapy));
	float highest = corners[x0 + z0 * mapDims.mapxp1];

	for (unsigned z = z0; z <= z1; z++)
		for (unsigned x = x0; x <= x1; x++)
			highest = std::max(highest, corners[x + z * mapDims.mapxp1]);

	return KT1::Core::Move::SteepCellPassable(moveDef.speedModClass == MoveDef::Hover, highest)? moveDef.maxSlope: slope;
}

float CMoveMath::ClassSlope(const MoveDef& moveDef, const float3& pos)
{
	const int x = std::clamp(int(pos.x) / SQUARE_SIZE, 0, mapDims.mapx - 1);
	const int z = std::clamp(int(pos.z) / SQUARE_SIZE, 0, mapDims.mapy - 1);
	return ClassSlope(moveDef, unsigned(x), unsigned(z));
}

// PARITY:STIMap.cpp:3126-3205 a land or amphibious class may not enter a square whose lowest corner is deeper than its limit
// (MOV-009 v10 R9; parity row MO12). The square's highest corner, which the speed goes by, says so only on flat ground.
static bool LowestCornerTooDeep(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare)
{
	if (moveDef.speedModClass != MoveDef::Tank && moveDef.speedModClass != MoveDef::KBot)
		return false;
	const float* corners = readMap->GetCornerHeightMapSynced() + xSquare + zSquare * mapDims.mapxp1;
	const float lowest = std::min(std::min(corners[0], corners[1]), std::min(corners[mapDims.mapxp1], corners[mapDims.mapxp1 + 1]));
	return -lowest > moveDef.depth;
}

float CMoveMath::GetPosSpeedMod(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (xSquare >= mapDims.mapx || zSquare >= mapDims.mapy || LowestCornerTooDeep(moveDef, xSquare, zSquare))
		return 0.0f;

	const int accurateSquare = xSquare + (zSquare * mapDims.mapx);
	const int square = (xSquare >> 1) + ((zSquare >> 1) * mapDims.hmapx);
	const int squareTerrType = readMap->GetTypeMapSynced()[square];

	const float height = readMap->GetMaxHeightMapSynced()[accurateSquare];
	const float slope   = ClassSlope(moveDef, xSquare, zSquare);

	const CMapInfo::TerrainType& tt = mapInfo->terrainTypes[squareTerrType];

	// KT1 probe only for the non-directional dry path. ClassSlope and
	// terrain lookup above are common to both paths, including shore rules.
	if (KT1::Core::Move::drySpeedProbe && (moveDef.speedModClass == MoveDef::Tank || moveDef.speedModClass == MoveDef::KBot)
			&& KT1::Core::Move::DryGround(height,moveDef.depthModParams[MoveDef::DEPTHMOD_MIN_HEIGHT])) {
		const float speed = KT1::Core::Move::LandSpeed(height,slope,moveDef.maxSlope,moveDef.depth,moveDef.slopeMod);
		return speed * (moveDef.speedModClass == MoveDef::Tank ? tt.tankSpeed : tt.kbotSpeed);
	}

	switch (moveDef.speedModClass) {
		case MoveDef::Tank:  { return (GroundSpeedMod(moveDef, height, slope) * tt.tankSpeed ); } break;
		case MoveDef::KBot:  { return (GroundSpeedMod(moveDef, height, slope) * tt.kbotSpeed ); } break;
		case MoveDef::Hover: { return ( HoverSpeedMod(moveDef, height, slope) * tt.hoverSpeed); } break;
		case MoveDef::Ship:  { return (  ShipSpeedMod(moveDef, height, slope) * tt.shipSpeed ); } break;
		default: {} break;
	}

	return 0.0f;
}

float CMoveMath::GetPosSpeedMod(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare, float3 moveDir)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (xSquare >= mapDims.mapx || zSquare >= mapDims.mapy || LowestCornerTooDeep(moveDef, xSquare, zSquare))
		return 0.0f;

	const int accurateSquare = xSquare + (zSquare * mapDims.mapx);
	const int square = (xSquare >> 1) + ((zSquare >> 1) * mapDims.hmapx);
	const int squareTerrType = readMap->GetTypeMapSynced()[square];

	const float height = readMap->GetMaxHeightMapSynced()[accurateSquare];
	const float slope  = ClassSlope(moveDef, xSquare, zSquare);

	const CMapInfo::TerrainType& tt = mapInfo->terrainTypes[squareTerrType];

	const float3 sqrNormal = readMap->GetCenterNormals2DSynced()[xSquare + zSquare * mapDims.mapx];

	// with a flat normal, only consider the normalized xz-direction
	// (the actual steepness is represented by the "slope" variable)
	// we verify that it was normalized in advance
	assert(float3(moveDir).SafeNormalize2D() == moveDir);

	// note: moveDir is (or should be) a unit vector in the xz-plane, y=0
	// scale is negative for "downhill" slopes, positive for "uphill" ones
	const float dirSlopeMod = -moveDir.dot(sqrNormal);

	switch (moveDef.speedModClass) {
		case MoveDef::Tank:  { return (GroundSpeedMod(moveDef, height, slope, dirSlopeMod) * tt.tankSpeed ); } break;
		case MoveDef::KBot:  { return (GroundSpeedMod(moveDef, height, slope, dirSlopeMod) * tt.kbotSpeed ); } break;
		case MoveDef::Hover: { return ( HoverSpeedMod(moveDef, height, slope, dirSlopeMod) * tt.hoverSpeed); } break;
		case MoveDef::Ship:  { return (  ShipSpeedMod(moveDef, height, slope, dirSlopeMod) * tt.shipSpeed ); } break;
		default: {} break;
	}

	return 0.0f;
}

float CMoveMath::GetPathSpeedMod(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare)
{
	const float centre = GetPosSpeedMod(moveDef, xSquare, zSquare);

	if (centre == 0.0f || moveDef.xsize <= 1)
		return centre;

	const int x = int(xSquare), z = int(zSquare);
	const int x0 = std::max(x - moveDef.xsizeh, 0), x1 = std::min(x + moveDef.xsizeHi, mapDims.mapxm1);
	const int z0 = std::max(z - moveDef.zsizeh, 0), z1 = std::min(z + moveDef.zsizeHi, mapDims.mapym1);

	if (moveDef.speedModClass == MoveDef::Ship) {
		const float* heights = readMap->GetMaxHeightMapSynced();
		const bool deep = KT1::Core::Move::DeepEnough(x0, x1, z0, z1, moveDef.depth,
			[heights](int sx, int sz) { return heights[sx + sz * mapDims.mapx]; });
		return deep? centre: 0.0f;
	}

	// a wide land or amphibious class (parity row MO12): no square under its path cells may be too steep or too deep
	for (int sz = z0; sz <= z1; ++sz) {
		for (int sx = x0; sx <= x1; ++sx) {
			if (GetPosSpeedMod(moveDef, sx, sz) == 0.0f)
				return 0.0f;
		}
	}
	return centre;
}

/* Check if a given square-position is accessible by the MoveDef footprint. */
CMoveMath::BlockType CMoveMath::IsBlockedNoSpeedModCheck(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread)
{
	MoveTypes::CheckCollisionQuery collisionQuery = (collider != nullptr)
			? MoveTypes::CheckCollisionQuery(collider)
			: MoveTypes::CheckCollisionQuery(&moveDef);
	collisionQuery.UpdateElevationForPos(int2{xSquare, zSquare});

	return RangeIsBlocked(xSquare - moveDef.xsizeh, xSquare + moveDef.xsizeHi, zSquare - moveDef.zsizeh, zSquare + moveDef.zsizeHi, &collisionQuery, thread);
}

CMoveMath::BlockType CMoveMath::IsBlockedNoSpeedModCheckDiff(const MoveDef& moveDef, int2 prevSqr, int2 newSqr, const CSolidObject* collider, int thread, const MoveTypes::CheckCollisionQuery* origin)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (SupComPathFast::Mode() == 1 || (SupComPathFast::Mode() == 2 && !SupComPathFast::InStockCheck())) return SupComPathFast::IsBlockedDiff(moveDef, prevSqr, newSqr, collider, thread); // supcom
	// prev allows {-1, -1} so that the first check is always treated as a full test
	const int prev_xmin = std::max(prevSqr.x - moveDef.xsizeh,               -1);
	const int prev_zmin = std::max(prevSqr.y - moveDef.zsizeh,               -1);
	const int prev_xmax = std::min(prevSqr.x + moveDef.xsizeHi, mapDims.mapx - 1);
	const int prev_zmax = std::min(prevSqr.y + moveDef.zsizeHi, mapDims.mapy - 1);

	const int xmin = std::max(newSqr.x - moveDef.xsizeh,                0);
	const int zmin = std::max(newSqr.y - moveDef.zsizeh,                0);
	const int xmax = std::min(newSqr.x + moveDef.xsizeHi, mapDims.mapx - 1);
	const int zmax = std::min(newSqr.y + moveDef.zsizeHi, mapDims.mapy - 1);

	BlockType ret = BLOCK_NONE;

	MoveTypes::CheckCollisionQuery colliderInfo = origin ? *origin : (collider != nullptr)
			? MoveTypes::CheckCollisionQuery(collider)
			: MoveTypes::CheckCollisionQuery(&moveDef);
	colliderInfo.UpdateElevationForPos(int2{newSqr.x, newSqr.y});

	const int tempNum = gs->GetMtTempNum(thread);

	// footprints are point-symmetric around <xSquare, zSquare>
	for (int z = zmin; z <= zmax; z = KT1::Core::Move::NextFootprintSquare(z)) {
		const int zOffset = z * mapDims.mapx;

		for (int x = xmin; x <= xmax; x = KT1::Core::Move::NextFootprintSquare(x)) {

			if (		z <= prev_zmax && z >= prev_zmin
			 		&& 	x <= prev_xmax && x >= prev_xmin)
				continue;

			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(zOffset + x);

			for (size_t i = 0, n = cell.size(); i < n; i++) {
				CSolidObject* collidee = cell[i];

				if (collidee->mtTempNum[thread] == tempNum)
					continue;

				collidee->mtTempNum[thread] = tempNum;

				if (((ret |= ObjectBlockType(collidee, &colliderInfo)) & BLOCK_STRUCTURE) == 0)
					continue;

				return ret;
			}
		}
	}

	return ret;
}

bool CMoveMath::CrushResistant(const MoveDef& colliderMD, const CSolidObject* collidee)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!collidee->HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS))
		return false;
	if (!collidee->crushable)
		return true;

	return (collidee->crushResistance > colliderMD.crushStrength);
}

bool CMoveMath::IgnoresStructure(const MoveDef& colliderMD, const CSolidObject* collidee)
{
	if (!colliderMD.supcomIgnoreStructures || !collidee->immobile)
		return false;
	// PARITY:STIMap.cpp:3300-3305, Prop.cpp:472-485 a structure or a rock: both take the same cells, which such a footprint does not
	// ask about (row MO13). Any other feature, a map's cliffs among them, still blocks
	if (dynamic_cast<const CUnit*>(collidee) != nullptr)
		return true;
	const CFeature* rock = dynamic_cast<const CFeature*>(collidee);
	if (rock == nullptr || rock->def == nullptr)
		return false;
	const auto it = rock->def->customParams.find("prop_class");
	return it != rock->def->customParams.end() && it->second.compare(0, 7, "boulder") == 0;
}

const CUnit* CMoveMath::SupComRaisedPlatformAt(const CUnit* self, const float3& pos, float reach)
{
	// march cost: only a unit with a deck is ever picked, and those are few: with none in the query's reach there is no query
	if ((KT1::Core::Move::matchSpeed.crowdFast & 32) != 0) {
		const auto& decks = unitHandler.GetDeckUnits();
		if (std::none_of(decks.begin(), decks.end(), [&](const CUnit* u) { return u->immobile && pos.SqDistance2D(u->pos) < Square(reach + u->radius); }))
			return nullptr;
	}

	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetImmobileUnitsExact(q, pos, reach);
	if (q.units == nullptr)
		return nullptr;

	// raised platforms (03-056): nearest immobile, alive centre with quads wins (Pick); the
	// mover itself is marked mobile so it is never picked; a height-disabled query carries
	// pos.y = POS_Y_UNAVAILABLE (+inf), which would make every distance +inf, so the mover's
	// own height stands in for it
	const float py = (self != nullptr && pos.y == MoveTypes::CheckCollisionQuery::POS_Y_UNAVAILABLE)? self->pos.y: pos.y;
	// only what may carry a deck is listed: near most units there is none, and nothing is allocated
	std::vector<KT1::Core::Move::Cand> cands;
	std::vector<const CUnit*> carriers;

	for (const CUnit* u: *q.units) {
		if (u == self || !u->immobile || u->isDead)
			continue;
		carriers.push_back(u);
		KT1::Core::Move::Cand& c = cands.emplace_back();

		c.dx = u->pos.x - pos.x;
		c.dy = u->pos.y - py;
		c.dz = u->pos.z - pos.z;
		c.hasQuads = !KT1::MusterGate::Deck(u, self).empty();
	}

	const int pick = KT1::Core::Move::Pick(cands.data(), int(cands.size()));
	return (pick >= 0)? carriers[pick]: nullptr;
}

bool CMoveMath::IsNonBlocking(const CSolidObject* collidee, const MoveTypes::CheckCollisionQuery* collider)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (collider->unit == collidee)
		return true;
	if (collider->moveDef != nullptr && IgnoresStructure(*collider->moveDef, collidee))
		return true;
	// KT1 hook: DS-000151, a landed aircraft neither blocks nor pushes a ground unit
	if (collidee->moveDef == nullptr && !collidee->immobile) {
		const CUnit* other = dynamic_cast<const CUnit*>(collidee);
		if (other != nullptr && KT1::Core::Move::AircraftIgnoredByGround(collider->moveDef != nullptr, other->unitDef->IsAirUnit()))
			return true;
	}
	if (!collidee->HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS))
		return true;
	// if obstacle is out of map bounds, it cannot block us
	if (!collidee->pos.IsInBounds())
		return true;
	// same if obstacle is not currently marked on blocking-map
	if (!collidee->IsBlocking())
		return true;
	// supcom (FAC-002 v7 R13): the factory that built a unit does not block it while the unit's centre is inside its footprint, so it
	// paths out through the side; only that factory and only while inside (outside, it blocks as for every other unit)
	if (collider->unit != nullptr && collider->moveDef != nullptr) {
		const CUnit* u = static_cast<const CUnit*>(collider->unit);   // a mover with a move def is a unit
		// Features have an independent id space. A matching rock is still an obstacle.
		if (u->exitFactoryId == collidee->id && collidee->id >= 0) {
			if (const CUnit* f = dynamic_cast<const CUnit*>(collidee); f != nullptr && SupComFactoryPad::Inside(f, u))
				return true;
		}
	}

	// KT1 hook: a submarine and another mover by their layers, not by the heights below: a long hull at full depth reaches up to the ships
	if (collider->unit != nullptr && collider->moveDef != nullptr && collidee->moveDef != nullptr
			&& (collider->moveDef->isSubmarine || collidee->moveDef->isSubmarine)) {
		if (CSupComGroundMoveType::DivedPast(collider->unit, collidee))
			return true;
		// two ships on one layer do meet, also while one is on its way down or up
		if (collider->moveDef->speedModClass == MoveDef::Ship && collidee->moveDef->speedModClass == MoveDef::Ship)
			return false;
	}

	// remaining conditions under which obstacle does NOT block unit
	// only reachable from stand-alone PE invocations or GameHelper
	//   1.
	//      unit is a submarine, obstacle sticks out above-water
	//      (and not itself flagged as a submarine) *OR* unit is
	//      not a submarine and obstacle is (fully under-water or
	//      flagged as a submarine)
	//
	//      NOTE:
	//        do we want to allow submarines to pass underneath
	//        any obstacle even if it is 99% submerged already?
	//
	//        will cause stacking for submarines that are *not*
	//        explicitly flagged as such in their MoveDefs
	//
	// note that these condition(s) can lead to a certain degree of
	// clipping: for full 3D accuracy the height of the MoveDef's
	// owner would need to be accessible, but the path-estimator
	// defs are not tied to any collider instances
	//
	if ( !collider->IsHeightChecksEnabled() ) {
		const bool colliderIsSub = collider->moveDef->isSubmarine;
		const bool collideeIsSub = collidee->moveDef != nullptr && collidee->moveDef->isSubmarine;

		if (colliderIsSub)
			return (!collidee->IsUnderWater() && !collideeIsSub);

		// we don't have height information here so everything above and below water is going to be
		// considered blocking when the unit moveDef is amphibious.
		if (collider->moveDef->followGround)
			return false;

		return (collidee->IsUnderWater() || collideeIsSub);
	}

	// simple case: if unit and obstacle have non-zero
	// vertical separation as measured by their (model)
	// heights, unit can in theory always pass obstacle
	//
	// this allows (units marked as) submarines to both
	// *pass* and *short-range path* underneath floating
	// DT, or ships to P&SRP over underwater structures
	//
	// specifically restricted to units *inside* water
	// because it can have the unwanted side-effect of
	// enabling the PFS to generate paths for units on
	// steep slopes *through* obstacles, either higher
	// up or lower down
	//
	if (collider->IsInWater() && collidee->IsInWater()) {
		float colliderHeight = (collider->moveDef != nullptr) ? collider->moveDef->height : math::fabs(collider->unit->height);
		if ((collider->pos.y + colliderHeight) < collidee->pos.y)
			return true;

		float collideeHeight = (collidee->moveDef != nullptr) ? collidee->moveDef->height : math::fabs(collidee->height);
		if ((collidee->pos.y + collideeHeight) < collider->pos.y)
			return true;
	}
	return false;
}

CMoveMath::BlockType CMoveMath::ObjectBlockType(const CSolidObject* collidee, const MoveTypes::CheckCollisionQuery* collider)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (IsNonBlocking(collidee, collider))
		return BLOCK_NONE;

	if (collidee->immobile)
		return ((CrushResistant(*(collider->moveDef), collidee))? BLOCK_STRUCTURE: BLOCK_NONE);

	// mobile obstacle, must be a unit
	const CUnit* u = static_cast<const CUnit*>(collidee);
	const AMoveType* mt = u->moveType;

	// if moving, unit is probably following a path
	if (u->IsMoving())
		return BLOCK_MOVING;

	// not moving and not pushable, treat as blocking
	if (mt->IsPushResistant())
		return BLOCK_STRUCTURE;

	// KT1 hook: WORKER-ROUND, a unit that stands and works is planned round as an idle one, as the look ahead does (SupComStandingUnit);
	// BUSY is left for one on its way that is held up for a moment. The original engine had every unit with orders, or being built, BUSY
	return (KT1::Core::Move::StandsInWay(u->IsIdle(), mt->progressState == AMoveType::Active)? BLOCK_MOBILE: BLOCK_MOBILE_BUSY);
}

CMoveMath::BlockType CMoveMath::SquareIsBlocked(const MoveDef& moveDef, int xSquare, int zSquare, MoveTypes::CheckCollisionQuery* collider)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (static_cast<unsigned>(xSquare) >= mapDims.mapx || static_cast<unsigned>(zSquare) >= mapDims.mapy)
		return BLOCK_IMPASSABLE;

	collider->UpdateElevationForPos(int2(xSquare, zSquare));
	BlockType r = BLOCK_NONE;

	const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(zSquare * mapDims.mapx + xSquare);

	for (size_t i = 0, n = cell.size(); i < n; i++) {
		r |= ObjectBlockType(cell[i], collider);
	}

	return r;
}

CMoveMath::BlockType CMoveMath::RangeIsBlocked(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int thread)
{
	RECOIL_DETAILED_TRACY_ZONE;
	xmin = std::max(xmin,                0);
	zmin = std::max(zmin,                0);
	xmax = std::min(xmax, mapDims.mapx - 1);
	zmax = std::min(zmax, mapDims.mapy - 1);

	const int tempNum = gs->GetMtTempNum(thread);
	return CMoveMath::RangeIsBlockedMt(xmin, xmax, zmin, zmax, collider, tempNum, thread);
}

// the cases of ObjectBlockType that are never BLOCK_STRUCTURE, without what depends on the footprint's place (IsNonBlocking: decks, water)
bool CMoveMath::SquareMayHoldStructure(int square, const MoveTypes::CheckCollisionQuery* collider)
{
	const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(square);

	for (size_t i = 0, n = cell.size(); i < n; i++) {
		const CSolidObject* o = cell[i];

		if (o == collider->unit)
			continue;
		if (o->immobile) {
			if (CrushResistant(*(collider->moveDef), o))
				return true;
			continue;
		}

		const CUnit* u = dynamic_cast<const CUnit*>(o);

		if (u == nullptr || (u->moveType->IsPushResistant() && !u->IsMoving()))
			return true;
	}
	return false;
}

// a mobile unit that others may push is never a structure (ObjectBlockType), so nothing else of it is asked: another thread may be writing
// its place (StepAhead.h)
CMoveMath::BlockType CMoveMath::IsBlockedStructure(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread)
{
	MoveTypes::CheckCollisionQuery query = (collider != nullptr)
			? MoveTypes::CheckCollisionQuery(collider)
			: MoveTypes::CheckCollisionQuery(&moveDef);
	query.UpdateElevationForPos(int2{xSquare, zSquare});

	const int xmin = std::max(xSquare - moveDef.xsizeh, 0), xmax = std::min(xSquare + moveDef.xsizeHi, mapDims.mapx - 1);
	const int zmin = std::max(zSquare - moveDef.zsizeh, 0), zmax = std::min(zSquare + moveDef.zsizeHi, mapDims.mapy - 1);
	const int tempNum = gs->GetMtTempNum(thread);

	for (int z = zmin; z <= zmax; z = KT1::Core::Move::NextFootprintSquare(z)) {
		for (int x = xmin; x <= xmax; x = KT1::Core::Move::NextFootprintSquare(x)) {
			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);

			for (size_t i = 0, n = cell.size(); i < n; i++) {
				CSolidObject* o = cell[i];

				if (!o->immobile && !static_cast<const CUnit*>(o)->moveType->IsPushResistant())
					continue;
				if (o->mtTempNum[thread] == tempNum)
					continue;

				o->mtTempNum[thread] = tempNum;

				if ((ObjectBlockType(o, &query) & BLOCK_STRUCTURE) != 0)
					return BLOCK_STRUCTURE;
			}
		}
	}

	return BLOCK_NONE;
}

CMoveMath::BlockType CMoveMath::RangeIsBlockedTempNum(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int tempNum, int thread)
{
	RECOIL_DETAILED_TRACY_ZONE;
	xmin = std::max(xmin,                0);
	zmin = std::max(zmin,                0);
	xmax = std::min(xmax, mapDims.mapx - 1);
	zmax = std::min(zmax, mapDims.mapy - 1);

	return CMoveMath::RangeIsBlockedHashedMt(xmin, xmax, zmin, zmax, collider, tempNum, thread);
}


CMoveMath::BlockType CMoveMath::RangeIsBlockedMt(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int tempNum, int thread)
{
	RECOIL_DETAILED_TRACY_ZONE;
	BlockType ret = BLOCK_NONE;

	// footprints are point-symmetric around <xSquare, zSquare>
	for (int z = zmin; z <= zmax; z = KT1::Core::Move::NextFootprintSquare(z)) {
		const int zOffset = z * mapDims.mapx;

		for (int x = xmin; x <= xmax; x = KT1::Core::Move::NextFootprintSquare(x)) {
			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(zOffset + x);

			for (size_t i = 0, n = cell.size(); i < n; i++) {
				CSolidObject* collidee = cell[i];

				if (collidee->mtTempNum[thread] == tempNum)
					continue;

				collidee->mtTempNum[thread] = tempNum;

				if (((ret |= ObjectBlockType(collidee, collider)) & BLOCK_STRUCTURE) == 0)
					continue;

				return ret;
			}
		}
	}

	return ret;
}


static std::array<spring::unordered_map<CSolidObject*, CMoveMath::BlockType>, ThreadPool::MAX_THREADS> blockMaps;
static std::array<int, ThreadPool::MAX_THREADS> lastTempNums;

// Called by GeneralMoveSystem::Init()
void CMoveMath::InitRangeIsBlockedHashes() {
	for (auto& blockMap : blockMaps) {
		blockMap.reserve(10);
	}
	for (auto& lastTempNum : lastTempNums) {
		lastTempNum = -1;
	}
}

CMoveMath::BlockType CMoveMath::RangeIsBlockedHashedMt(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int tempNum, int thread)
{
	RECOIL_DETAILED_TRACY_ZONE;
	BlockType ret = BLOCK_NONE;

	spring::unordered_map<CSolidObject*, CMoveMath::BlockType>& blockMap = blockMaps[thread];
	int& lastTempNum = lastTempNums[thread];

	if (lastTempNum != tempNum){
		blockMap.clear();
		lastTempNum = tempNum;
	}

	// footprints are point-symmetric around <xSquare, zSquare>
	for (int z = zmin; z <= zmax; z = KT1::Core::Move::NextFootprintSquare(z)) {
		const int zOffset = z * mapDims.mapx;

		for (int x = xmin; x <= xmax; x = KT1::Core::Move::NextFootprintSquare(x)) {
			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(zOffset + x);

			for (size_t i = 0, n = cell.size(); i < n; i++) {
				CSolidObject* collidee = cell[i];
  
				auto blockMapResult = blockMap.find(collidee);
				if (blockMapResult == blockMap.end()) {
					blockMapResult = blockMap.emplace(collidee, ObjectBlockType(collidee, collider)).first;
				}

				ret |= blockMapResult->second;

				if ((ret & BLOCK_STRUCTURE) == 0)
					continue;

				return ret;
			}
		}
	}

	return ret;
}

// supcom (PTH-008 v4 R3, R4c; G0-PTHSLIDE [crowd_short]: a crowd of four standing units on the line was gone round on one
// side, never driven into): two or more standing units on a straight line make it a crowd's line, which the raw search, the
// direct steer and the path smoothing leave to the default search (it goes round them). One standing unit stays the slide's
// (PTH-008 R1, R2). Units are compared by pointer for equality only, never ordered: the same count on every client.
bool CMoveMath::SupComCrowdLineOn()
{
	// default 0 (2026-12-06): it did not make C or D4 go round (L15219: the crowd check saw one unit within half the mover's
	// width, nearest 4.0 elmos) and it cost PTH-002-E's corridor 23 -> 50 frames of stop (L15233); 1 turns it on
	static const SupComSimSwitch::Switch on{"SupComCrowdLine", false};
	return on;
}

bool CMoveMath::SupComStepGapOn()
{
	static const SupComSimSwitch::Switch on{"SupComStepGap", true};
	return on;
}

// L15201 (PTH-008-E, tank planner footprint 1 x 1): waypoints (1792, 600) -> (1808, 600) jumped the wall square centred at
// (1804, 604); the move type then refused the step at the wall ("step refused by a structure") and the order never ended.
// Node steps are 2 squares, so a gap between the footprints is at most 1 square in each axis: the footprint at the
// midpoint covers it. Squares with no object need no collision query (most steps).
CMoveMath::BlockType CMoveMath::SupComStepGapType(const MoveDef& moveDef, int2 prevSqr, int2 newSqr, const CSolidObject* collider, const MoveTypes::CheckCollisionQuery* origin)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!KT1::Core::Move::StepLeavesGap(newSqr.x - prevSqr.x, newSqr.y - prevSqr.y, moveDef.xsize, moveDef.zsize))
		return BLOCK_NONE;

	const int2 mid = {(prevSqr.x + newSqr.x) / 2, (prevSqr.y + newSqr.y) / 2};
	const int xmin = std::max(mid.x - moveDef.xsizeh,                0);
	const int zmin = std::max(mid.y - moveDef.zsizeh,                0);
	const int xmax = std::min(mid.x + moveDef.xsizeHi, mapDims.mapx - 1);
	const int zmax = std::min(mid.y + moveDef.zsizeHi, mapDims.mapy - 1);

	bool occupied = false;
	for (int z = zmin; z <= zmax && !occupied; z++) {
		for (int x = xmin; x <= xmax && !occupied; x++) {
			occupied = (groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x).size() != 0);
		}
	}
	if (!occupied)
		return BLOCK_NONE;

	BlockType ret = BLOCK_NONE;
	MoveTypes::CheckCollisionQuery colliderInfo = origin ? *origin : (collider != nullptr)
			? MoveTypes::CheckCollisionQuery(collider)
			: MoveTypes::CheckCollisionQuery(&moveDef);
	colliderInfo.UpdateElevationForPos(mid);

	for (int z = zmin; z <= zmax; z++) {
		for (int x = xmin; x <= xmax; x++) {
			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);
			for (size_t i = 0, n = cell.size(); i < n; i++) {
				if (((ret |= ObjectBlockType(cell[i], &colliderInfo)) & BLOCK_STRUCTURE) != 0)
					return ret;
			}
		}
	}
	return ret;
}

bool CMoveMath::SupComStandingUnit(const CSolidObject* o, const CSolidObject* owner)
{
	if (o == owner || o->moveDef == nullptr || !o->IsBlocking() || CSupComGroundMoveType::DivedPast(o, owner))
		return false;
	const CUnit* u = static_cast<const CUnit*>(o); // a solid object with a move def is a unit
	return (!u->IsMoving() && u->moveType != nullptr && u->moveType->progressState != AMoveType::Active);
}

bool CMoveMath::SupComStanderOn(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* owner)
{
	const int x0 = xSquare - moveDef.xsizeh, x1 = xSquare + moveDef.xsizeHi;
	const int z0 = zSquare - moveDef.zsizeh, z1 = zSquare + moveDef.zsizeHi;

	MoveTypes::CheckCollisionQuery query = (owner != nullptr)? MoveTypes::CheckCollisionQuery(owner): MoveTypes::CheckCollisionQuery(&moveDef);
	query.UpdateElevationForPos(int2(xSquare, zSquare));

	// what stands across an edge is on the ground map at most a square off
	for (int z = std::max(z0 - 1, 0); z <= std::min(z1 + 1, mapDims.mapy - 1); z++) {
		for (int x = std::max(x0 - 1, 0); x <= std::min(x1 + 1, mapDims.mapx - 1); x++) {
			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);

			for (size_t i = 0, n = cell.size(); i < n; i++) {
				const CSolidObject* o = cell[i];

				if (SupComStandingUnit(o, owner) && (ObjectBlockType(o, &query) & BLOCK_MOBILE) != 0
						&& KT1::Core::Move::StandsOnSquares(o->pos.x / SQUARE_SIZE, o->moveDef->xsize * 0.5f, x0, x1)
						&& KT1::Core::Move::StandsOnSquares(o->pos.z / SQUARE_SIZE, o->moveDef->zsize * 0.5f, z0, z1))
					return true;
			}
		}
	}
	return false;
}

// squared distance between the segment a-b and the axis-aligned rectangle (cx, cz) +- (hx, hz); 0 when they meet
float CMoveMath::SupComSegRectDistSq(const float3& a, const float3& b, float cx, float cz, float hx, float hz)
{
	const float x0 = cx - hx, x1 = cx + hx, z0 = cz - hz, z1 = cz + hz;
	const float dx = b.x - a.x, dz = b.z - a.z;

	// Liang-Barsky: does the segment enter the rectangle?
	float t0 = 0.0f, t1 = 1.0f;
	const auto clip = [&](float p, float q) {
		if (p == 0.0f)
			return (q >= 0.0f);
		const float r = q / p;
		if (p < 0.0f) {
			if (r > t1) return false;
			if (r > t0) t0 = r;
		} else {
			if (r < t0) return false;
			if (r < t1) t1 = r;
		}
		return true;
	};
	if (clip(-dx, a.x - x0) && clip(dx, x1 - a.x) && clip(-dz, a.z - z0) && clip(dz, z1 - a.z))
		return 0.0f;

	// apart: the nearest pair is a segment end and the rectangle, or a rectangle corner and the segment
	const auto pointRect = [&](float px, float pz) {
		const float ex = std::max(std::max(x0 - px, 0.0f), px - x1);
		const float ez = std::max(std::max(z0 - pz, 0.0f), pz - z1);
		return ex * ex + ez * ez;
	};
	const float len2 = dx * dx + dz * dz;
	const auto pointSeg = [&](float px, float pz) {
		float t = (len2 > 0.0f)? (((px - a.x) * dx + (pz - a.z) * dz) / len2): 0.0f;
		t = std::clamp(t, 0.0f, 1.0f);
		const float ex = a.x + dx * t - px;
		const float ez = a.z + dz * t - pz;
		return ex * ex + ez * ez;
	};
	float d = std::min(pointRect(a.x, a.z), pointRect(b.x, b.z));
	d = std::min(d, std::min(pointSeg(x0, z0), pointSeg(x1, z0)));
	d = std::min(d, std::min(pointSeg(x0, z1), pointSeg(x1, z1)));
	return d;
}

int CMoveMath::SupComStandingNearLine(const CSolidObject* owner, const float3& a, const float3& b, float halfWidth, int stopAt, SupComLineDiag* diag)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float3 d = (b - a) * XZVector;
	const int steps = std::max(1, int(d.Length2D() / SQUARE_SIZE) + 1);
	// a footprint nearer than halfWidth to the line has a square within this of a sample (samples one square apart)
	const float r = halfWidth + SQUARE_SIZE * 0.5f;
	const float limitSq = halfWidth * halfWidth;

	// only the counted units are remembered (a unit spans several squares): no cap on the objects looked at
	constexpr int MAX_COUNTED = 16;
	stopAt = std::clamp(stopAt, 1, MAX_COUNTED);
	const CSolidObject* counted[MAX_COUNTED];
	int count = 0;

	for (int i = 0; i <= steps; i++) {
		const float3 p = a + d * (float(i) / steps);
		const int sx0 = std::clamp(int((p.x - r) / SQUARE_SIZE), 0, mapDims.mapxm1);
		const int sx1 = std::clamp(int((p.x + r) / SQUARE_SIZE), 0, mapDims.mapxm1);
		const int sz0 = std::clamp(int((p.z - r) / SQUARE_SIZE), 0, mapDims.mapym1);
		const int sz1 = std::clamp(int((p.z + r) / SQUARE_SIZE), 0, mapDims.mapym1);

		for (int z = sz0; z <= sz1; z++) {
			for (int x = sx0; x <= sx1; x++) {
				const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);

				for (size_t k = 0, n = cell.size(); k < n; k++) {
					const CSolidObject* o = cell[k];
					if (diag != nullptr)
						diag->objects++;
					if (!SupComStandingUnit(o, owner))
						continue;
					if (std::find(counted, counted + count, o) != counted + count)
						continue;
					const float hx = o->xsize * SQUARE_SIZE * 0.5f;
					const float hz = o->zsize * SQUARE_SIZE * 0.5f;
					const float dSq = SupComSegRectDistSq(a, b, o->pos.x, o->pos.z, hx, hz);
					if (diag != nullptr) {
						diag->standing++;
						if (diag->nearestSq < 0.0f || dSq < diag->nearestSq)
							diag->nearestSq = dSq;
					}
					if (dSq >= limitSq)
						continue;
					counted[count++] = o;
					if (count >= stopAt)
						return count;
				}
			}
		}
	}
	return count;
}

void CMoveMath::FloodFillRangeIsBlocked(const MoveDef& moveDef, const CSolidObject* collider, const SRectangle& areaToSample, std::vector<std::uint8_t>& results, int thread)
{
	RECOIL_DETAILED_TRACY_ZONE;
	spring::unordered_map<CSolidObject*, CMoveMath::BlockType>& blockMap = blockMaps[thread];
	blockMap.clear();

	results.clear();
	results.reserve(areaToSample.GetArea());

	MoveTypes::CheckCollisionQuery colliderInfo = (collider != nullptr)
			? MoveTypes::CheckCollisionQuery(collider)
			: MoveTypes::CheckCollisionQuery(&moveDef, {float(areaToSample.x1*SQUARE_SIZE), 0.f, float(areaToSample.z1*SQUARE_SIZE)});

	for (int z = areaToSample.z1; z < areaToSample.z2; ++z) {
		const int zOffset = z * mapDims.mapx;

		for (int x = areaToSample.x1; x < areaToSample.x2; ++x) {
			const CGroundBlockingObjectMap::BlockingMapCell& cell = groundBlockingObjectMap.GetCellUnsafeConst(zOffset + x);
			BlockType ret = BLOCK_NONE;

			for (size_t i = 0, n = cell.size(); i < n; i++) {
				CSolidObject* collidee = cell[i];

				auto blockMapResult = blockMap.find(collidee);
				if (blockMapResult == blockMap.end()) {
					blockMapResult = blockMap.emplace(collidee, ObjectBlockType(collidee, &colliderInfo)).first;
				}

				ret |= blockMapResult->second;

				if ((ret & BLOCK_STRUCTURE) != 0)
					break;
			}
			results.emplace_back(ret);
		}
	}
}

bool CMoveMath::RangeHasExitOnly(int xmin, int xmax, int zmin, int zmax, const ObjectCollisionMapHelper& object) {
	for (int z = zmin; z <= zmax; z = KT1::Core::Move::NextFootprintSquare(z)) {
		for (int x = xmin; x <= xmax; x = KT1::Core::Move::NextFootprintSquare(x))
			if (object.IsExitOnlyAt(x, z)) return true;
	}
	return false;
}

