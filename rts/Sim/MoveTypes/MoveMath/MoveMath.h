/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MOVEMATH_H
#define MOVEMATH_H

#include "Map/ReadMap.h"
#include "Sim/Misc/YardmapStatusEffectsMap.h"
#include "Sim/Objects/SolidObject.h"
#include "System/float3.h"
#include "System/Misc/BitwiseEnum.h"

struct MoveDef;
class CSolidObject;
class CUnit;

namespace MoveTypes {
	struct CheckCollisionQuery {
		static constexpr float POS_Y_UNAVAILABLE = std::numeric_limits<float>::infinity();

		CheckCollisionQuery(const CSolidObject* ref);
		CheckCollisionQuery(const MoveDef* refMoveDef)
			: moveDef(refMoveDef)
		{}

		CheckCollisionQuery(const MoveDef* refMoveDef, float3 testPos);

		void UpdateElevationForPos(float3 newPos) { UpdateElevationForPos({int(pos.x / SQUARE_SIZE), int(pos.z / SQUARE_SIZE)}); };
		void UpdateElevationForPos(int2 sqr);

		bool    HasPhysicalStateBit(unsigned int bit) const { return ((physicalState & bit) != 0); }
		void    SetPhysicalStateBit(unsigned int bit) { unsigned int ps = physicalState; ps |= ( bit); physicalState = static_cast<CSolidObject::PhysicalState>(ps); }
		void  ClearPhysicalStateBit(unsigned int bit) { unsigned int ps = physicalState; ps &= (~bit); physicalState = static_cast<CSolidObject::PhysicalState>(ps); }
		bool IsInWater() const { return (HasPhysicalStateBit(CSolidObject::PhysicalState::PSTATE_BIT_INWATER)); }
		void DisableHeightChecks() { pos.y = POS_Y_UNAVAILABLE; }
		bool IsHeightChecksEnabled() const { return pos.y != MoveTypes::CheckCollisionQuery::POS_Y_UNAVAILABLE; }

		const CSolidObject* unit = nullptr;
		const MoveDef* moveDef = nullptr;
		float3 pos = {0.f, POS_Y_UNAVAILABLE, 0.f};
		CSolidObject::PhysicalState physicalState = CSolidObject::PhysicalState(CSolidObject::PhysicalState::PSTATE_BIT_ONGROUND);
		bool inExitOnlyZone = false;
	};
}


class CMoveMath {
	CR_DECLARE(CMoveMath)

protected:
	static float GroundSpeedMod(const MoveDef& moveDef, float height, float slope);
	static float GroundSpeedMod(const MoveDef& moveDef, float height, float slope, float dirSlopeMod);
	static float HoverSpeedMod(const MoveDef& moveDef, float height, float slope);
	static float HoverSpeedMod(const MoveDef& moveDef, float height, float slope, float dirSlopeMod);
	static float ShipSpeedMod(const MoveDef& moveDef, float height, float slope);
	static float ShipSpeedMod(const MoveDef& moveDef, float height, float slope, float dirSlopeMod);

public:
	// gives the y-coordinate the unit will "stand on"
	static float yLevel(const MoveDef& moveDef, const float3& pos);
	static float yLevel(const MoveDef& moveDef, int xSquare, int zSquare);

public:
	enum BlockTypes {
		BLOCK_NONE        = 0,
		BLOCK_MOVING      = 1,
		BLOCK_MOBILE      = 2,
		BLOCK_MOBILE_BUSY = 4,
		BLOCK_STRUCTURE   = 8,
		BLOCK_IMPASSABLE  = 24, // := 16 | BLOCK_STRUCTURE;
		BLOCK_MOBILE_BETWEEN = 32 // KT1 hook: the path search's own, a standing unit between two nodes (SupComStepGapType)
	};
	typedef Bitwise::BitwiseEnum<BlockTypes> BlockType;


