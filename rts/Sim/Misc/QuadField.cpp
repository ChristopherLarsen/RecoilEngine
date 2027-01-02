/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include <cmath>

#include "QuadField.h"
#include "Game/KT1/Core/Placement/CellAt.h"
#include "Game/KT1/Core/Move/CrowdOutside.h" // KT1 hook: march cost
#include "Game/KT1/Core/Move/SpeedChoices.h" // KT1 hook: march cost
#include "Map/ReadMap.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/ContainerUtil.h"
#include "System/Log/ILog.h"
#include "System/Threading/ThreadPool.h"
#include "System/Threading/SharedGuard.h" // KT1: reports shared changes made in threaded loops

#ifndef UNIT_TEST
	#include "Sim/Features/Feature.h"
	#include "Sim/Projectiles/Projectile.h"
	#include "Sim/Units/Unit.h"
	#include "Sim/Weapons/PlasmaRepulser.h"
	#include "Game/KT1/Core/Common/MidRect.h" // KT1 hook: DS-000146
	#include "Game/KT1/Core/Projectiles/HitBox.h" // KT1 hook: HIT-QUAD
	#include "Game/KT1/Core/Damage/BlastArea.h" // KT1 hook: HIT-AREA
#endif

#include "System/Misc/TracyDefs.h"

using KT1::Core::Placement::CellAt;

CR_BIND(CQuadField, )
CR_REG_METADATA(CQuadField, (
	CR_MEMBER(baseQuads),
	CR_MEMBER(numQuadsX),
	CR_MEMBER(numQuadsZ),
	CR_MEMBER(quadSizeX),
	CR_MEMBER(quadSizeZ),
	CR_MEMBER(invQuadSize),

	CR_IGNORED(allyTeamCellUnits),
	CR_IGNORED(numCellsX),
	CR_IGNORED(numAllyTeams),

	CR_IGNORED(tempUnits),
	CR_IGNORED(tempFeatures),
	CR_IGNORED(tempProjectiles),
	CR_IGNORED(tempSolids),
	CR_IGNORED(tempQuads),
	CR_IGNORED(unitMirrors),

	CR_POSTLOAD(PostLoad)
))

CR_BIND(CQuadField::Quad, )
CR_REG_METADATA_SUB(CQuadField, Quad, (
	CR_MEMBER(units),
	CR_IGNORED(unitIds),
	CR_IGNORED(teamUnits),
	CR_MEMBER(features),
	CR_MEMBER(projectiles),
	CR_MEMBER(repulsers),

	CR_POSTLOAD(PostLoad)
))


CQuadField quadField;
//#define DEBUG_QUADFIELD

void CQuadField::Quad::PostLoad()
{
	RECOIL_DETAILED_TRACY_ZONE;
#ifndef UNIT_TEST
	Resize(teamHandler.ActiveAllyTeams());

	for (CUnit* unit: units) {
		spring::VectorInsertUnique(teamUnits[unit->allyteam], unit, false);
	}
#endif
}

void CQuadField::Init(int2 mapDims, int quadSize)
{
	RECOIL_DETAILED_TRACY_ZONE;
	quadSizeX = quadSize;
	quadSizeZ = quadSize;
	numQuadsX = (mapDims.x * SQUARE_SIZE) / quadSize;
	numQuadsZ = (mapDims.y * SQUARE_SIZE) / quadSize;

	assert(numQuadsX >= 1);
	assert(numQuadsZ >= 1);
	assert((mapDims.x * SQUARE_SIZE) % quadSize == 0);
	assert((mapDims.y * SQUARE_SIZE) % quadSize == 0);

	invQuadSize = {1.0f / quadSizeX, 1.0f / quadSizeZ};

	baseQuads.resize(numQuadsX * numQuadsZ);
	unitMirrors.resize(MAX_UNITS); // KT1; never grows, units keep pointers into it

	size_t threadCount = ThreadPool::GetNumThreads();

	for (size_t i = 0; i < threadCount; ++i) {
		tempQuads[i].ReserveAll(numQuadsX * numQuadsZ);
		tempQuads[i].ReleaseAll();
	}


#ifndef UNIT_TEST
	for (Quad& quad: baseQuads) {
		quad.Resize(teamHandler.ActiveAllyTeams());
	}

	CountTeamUnits();
#endif
}

void CQuadField::Kill()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// reuse quads when reloading
	// baseQuads.clear();
	for (Quad& quad: baseQuads) {
		quad.Clear();
	}

	std::fill(allyTeamCellUnits.begin(), allyTeamCellUnits.end(), 0);

	for (auto cache : tempUnits)
		cache.ReleaseAll();

	for (auto cache : tempFeatures)
		cache.ReleaseAll();

	tempProjectiles.ReleaseAll();

	for (auto cache : tempSolids)
		cache.ReleaseAll();

	for (auto cache : tempQuads)
		cache.ReleaseAll();
}


int2 CQuadField::WorldPosToQuadField(const float3 p) const
{
	return int2(
		KT1::Core::Placement::CellAt(p.x / quadSizeX, 0, numQuadsX - 1),
		KT1::Core::Placement::CellAt(p.z / quadSizeZ, 0, numQuadsZ - 1)
	);
}


int CQuadField::WorldPosToQuadFieldIdx(const float3 p) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return KT1::Core::Placement::CellAt(p.z / quadSizeZ, 0, numQuadsZ - 1) * numQuadsX + KT1::Core::Placement::CellAt(p.x / quadSizeX, 0, numQuadsX - 1);
}


#ifndef UNIT_TEST // ClampInBounds() is not linked
void CQuadField::GetQuads(QuadFieldQuery& qfq, float3 pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	pos.AssertNaNs();
	pos.ClampInBounds();
	qfq.quads = tempQuads[qfq.threadOwner].ReserveVector();

	const int2 min = WorldPosToQuadField(pos - radius);
	const int2 max = WorldPosToQuadField(pos + radius);

	if (max.y < min.y || max.x < min.x)
		return;

	// qsx and qsz are always equal
	const float maxSqLength = (radius + quadSizeX * 0.72f) * (radius + quadSizeZ * 0.72f);

	for (int z = min.y; z <= max.y; ++z) {
		for (int x = min.x; x <= max.x; ++x) {
			assert(x < numQuadsX);
			assert(z < numQuadsZ);
			const float3 quadPos = float3(x * quadSizeX + quadSizeX * 0.5f, 0, z * quadSizeZ + quadSizeZ * 0.5f);
			if (pos.SqDistance2D(quadPos) < maxSqLength) {
				qfq.quads->push_back(z * numQuadsX + x);
			}
		}
	}

	return;
}


void CQuadField::GetQuadsRectangle(QuadFieldQuery& qfq, const float3& mins, const float3& maxs)
{
	RECOIL_DETAILED_TRACY_ZONE;
	mins.AssertNaNs();
	maxs.AssertNaNs();
	qfq.quads = tempQuads[qfq.threadOwner].ReserveVector();

	const int2 min = WorldPosToQuadField(mins);
	const int2 max = WorldPosToQuadField(maxs);

	if (max.y < min.y || max.x < min.x)
		return;

	for (int z = min.y; z <= max.y; ++z) {
		for (int x = min.x; x <= max.x; ++x) {
			assert(x < numQuadsX);
			assert(z < numQuadsZ);
			qfq.quads->push_back(z * numQuadsX + x);
		}
	}

	return;
}
#endif // UNIT_TEST


/// note: this function got an UnitTest, check the tests/ folder!
void CQuadField::GetQuadsOnRay(QuadFieldQuery& qfq, const float3& start, const float3& dir, float length)
{
	RECOIL_DETAILED_TRACY_ZONE;
	dir.AssertNaNs();
	start.AssertNaNs();

	// callers may pass invalid lengths (see https://github.com/beyond-all-reason/RecoilEngine/issues/3018),
	// which violates the preconditions of std::clamp(t0, 0.0f, length) below and aborts on
	// hardened builds (_GLIBCXX_ASSERTIONS). Clamp to 0 instead, which routes execution
	// into the "special case" below and turns this into a zero-length ray query.
	if (!std::isfinite(length) || length < 0.0f) {
		LOG_L(L_ERROR, "[CQuadField::%s] invalid ray length %f (start=(%g,%g,%g) dir=(%g,%g,%g)), clamping to 0"
			, __func__, length, start.x, start.y, start.z, dir.x, dir.y, dir.z);
		length = 0.0f;
	}

	auto& queryQuads = *(qfq.quads = tempQuads[qfq.threadOwner].ReserveVector());

	const float3 to = start + (dir * length);

	const bool noXdir = (math::floor(start.x * invQuadSize.x) == math::floor(to.x * invQuadSize.x));
	const bool noZdir = (math::floor(start.z * invQuadSize.y) == math::floor(to.z * invQuadSize.y));


	// special case
	if (noXdir && noZdir) {
		queryQuads.push_back(WorldPosToQuadFieldIdx(start));
		assert(static_cast<unsigned>(queryQuads.back()) < baseQuads.size());
		return;
	}

	// prevent div0
	if (noZdir) {
		int startX = CellAt(start.x * invQuadSize.x, 0, numQuadsX - 1);
		int finalX = CellAt(   to.x * invQuadSize.x, 0, numQuadsX - 1);

		if (finalX < startX)
			std::swap(startX, finalX);

		assert(finalX < numQuadsX);

		const int row = CellAt(start.z * invQuadSize.y, 0, numQuadsZ - 1) * numQuadsX;

		for (unsigned x = startX; x <= finalX; x++) {
			queryQuads.push_back(row + x);
			assert(static_cast<unsigned>(queryQuads.back()) < baseQuads.size());
		}

		return;
	}


	// iterate z-range; compute which columns (x) are touched for each row (z)
	float startZuc = start.z * invQuadSize.y;
	float finalZuc =    to.z * invQuadSize.y;

	if (finalZuc < startZuc)
		std::swap(startZuc, finalZuc);

	const int startZ = CellAt(startZuc, 0, numQuadsZ - 1);
	const int finalZ = CellAt(finalZuc, 0, numQuadsZ - 1);

	assert(finalZ < quadSizeZ);

	const float invDirZ = 1.0f / dir.z;

	for (int z = startZ; z <= finalZ; z++) {
		float t0 = ((z    ) * quadSizeZ - start.z) * invDirZ;
		float t1 = ((z + 1) * quadSizeZ - start.z) * invDirZ;

		if ((startZuc < 0 && z == 0) || (startZuc >= numQuadsZ && z == finalZ))
			t0 = ((startZuc    ) * quadSizeZ - start.z) * invDirZ;

		if ((finalZuc < 0 && z == 0) || (finalZuc >= numQuadsZ && z == finalZ))
			t1 = ((finalZuc + 1) * quadSizeZ - start.z) * invDirZ;

		t0 = std::clamp(t0, 0.0f, length);
		t1 = std::clamp(t1, 0.0f, length);

		unsigned startX = CellAt((dir.x * t0 + start.x) * invQuadSize.x, 0, numQuadsX - 1);
		unsigned finalX = CellAt((dir.x * t1 + start.x) * invQuadSize.x, 0, numQuadsX - 1);

		if (finalX < startX)
			std::swap(startX, finalX);

		assert(finalX < numQuadsX);

		const int row = std::clamp(z, 0, numQuadsZ - 1) * numQuadsX;

		for (unsigned x = startX; x <= finalX; x++) {
			queryQuads.push_back(row + x);
			assert(static_cast<unsigned>(queryQuads.back()) < baseQuads.size());
		}
	}
}