	// returns a speed-multiplier for given position or data
	static float GetPosSpeedMod(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare);
	static float GetPosSpeedMod(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare, float3 moveDir);
	static float GetPosSpeedMod(const MoveDef& moveDef, const float3& pos){
		return (GetPosSpeedMod(moveDef, pos.x / SQUARE_SIZE, pos.z / SQUARE_SIZE));
	}
	static float GetPosSpeedMod(const MoveDef& moveDef, const float3& pos, const float3& moveDir){
		return (GetPosSpeedMod(moveDef, pos.x / SQUARE_SIZE, pos.z / SQUARE_SIZE, moveDir));
	}
	static float GetPosSpeedMod(const MoveDef& moveDef, unsigned squareIndex);

	// KT1 hook: W021. GetPosSpeedMod(moveDef, xSquare, zSquare) == 0, found from fewer maps where the ground is dry and not steep
	static bool GroundShut(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare);

	// supcom (parity rows MO5a, MO12): GetPosSpeedMod for a unit whose centre is in this square: 0 unless all the squares under
	// its class's path cells are open to it (deep enough for a ship, not too steep or deep for a giant on land). For tests of the centre square only; a loop over the footprint keeps GetPosSpeedMod.
	static float GetPathSpeedMod(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare);
	static float GetPathSpeedMod(const MoveDef& moveDef, const float3& pos) {
		return (GetPathSpeedMod(moveDef, pos.x / SQUARE_SIZE, pos.z / SQUARE_SIZE));
	}

	// supcom (DS-000255): the slope a class sees in a square; above moveDef.maxSlope the square is blocked
	static float ClassSlope(const MoveDef& moveDef, unsigned xSquare, unsigned zSquare);
	static float ClassSlope(const MoveDef& moveDef, const float3& pos);
	static bool SupComAdjacentSlopeOn();

	// tells whether a position is blocked (inaccessible for a given object's MoveDef)
	static inline BlockType IsBlocked(const MoveDef& moveDef, const float3& pos, const CSolidObject* collider, int thread);
	static inline BlockType IsBlocked(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread);
	static BlockType IsBlockedNoSpeedModCheck(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread);
	static BlockType IsBlockedNoSpeedModCheckDiff(const MoveDef& moveDef, int2 prevSqr, int2 newSqr, const CSolidObject* collider, int thread = 0, const MoveTypes::CheckCollisionQuery* origin = nullptr);
	static inline BlockType IsBlockedStructure(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread);

	// checks whether an object (collidee) is non-crushable by the given MoveDef
	/// supcom (04-048): this mover treats that object, a structure, as not there
	static bool IgnoresStructure(const MoveDef& colliderMD, const CSolidObject* collidee);
	static bool CrushResistant(const MoveDef& colliderMD, const CSolidObject* collidee);
	// checks whether an object (collidee) is non-blocking for the given MoveDef
	// (eg. would return true for a submarine's moveDef vs. a surface ship object)
	static bool IsNonBlocking(const CSolidObject* collidee, const MoveTypes::CheckCollisionQuery* collider);
	// raised platforms (03-056): the deck unit at pos (nearest immobile, alive owner with quads
	// within reach; self left out), or nullptr; the mover's selected platform
	static const CUnit* SupComRaisedPlatformAt(const CUnit* self, const float3& pos, float reach);

	// check how this unit blocks its squares
	static BlockType ObjectBlockType(const CSolidObject* collidee, const MoveTypes::CheckCollisionQuery* collider);

	// checks if a single square is accessible for any object which uses the given MoveDef
	static BlockType SquareIsBlocked(const MoveDef& moveDef, int xSquare, int zSquare, MoveTypes::CheckCollisionQuery* collider);
	static BlockType SquareIsBlocked(const MoveDef& moveDef, const float3& pos, MoveTypes::CheckCollisionQuery* collider) {
		return (SquareIsBlocked(moveDef, pos.x / SQUARE_SIZE, pos.z / SQUARE_SIZE, collider));
	}
	static BlockType RangeIsBlocked(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int thread = 0);
	// KT1 hook: false: whatever stands on this square, RangeIsBlocked gives no BLOCK_STRUCTURE for it, at any place of this collider's footprint
	static bool SquareMayHoldStructure(int square, const MoveTypes::CheckCollisionQuery* collider);
	static BlockType RangeIsBlockedTempNum(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int tempNum, int thread = 0);