#ifndef UNIT_TEST // needs GetQuadsRectangle()
// Test with wide ray that also extends width at the extremes.
void CQuadField::GetQuadsOnWideRay(QuadFieldQuery& qfq, const float3& start, const float3& dir, float length, float width)
{
	RECOIL_DETAILED_TRACY_ZONE;
	dir.AssertNaNs();
	start.AssertNaNs();

	// same rationale as GetQuadsOnRay above (see https://github.com/beyond-all-reason/RecoilEngine/issues/3018)
	if (!std::isfinite(length) || length < 0.0f) {
		LOG_L(L_ERROR, "[CQuadField::%s] invalid ray length %f (start=(%g,%g,%g) dir=(%g,%g,%g)), clamping to 0"
			, __func__, length, start.x, start.y, start.z, dir.x, dir.y, dir.z);
		length = 0.0f;
	}

	const float3 baseTo = start + (dir * length);

	const bool noZdir = (math::floor(start.z * invQuadSize.y) == math::floor(baseTo.z * invQuadSize.y));

	// special case, prevent div0.
	if (noZdir) {
		// Having noZdir will roughly result in a rectangle.
		float startX = start.x;
		float finalX = baseTo.x;
		if (finalX < startX)
			std::swap(startX, finalX);

		float startZ = start.z;
		float finalZ = baseTo.z;
		if (finalZ < startZ)
			std::swap(startZ, finalZ);

		const float3 mins(startX - width, 0, startZ - width);
		const float3 maxs(finalX + width, 0, finalZ + width);

		return GetQuadsRectangle(qfq, mins, maxs);
	}

	auto& queryQuads = *(qfq.quads = tempQuads[qfq.threadOwner].ReserveVector());

	// iterate z-range; compute which columns (x) are touched for each row (z)
	const float3 normDirPlanar = float3(dir.x, 0.0, dir.z).UnsafeNormalize();  // we already checked for unsafe cases before
	const float widthFactor = std::abs(normDirPlanar.z / dir.z) * width;

	// Start and stop a bit further to account for width
	const float3 to = baseTo + dir * widthFactor;
	length = (to - start).Length();

	// taking normDirPlanar.z since we want perpendicular proportion
	const float mapMarginX = std::abs(width * normDirPlanar.z);

	// From here on, basically a copy of the same section of GetQuadsOnRay, just here extending
	// startX and finalX with mapMarginX before converting to quad indexes and pushing each row.

	float startZuc = start.z * invQuadSize.y;
	float finalZuc =    to.z * invQuadSize.y;

	if (finalZuc < startZuc)
		std::swap(startZuc, finalZuc);

	const int startZ = CellAt(startZuc, 0, numQuadsZ - 1);
	const int finalZ = CellAt(finalZuc, 0, numQuadsZ - 1);

	assert(finalZ < quadSizeZ);

	const float invDirZ = 1.0f / dir.z;

	for (int z = startZ; z <= finalZ; z++) {
		float t0 = ((z    ) * quadSizeZ - start.z) * invDirZ;
		float t1 = ((z + 1) * quadSizeZ - start.z) * invDirZ;

		if ((startZuc < 0 && z == 0) || (startZuc >= numQuadsZ && z == finalZ))
			t0 = ((startZuc    ) * quadSizeZ - start.z) * invDirZ;

		if ((finalZuc < 0 && z == 0) || (finalZuc >= numQuadsZ && z == finalZ))
			t1 = ((finalZuc + 1) * quadSizeZ - start.z) * invDirZ;

		t0 = std::clamp(t0, 0.0f, length);
		t1 = std::clamp(t1, 0.0f, length);

		float mapStartX = dir.x * t0 + start.x;
		float mapFinalX = dir.x * t1 + start.x;

		if (mapFinalX < mapStartX)
			std::swap(mapStartX, mapFinalX);

		const unsigned startX = CellAt((mapStartX - mapMarginX) * invQuadSize.x, 0, numQuadsX - 1);
		const unsigned finalX = CellAt((mapFinalX + mapMarginX) * invQuadSize.x, 0, numQuadsX - 1);

		const int row = std::clamp(z, 0, numQuadsZ - 1) * numQuadsX;

		for (unsigned x = startX; x <= finalX; x++) {
			queryQuads.push_back(row + x);
			assert(static_cast<unsigned>(queryQuads.back()) < baseQuads.size());
		}
	}
}
#endif


#ifndef UNIT_TEST
// KT1 hook: HIT-QUAD. A unit is filed over the radius that holds its whole hit volume, not only its model radius, so
// the projectile gather (GetUnitsAndFeaturesColVol around the shot) reaches every unit whose volume the shot's step
// can touch, as the original's grid files each shape over its bounding box.
static float UnitQuadReach(const CUnit* unit)
{
	const float3 c = unit->relMidPos + unit->collisionVolume.GetOffsets();
	const float reach = KT1::Core::Projectiles::QuadReach(unit->radius, unit->collisionVolume.GetBoundingRadius(), c.x, c.y, c.z);
	return KT1::Core::Common::FiledReach(reach, unit->relMidPos.x, unit->relMidPos.y, unit->relMidPos.z);   // DS-000146
}

// KT1: every change of Quad::units goes through these two, which keep unitIds in the same order
void CQuadField::AttachMirror(CUnit* unit)
{
	unit->kt1Mirror = &unitMirrors[unit->id];
	unit->Kt1Mirror();

	const CollisionVolume& vol = unit->collisionVolume;
	const float3& offs = vol.GetOffsets();
	unit->kt1Mirror->hull = std::fabs(offs.x) + std::fabs(offs.y) + std::fabs(offs.z)
		+ std::fabs(unit->relMidPos.x) + std::fabs(unit->relMidPos.y) + std::fabs(unit->relMidPos.z) + vol.GetBoundingRadius();
}

void CQuadField::VolumeChanged(CUnit* unit)
{
	unit->Kt1Placed();
	if (unit->kt1Mirror != nullptr)
		AttachMirror(unit);
}

void CQuadField::AddQuadUnit(int quadIdx, CUnit* unit)
{
	Quad& quad = baseQuads[quadIdx];
	KT1::Core::Move::crowdOutside++;
	spring::VectorInsertUnique(quad.units, unit, false);
	quad.unitIds.push_back(unit->id);
	AttachMirror(unit);
	unit->Kt1Placed();
}

void CQuadField::EraseQuadUnit(int quadIdx, CUnit* unit)
{
	Quad& quad = baseQuads[quadIdx];
	const auto it = std::find(quad.units.begin(), quad.units.end(), unit);

	if (it == quad.units.end())
		return;

	KT1::Core::Move::crowdOutside++;
	KT1::Core::Projectiles::placedNear.Shuffled();
	// as spring::VectorErase: the last takes the erased one's place
	const size_t i = it - quad.units.begin();
	quad.units[i] = quad.units.back();
	quad.units.pop_back();
	quad.unitIds[i] = quad.unitIds.back();
	quad.unitIds.pop_back();
}

bool CQuadField::InsertUnitIf(CUnit* unit, const float3& wpos)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(unit != nullptr);

	const int wposQuadIdx = WorldPosToQuadFieldIdx(wpos);
	const int uposQuadIdx = WorldPosToQuadFieldIdx(unit->pos);

	// do nothing if unit already exists in cell containing <wpos>
	if (wposQuadIdx == uposQuadIdx)
		return false;

	// unit might also be overlapping the cell, so test for uniqueness
	if (!spring::VectorInsertUnique(unit->quads, wposQuadIdx, true))
		return false;

	AddQuadUnit(wposQuadIdx, unit);
	AddTeamUnit(wposQuadIdx, unit);
	return true;
}

bool CQuadField::RemoveUnitIf(CUnit* unit, const float3& wpos)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (unit == nullptr)
		return false;

	const int wposQuadIdx = WorldPosToQuadFieldIdx(wpos);
	const int uposQuadIdx = WorldPosToQuadFieldIdx(unit->pos);

	// do nothing if unit now exists in cell containing <wpos>
	// (meaning it must have somehow moved since InsertUnitIf)
	if (wposQuadIdx == uposQuadIdx)
		return false;

	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, unit->pos, UnitQuadReach(unit)); // KT1 hook: HIT-QUAD

	// do nothing if the cells touched by unit now contain <wpos>
	if (std::find(qfQuery.quads->begin(), qfQuery.quads->end(), wposQuadIdx) != qfQuery.quads->end()) {
		assert(std::find(unit->quads.begin(), unit->quads.end(), wposQuadIdx) != unit->quads.end());
		return false;
	}

	if (!spring::VectorErase(unit->quads, wposQuadIdx))
		return false;

	EraseQuadUnit(wposQuadIdx, unit);
	EraseTeamUnit(wposQuadIdx, unit);
	return true;
}
#endif



#ifndef UNIT_TEST
int CQuadField::CellUnitsIndex(int quadIdx, int allyTeam) const
{
	const int cellX = (quadIdx % numQuadsX) / CELL_QUADS;
	const int cellZ = (quadIdx / numQuadsX) / CELL_QUADS;

	return (cellZ * numCellsX + cellX) * numAllyTeams + allyTeam;
}

void CQuadField::AddTeamUnit(int quadIdx, CUnit* unit)
{
	spring::VectorInsertUnique(baseQuads[quadIdx].teamUnits[unit->allyteam], unit, false);
	allyTeamCellUnits[CellUnitsIndex(quadIdx, unit->allyteam)] += 1;
}

void CQuadField::EraseTeamUnit(int quadIdx, CUnit* unit)
{
	if (spring::VectorErase(baseQuads[quadIdx].teamUnits[unit->allyteam], unit))
		allyTeamCellUnits[CellUnitsIndex(quadIdx, unit->allyteam)] -= 1;
}

void CQuadField::CountTeamUnits()
{
	numCellsX = (numQuadsX + CELL_QUADS - 1) / CELL_QUADS;
	numAllyTeams = teamHandler.ActiveAllyTeams();
	allyTeamCellUnits.assign(numCellsX * ((numQuadsZ + CELL_QUADS - 1) / CELL_QUADS) * numAllyTeams, 0);

	// from Quad::units, which unlike Quad::teamUnits is saved
	for (size_t qi = 0; qi < baseQuads.size(); ++qi) {
		for (const CUnit* unit: baseQuads[qi].units) {
			allyTeamCellUnits[CellUnitsIndex(qi, unit->allyteam)] += 1;
		}
	}
}

void CQuadField::PostLoad()
{
	CountTeamUnits();

	// KT1: the ids and copies are not saved
	for (Quad& quad: baseQuads) {
		quad.unitIds.clear();
		for (CUnit* unit: quad.units) {
			quad.unitIds.push_back(unit->id);
			// its bounding radius is not saved, and this runs before the unit's own PostLoad sets it: the copy kept a radius of 1 and
			// shots missed whoever stood still after a load (saveload-scenes, L22236)
			unit->collisionVolume.PostLoad();
			AttachMirror(unit);
		}
	}
}

bool CQuadField::MayHaveEnemyUnits(float3 pos, float radius, int allyTeam) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// same quad range as GetQuads
	pos.ClampInBounds();

	const int2 min = WorldPosToQuadField(pos - radius);
	const int2 max = WorldPosToQuadField(pos + radius);

	for (int z = min.y / CELL_QUADS; z <= max.y / CELL_QUADS; ++z) {
		for (int x = min.x / CELL_QUADS; x <= max.x / CELL_QUADS; ++x) {
			const int* cellUnits = &allyTeamCellUnits[(z * numCellsX + x) * numAllyTeams];

			for (int t = 0; t < numAllyTeams; ++t) {
				if (cellUnits[t] > 0 && !teamHandler.Ally(allyTeam, t))
					return true;
			}
		}
	}

	return false;
}