	static BlockType RangeIsBlockedMt(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int magicNumber, int thread = 0);

	static void InitRangeIsBlockedHashes();
	static BlockType RangeIsBlockedHashedMt(int xmin, int xmax, int zmin, int zmax, const MoveTypes::CheckCollisionQuery* collider, int magicNumber, int thread = 0);

	static void FloodFillRangeIsBlocked(const MoveDef& moveDef, const CSolidObject* collider, const SRectangle& areaToSample, std::vector<std::uint8_t>& results, int thread);

	static bool RangeHasExitOnly(int xmin, int xmax, int zmin, int zmax, const ObjectCollisionMapHelper& object);

	// supcom (PTH-008 v4 R3, R4c): standing units (not moving, no active move) whose footprints come nearer than halfWidth to
	// the segment a-b, the owner left out, each counted once; the count stops at stopAt. Switch SupComCrowdLine (default 0)
	// diag (optional): objects looked at, standing units among them, the nearest standing unit's squared distance
	struct SupComLineDiag { int objects = 0; int standing = 0; float nearestSq = -1.0f; };
	static int SupComStandingNearLine(const CSolidObject* owner, const float3& a, const float3& b, float halfWidth, int stopAt, SupComLineDiag* diag = nullptr);
	static bool SupComCrowdLineOn();
	// a unit standing for the crowd tests above: blocking, with a move def, not moving and no active move
	static bool SupComStandingUnit(const CSolidObject* o, const CSolidObject* owner);
	// a standing unit on the footprint at the square, by where it really stands (KT1::Core::Move::StandsOnSquares). The ground map holds whole
	// squares, so one that stands across two is found on one of them only
	static bool SupComStanderOn(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* owner);
	// squared distance between the segment a-b and the axis-aligned rectangle (cx, cz) +- (hx, hz); 0 when they meet
	static float SupComSegRectDistSq(const float3& a, const float3& b, float cx, float cz, float hx, float hz);

	// supcom (PTH-008 v4 R5, case E): the max-res search steps PATH_NODE_SPACING (2) squares and tests only the new node's
	// footprint, so a footprint narrower than the step leaves the squares between two nodes untested. When the two footprints
	// leave a gap: what stands on the footprint halfway between them, else nothing. Switch SupComStepGap (default 1)
	static BlockType SupComStepGapType(const MoveDef& moveDef, int2 prevSqr, int2 newSqr, const CSolidObject* collider, const MoveTypes::CheckCollisionQuery* origin = nullptr);
	static bool SupComStepGapOn();

public:
	static bool noHoverWaterMove;
	static float waterDamageCost;
};


/* Check if a given square-position is accessible by the MoveDef footprint. */
inline CMoveMath::BlockType CMoveMath::IsBlocked(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread)
{
	if (GetPathSpeedMod(moveDef, xSquare, zSquare) == 0.0f)
		return BLOCK_IMPASSABLE;

	return (IsBlockedNoSpeedModCheck(moveDef, xSquare, zSquare, collider, thread));
}

/* Converts a point-request into a square-positional request. */
inline CMoveMath::BlockType CMoveMath::IsBlocked(const MoveDef& moveDef, const float3& pos, const CSolidObject* collider, int thread)
{
	return (IsBlocked(moveDef, pos.x / SQUARE_SIZE, pos.z / SQUARE_SIZE, collider, thread));
}

inline CMoveMath::BlockType CMoveMath::IsBlockedStructure(const MoveDef& moveDef, int xSquare, int zSquare, const CSolidObject* collider, int thread) {
	return (IsBlockedNoSpeedModCheck(moveDef, xSquare, zSquare, collider, thread) & BLOCK_STRUCTURE);
}

#endif