void CQuadField::MovedUnit(CUnit* unit)
{
	KT1_SHARED("map square lists, MovedUnit");
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, unit->pos, UnitQuadReach(unit)); // KT1 hook: HIT-QUAD
	AttachMirror(unit); // KT1: a unit enters the field here

	// compare if the quads have changed, if not stop here
	if (qfQuery.quads->size() == unit->quads.size()) {
		if (std::equal(qfQuery.quads->begin(), qfQuery.quads->end(), unit->quads.begin()))
			return;
	}

	for (const int qi: unit->quads) {
		EraseQuadUnit(qi, unit);
		EraseTeamUnit(qi, unit);
	}

	for (const int qi: *qfQuery.quads) {
		AddQuadUnit(qi, unit);
		AddTeamUnit(qi, unit);
	}

	// copy, moving would take the pooled vector's buffer and make the next query reallocate it
	unit->quads = *qfQuery.quads;
}

void CQuadField::RemoveUnit(CUnit* unit)
{
	KT1_SHARED("map square lists, RemoveUnit");
	RECOIL_DETAILED_TRACY_ZONE;
	for (const int qi: unit->quads) {
		EraseQuadUnit(qi, unit);
		EraseTeamUnit(qi, unit);
	}

	unit->quads.clear();
	unit->kt1Mirror = nullptr; // KT1: its id may be used again

	#ifdef DEBUG_QUADFIELD
	for (const Quad& q: baseQuads) {
		for (auto& teamUnits: q.teamUnits) {
			for (CUnit* u: teamUnits) {
				assert(u != unit);
			}
		}
	}
	#endif
}


void CQuadField::MovedRepulser(CPlasmaRepulser* repulser)
{
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, repulser->weaponMuzzlePos, repulser->GetRadius());
	KT1::Core::Projectiles::placedNear.Note(repulser->weaponMuzzlePos.x, repulser->weaponMuzzlePos.z, repulser->collisionVolume.GetBoundingRadius());

	const auto& repulserQuads = repulser->GetQuads();

	// compare if the quads have changed, if not stop here
	if (qfQuery.quads->size() == repulserQuads.size()) {
		if (std::equal(qfQuery.quads->begin(), qfQuery.quads->end(), repulserQuads.begin()))
			return;
	}

	KT1::Core::Projectiles::placedNear.Shuffled();
	for (const int qi: repulserQuads) {
		spring::VectorErase(baseQuads[qi].repulsers, repulser);
	}

	for (const int qi: *qfQuery.quads) {
		spring::VectorInsertUnique(baseQuads[qi].repulsers, repulser, false);
	}

	repulser->SetQuads(*qfQuery.quads);
}

void CQuadField::RemoveRepulser(CPlasmaRepulser* repulser)
{
	RECOIL_DETAILED_TRACY_ZONE;
	KT1::Core::Projectiles::placedNear.Shuffled();
	for (const int qi: repulser->GetQuads()) {
		spring::VectorErase(baseQuads[qi].repulsers, repulser);
	}

	repulser->ClearQuads();

	#ifdef DEBUG_QUADFIELD
	for (const Quad& q: baseQuads) {
		for (CPlasmaRepulser* r: q.repulsers) {
			assert(r != repulser);
		}
	}
	#endif
}


void CQuadField::AddFeature(CFeature* feature)
{
	KT1_SHARED("map square lists, AddFeature");
	RECOIL_DETAILED_TRACY_ZONE;
	feature->Kt1Placed();
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, feature->pos, feature->radius);

	for (const int qi: *qfQuery.quads) {
		spring::VectorInsertUnique(baseQuads[qi].features, feature, false);
	}
}

void CQuadField::RemoveFeature(CFeature* feature)
{
	KT1_SHARED("map square lists, RemoveFeature");
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, feature->pos, feature->radius);
	KT1::Core::Projectiles::placedNear.Shuffled();

	for (const int qi: *qfQuery.quads) {
		spring::VectorErase(baseQuads[qi].features, feature);
	}

	#ifdef DEBUG_QUADFIELD
	for (const Quad& q: baseQuads) {
		for (CFeature* f: q.features) {
			assert(f != feature);
		}
	}
	#endif
}



void CQuadField::MovedProjectile(CProjectile* p)
{
	KT1_SHARED("map square lists, MovedProjectile");
	RECOIL_DETAILED_TRACY_ZONE;
	if (!p->synced)
		return;
	// hit-scan projectiles do NOT move!
	if (p->hitscan)
		return;

	const int newQuad = WorldPosToQuadFieldIdx(p->pos);
	if (newQuad != p->quads.back()) {
		RemoveProjectile(p);
		AddProjectile(p);
	}
}

void CQuadField::AddProjectile(CProjectile* p)
{
	KT1_SHARED("map square lists, AddProjectile");
	RECOIL_DETAILED_TRACY_ZONE;
	assert(p->synced);

	if (p->hitscan) {
		QuadFieldQuery qfQuery;
		GetQuadsOnRay(qfQuery, p->pos, p->dir, p->speed.w);

		for (const int qi: *qfQuery.quads) {
			spring::VectorInsertUnique(baseQuads[qi].projectiles, p, false);
		}

		p->quads = *qfQuery.quads;
	} else {
		int newQuad = WorldPosToQuadFieldIdx(p->pos);
		spring::VectorInsertUnique(baseQuads[newQuad].projectiles, p, false);
		p->quads.clear();
		p->quads.push_back(newQuad);
	}
}

void CQuadField::RemoveProjectile(CProjectile* p)
{
	KT1_SHARED("map square lists, RemoveProjectile");
	RECOIL_DETAILED_TRACY_ZONE;
	assert(p->synced);

	for (const int qi: p->quads) {
		spring::VectorErase(baseQuads[qi].projectiles, p);
	}

	p->quads.clear();
}





void CQuadField::GetUnits(QuadFieldQuery& qfq, const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CUnit* u: baseQuads[qi].units) {
			if (u->mtTempNum[curThread] == tempNum)
				continue;

			u->mtTempNum[curThread] = tempNum;
			qfq.units->push_back(u);
		}
	}

	return;
}

void CQuadField::GetUnitsExactMirrored(QuadFieldQuery& qfq, const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();
	static thread_local std::vector<uint32_t> inReach;

	for (const int qi: *qfQuery.quads) {
		const Quad& quad = baseQuads[qi];
		const size_t count = quad.units.size();

		if (inReach.size() < count)
			inReach.resize(count);

		// no branch in this loop: that is where the time goes in a crowd
		size_t found = 0;
		for (size_t i = 0; i < count; ++i) {
			const KT1::Core::Move::QuadMirror& m = unitMirrors[quad.unitIds[i]];
			const float totRad = radius + m.r;
			inReach[found] = uint32_t(i);
			found += !(pos.SqDistance2D(float3(m.x, 0.0f, m.z)) >= totRad * totRad);
		}

		for (size_t j = 0; j < found; ++j) {
			CUnit* u = quad.units[inReach[j]];

			if (u->mtTempNum[curThread] == tempNum)
				continue;

			u->mtTempNum[curThread] = tempNum;
			qfq.units->push_back(u);
		}
	}
}

void CQuadField::GetUnitsExact(QuadFieldQuery& qfq, const float3& pos, float radius, bool spherical)
{
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CUnit* u: baseQuads[qi].units) {
			if (u->mtTempNum[curThread] == tempNum)
				continue;

			u->mtTempNum[curThread] = tempNum;

			const float totRad       = radius + u->radius;
			const float totRadSq     = totRad * totRad;
			const float posUnitDstSq = spherical?
				pos.SqDistance(u->pos):
				pos.SqDistance2D(u->pos);

			if (posUnitDstSq >= totRadSq)
				continue;

			qfq.units->push_back(u);
		}
	}

	return;
}

void CQuadField::GetImmobileUnitsExact(QuadFieldQuery& qfq, const float3& pos, float radius)
{
	const int curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CUnit* u: baseQuads[qi].units) {
			if (!u->immobile || u->mtTempNum[curThread] == tempNum)
				continue;

			u->mtTempNum[curThread] = tempNum;
			const float totRad = radius + u->radius;

			if (pos.SqDistance2D(u->pos) < totRad * totRad)
				qfq.units->push_back(u);
		}
	}
}

void CQuadField::GetUnitsExact(QuadFieldQuery& qfq, const float3& mins, const float3& maxs)
{
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuadsRectangle(qfQuery, mins, maxs);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CUnit* unit: baseQuads[qi].units) {

			if (unit->mtTempNum[curThread] == tempNum)
				continue;

			unit->mtTempNum[curThread] = tempNum;

			const float3& pos = unit->pos;
			if (pos.x < mins.x || pos.x > maxs.x)
				continue;
			if (pos.z < mins.z || pos.z > maxs.z)
				continue;

			qfq.units->push_back(unit);
		}
	}

	return;
}

// KT1 hook: DS-000146
void CQuadField::GetUnitsExactMid(QuadFieldQuery& qfq, const float3& mins, const float3& maxs)
{
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuadsRectangle(qfQuery, mins, maxs);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();

	// kt1crowdfast 1024: the copies by unit id leave out who is too far, without reading the unit (as GetUnitsNearMid)
	if ((KT1::Core::Move::matchSpeed.crowdFast & 1024) != 0) {
		for (const int qi: *qfQuery.quads) {
			const Quad& quad = baseQuads[qi];

			for (size_t i = 0, n = quad.unitIds.size(); i < n; ++i) {
				if (KT1::Core::Move::HullOutside(unitMirrors[quad.unitIds[i]], mins.x, mins.z, maxs.x, maxs.z))
					continue;

				CUnit* unit = quad.units[i];
				if (unit->mtTempNum[curThread] == tempNum)
					continue;

				unit->mtTempNum[curThread] = tempNum;
				if (KT1::Core::Common::InRect(unit->midPos.x, unit->midPos.z, mins.x, mins.z, maxs.x, maxs.z))
					qfq.units->push_back(unit);
			}
		}
		return;
	}

	for (const int qi: *qfQuery.quads) {
		for (CUnit* unit: baseQuads[qi].units) {

			if (unit->mtTempNum[curThread] == tempNum)
				continue;

			unit->mtTempNum[curThread] = tempNum;

			if (!KT1::Core::Common::InRect(unit->midPos.x, unit->midPos.z, mins.x, mins.z, maxs.x, maxs.z))
				continue;

			qfq.units->push_back(unit);
		}
	}

	return;
}


void CQuadField::GetUnitsNearMid(QuadFieldQuery& qfq, const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	const float3 mins = pos - float3(radius, 0.0f, radius), maxs = pos + float3(radius, 0.0f, radius);
	GetQuadsRectangle(qfQuery, mins, maxs);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.units = tempUnits[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		const Quad& quad = baseQuads[qi];

		for (size_t i = 0, n = quad.unitIds.size(); i < n; ++i) {
			if (KT1::Core::Move::HullFar(unitMirrors[quad.unitIds[i]], pos.x, pos.z, radius, 1.0f))
				continue;

			CUnit* unit = quad.units[i];
			if (unit->mtTempNum[curThread] == tempNum)
				continue;

			unit->mtTempNum[curThread] = tempNum;
			if (KT1::Core::Common::InRect(unit->midPos.x, unit->midPos.z, mins.x, mins.z, maxs.x, maxs.z))
				qfq.units->push_back(unit);
		}
	}
}


void CQuadField::GetFeaturesExact(QuadFieldQuery& qfq, const float3& pos, float radius, bool spherical)
{
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.features = tempFeatures[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CFeature* f: baseQuads[qi].features) {
			if (f->mtTempNum[curThread] == tempNum)
				continue;

			f->mtTempNum[curThread] = tempNum;

			const float totRad       = radius + f->radius;
			const float totRadSq     = totRad * totRad;
			const float posDstSq = spherical?
				pos.SqDistance(f->pos):
				pos.SqDistance2D(f->pos);

			if (posDstSq >= totRadSq)
				continue;

			qfq.features->push_back(f);
		}
	}

	return;
}

void CQuadField::GetFeaturesExact(QuadFieldQuery& qfq, const float3& mins, const float3& maxs)
{
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuadsRectangle(qfQuery, mins, maxs);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.features = tempFeatures[curThread].ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CFeature* feature: baseQuads[qi].features) {
			if (feature->mtTempNum[curThread] == tempNum)
				continue;

			feature->mtTempNum[curThread] = tempNum;

			const float3& pos = feature->pos;
			if (pos.x < mins.x || pos.x > maxs.x)
				continue;
			if (pos.z < mins.z || pos.z > maxs.z)
				continue;

			qfq.features->push_back(feature);
		}
	}

	return;
}



void CQuadField::GetProjectilesExact(QuadFieldQuery& qfq, const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetTempNum();
	qfq.projectiles = tempProjectiles.ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CProjectile* p: baseQuads[qi].projectiles) {
			if (p->tempNum == tempNum)
				continue;

			p->tempNum = tempNum;

			if (pos.SqDistance(p->pos) >= Square(radius + p->radius))
				continue;

			qfq.projectiles->push_back(p);
		}
	}

	return;
}

void CQuadField::GetProjectilesExact(QuadFieldQuery& qfq, const float3& mins, const float3& maxs)
{
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuadsRectangle(qfQuery, mins, maxs);
	const int tempNum = gs->GetTempNum();
	qfq.projectiles = tempProjectiles.ReserveVector();

	for (const int qi: *qfQuery.quads) {
		for (CProjectile* p: baseQuads[qi].projectiles) {
			if (p->tempNum == tempNum)
				continue;

			p->tempNum = tempNum;

			const float3& pos = p->pos;
			if (pos.x < mins.x || pos.x > maxs.x)
				continue;
			if (pos.z < mins.z || pos.z > maxs.z)
				continue;

			qfq.projectiles->push_back(p);
		}
	}

	return;
}



void CQuadField::GetSolidsExact(
	QuadFieldQuery& qfq,
	const float3& pos,
	const float radius,
	const unsigned int physicalStateBits,
	const unsigned int collisionStateBits
) {
	RECOIL_DETAILED_TRACY_ZONE;
	auto curThread = qfq.threadOwner;
	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = curThread;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetMtTempNum(curThread);
	qfq.solids = tempSolids[curThread].ReserveVector();
	

	for (const int qi: *qfQuery.quads) {
		for (CUnit* u: baseQuads[qi].units) {
			if (u->mtTempNum[curThread] == tempNum)
				continue;

			u->mtTempNum[curThread] = tempNum;

			if (!u->HasPhysicalStateBit(physicalStateBits))
				continue;
			if (!u->HasCollidableStateBit(collisionStateBits))
				continue;
			if ((pos - u->pos).SqLength() >= Square(radius + u->radius))
				continue;

			qfq.solids->push_back(u);
		}

		for (CFeature* f: baseQuads[qi].features) {
			if (f->mtTempNum[curThread] == tempNum)
				continue;

			f->mtTempNum[curThread] = tempNum;

			if (!f->HasPhysicalStateBit(physicalStateBits))
				continue;
			if (!f->HasCollidableStateBit(collisionStateBits))
				continue;
			if ((pos - f->pos).SqLength() >= Square(radius + f->radius))
				continue;

			qfq.solids->push_back(f);
		}
	}

	return;
}


bool CQuadField::NoSolidsExact(
	const float3& pos,
	const float radius,
	const unsigned int physicalStateBits,
	const unsigned int collisionStateBits
) {
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, pos, radius);
	const int tempNum = gs->GetTempNum();

	for (const int qi: *qfQuery.quads) {
		for (CUnit* u: baseQuads[qi].units) {
			if (u->tempNum == tempNum)
				continue;

			u->tempNum = tempNum;

			if (!u->HasPhysicalStateBit(physicalStateBits))
				continue;
			if (!u->HasCollidableStateBit(collisionStateBits))
				continue;
			if ((pos - u->pos).SqLength() >= Square(radius + u->radius))
				continue;

			return false;
		}

		for (CFeature* f: baseQuads[qi].features) {
			if (f->tempNum == tempNum)
				continue;

			f->tempNum = tempNum;

			if (!f->HasPhysicalStateBit(physicalStateBits))
				continue;
			if (!f->HasCollidableStateBit(collisionStateBits))
				continue;
			if ((pos - f->pos).SqLength() >= Square(radius + f->radius))
				continue;

			return false;
		}
	}

	return true;
}


// supcom (SIM-CUTS-RANKED #4, 2026-11-24): the projectile query's distance test without reading the object's
// direction vectors when they cannot change the answer. Returns exactly what
//   pos.SqDistance(colvol->GetWorldSpacePos(o)) >= totRad * totRad
// returns (the original test), so the candidate list is bit-identical:
// - offsets all exactly zero: GetWorldSpacePos is midPos + (frontdir*0 + rightdir*0 + updir*0) == midPos (adding a
//   signed zero changes no value a squared distance can see), so midPos is used directly;
// - otherwise |GetWorldSpacePos - midPos| <= |x|+|y|+|z| of the offsets (unit direction vectors), so an object farther
//   from midPos than totRad plus that bound (with a 1e-3 relative and 1-elmo margin for rounding) fails the original
//   test for certain; anything closer runs the original test.
static inline bool SupComColVolFar(const float3& pos, const CSolidObject* o, const CollisionVolume* colvol, float totRad)
{
	const float3& offs = colvol->GetOffsets();

	if (offs.x == 0.0f && offs.y == 0.0f && offs.z == 0.0f)
		return (pos.SqDistance(o->midPos) >= (totRad * totRad));

	const float bound = totRad + (std::fabs(offs.x) + std::fabs(offs.y) + std::fabs(offs.z)) * 1.001f + 1.0f;

	if (pos.SqDistance(o->midPos) >= (bound * bound))
		return true;

	return (pos.SqDistance(colvol->GetWorldSpacePos(o)) >= (totRad * totRad));
}

// DS-000092: a wide blast also takes what touches the cube around it, whose corners stand outside its sphere
void CQuadField::GetBlastTargets(const float3& pos, float radius, std::vector<CUnit*>& units, std::vector<CFeature*>& features)
{
	using namespace KT1::Core::Damage;
	GetUnitsAndFeaturesColVol(pos, BlastGatherRadius(radius), units, features, nullptr, BlastGatherBounds(radius));
}

// optimization specifically for projectile collisions
void CQuadField::GetUnitsAndFeaturesColVol(
	const float3& pos,
	const float radius,
	std::vector<CUnit*>& units,
	std::vector<CFeature*>& features,
	std::vector<CPlasmaRepulser*>* repulsers,
	const float boundsScale
) {
	RECOIL_DETAILED_TRACY_ZONE;
	const int tempNum = gs->GetTempNum();

	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, pos, radius);
	// start counting from the previous object-cache sizes
	static thread_local std::vector<uint32_t> nearUnits; // KT1

	for (const int qi: *qfQuery.quads) {
		const Quad& quad = baseQuads[qi];
		const size_t count = quad.units.size();

		if (nearUnits.size() < count)
			nearUnits.resize(count);

		// KT1: most units of a quad are far from the shot; the copies by id tell without reading the unit
		size_t found = 0;
		for (size_t i = 0; i < count; ++i) {
			nearUnits[found] = uint32_t(i);
			found += !KT1::Core::Move::HullFar(unitMirrors[quad.unitIds[i]], pos.x, pos.z, radius, boundsScale);
		}

		for (size_t j = 0; j < found; ++j) {
			CUnit* u = quad.units[nearUnits[j]];

			// prevent double adding
			if (u->tempNum == tempNum)
				continue;

			u->tempNum = tempNum;

			const auto* colvol = &u->collisionVolume;
			const float totRad = radius + colvol->GetBoundingRadius() * boundsScale;

			if (SupComColVolFar(pos, u, colvol, totRad)) // supcom: same answer, cheaper (above)
				continue;

			units.push_back(u);
		}

		for (CFeature* f: quad.features) {
			// prevent double adding
			if (f->tempNum == tempNum)
				continue;

			f->tempNum = tempNum;

			const auto* colvol = &f->collisionVolume;
			const float totRad = radius + colvol->GetBoundingRadius() * boundsScale;

			if (SupComColVolFar(pos, f, colvol, totRad)) // supcom: same answer, cheaper (above)
				continue;

			features.push_back(f);
		}
		if (repulsers != nullptr) {
			for (CPlasmaRepulser* r: quad.repulsers) {
				// prevent double adding
				if (r->tempNum == tempNum)
					continue;

				r->tempNum = tempNum;

				const auto* colvol = &r->collisionVolume;
				const float totRad = radius + colvol->GetBoundingRadius();

				if (pos.SqDistance(r->weaponMuzzlePos) >= (totRad * totRad))
					continue;

				repulsers->push_back(r);
			}
		}
	}
}

// the tests of GetUnitsAndFeaturesColVol, each object as often as it is listed
bool CQuadField::NothingNearColVol(const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, pos, radius);

	for (const int qi: *qfQuery.quads) {
		const Quad& quad = baseQuads[qi];

		for (size_t i = 0; i < quad.units.size(); ++i) {
			if (KT1::Core::Move::HullFar(unitMirrors[quad.unitIds[i]], pos.x, pos.z, radius, 1.0f))
				continue;
			const CUnit* u = quad.units[i];
			if (!SupComColVolFar(pos, u, &u->collisionVolume, radius + u->collisionVolume.GetBoundingRadius()))
				return false;
		}
		for (const CFeature* f: quad.features) {
			if (!SupComColVolFar(pos, f, &f->collisionVolume, radius + f->collisionVolume.GetBoundingRadius()))
				return false;
		}
		for (const CPlasmaRepulser* r: quad.repulsers) {
			const float totRad = radius + r->collisionVolume.GetBoundingRadius();
			if (pos.SqDistance(r->weaponMuzzlePos) < (totRad * totRad))
				return false;
		}
	}
	return true;
}

void CQuadField::ListNearColVol(const float3& pos, float radius, std::vector<CUnit*>& units, std::vector<CFeature*>& features, std::vector<CPlasmaRepulser*>& repulsers)
{
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	GetQuads(qfQuery, pos, radius);
	const size_t u0 = units.size(), f0 = features.size(), r0 = repulsers.size();
	// one thing may lie in several quads; few are near a shot, so the short list is searched instead of marking the thing
	const auto add = [](auto& list, size_t from, auto* thing) {
		if (std::find(list.begin() + from, list.end(), thing) == list.end())
			list.push_back(thing);
	};

	for (const int qi: *qfQuery.quads) {
		const Quad& quad = baseQuads[qi];

		for (size_t i = 0; i < quad.units.size(); ++i) {
			if (KT1::Core::Move::HullFar(unitMirrors[quad.unitIds[i]], pos.x, pos.z, radius, 1.0f))
				continue;
			CUnit* u = quad.units[i];
			if (!SupComColVolFar(pos, u, &u->collisionVolume, radius + u->collisionVolume.GetBoundingRadius()))
				add(units, u0, u);
		}
		for (CFeature* f: quad.features) {
			if (!SupComColVolFar(pos, f, &f->collisionVolume, radius + f->collisionVolume.GetBoundingRadius()))
				add(features, f0, f);
		}
		for (CPlasmaRepulser* r: quad.repulsers) {
			const float totRad = radius + r->collisionVolume.GetBoundingRadius();
			if (pos.SqDistance(r->weaponMuzzlePos) < (totRad * totRad))
				add(repulsers, r0, r);
		}
	}
}
#endif // UNIT_TEST
