/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef QUAD_FIELD_H
#define QUAD_FIELD_H

#include "Game/KT1/Core/Move/CrowdCache.h" // KT1 hook: crowd step cost
#include <cstdint>
#include <algorithm>
#include <array>
#include <vector>

#include "System/Misc/NonCopyable.h"
#include "System/Threading/ThreadNum.h"
#include "System/creg/creg_cond.h"
#include "System/float3.h"
#include "System/type2.h"

class CUnit;
class CFeature;
class CProjectile;
class CSolidObject;
class CPlasmaRepulser;
struct QuadFieldQuery;

template<typename T>
class QueryVectorCache {
public:
	typedef std::pair<bool, std::vector<T>> PairType;

	std::vector<T>* ReserveVector(size_t base = 0, size_t capa = 1024) {
		const auto pred = [](const PairType& p) { return (!p.first); };
		const auto iter = std::find_if(vectors.begin() + base, vectors.end(), pred);

		if (iter != vectors.end()) {
			iter->first = true;
			iter->second.clear();
			iter->second.reserve(capa);
			return &iter->second;
		}

		assert(false);
		return nullptr;
	}

	void ReserveAll(size_t capa) {
		for (size_t i = 0; i < vectors.size(); ++i) {
			ReserveVector(i, capa);
		}
	}

	void ReleaseVector(const std::vector<T>* released) {
		if (released == nullptr)
			return;

		const auto pred = [&](const PairType& p) { return (&p.second == released); };
		const auto iter = std::find_if(vectors.begin(), vectors.end(), pred);

		if (iter == vectors.end()) {
			assert(false);
			return;
		}

		iter->first = false;
	}
	void ReleaseAll() {
		for (auto& pair: vectors) {
			ReleaseVector(&pair.second);
		}
	}
private:
	// There should at most be 2 concurrent users of each vector type
	// using 3 to be safe, increase this number if the assertions below
	// fail
	std::array<PairType, 3> vectors = {{{false, {}}, {false, {}}, {false, {}}}};
};



class CQuadField : spring::noncopyable
{
	CR_DECLARE_STRUCT(CQuadField)
	CR_DECLARE_SUB(Quad)

public:


	void Init(int2 mapDims, int quadSize);
	void Kill();
	void PostLoad();

	void GetQuads(QuadFieldQuery& qfq, float3 pos, float radius);
	void GetQuadsRectangle(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);
	void GetQuadsOnRay(QuadFieldQuery& qfq, const float3& start, const float3& dir, float length);
	void GetQuadsOnWideRay(QuadFieldQuery& qfq, const float3& start, const float3& dir, float length, float width);

	void GetUnitsAndFeaturesColVol(
		const float3& pos,
		const float radius,
		std::vector<CUnit*>& units,
		std::vector<CFeature*>& features,
		std::vector<CPlasmaRepulser*>* repulsers = nullptr,
		const float boundsScale = 1.0f // how much of each unit's and feature's bounding radius to allow for
	);
	/// KT1: would GetUnitsAndFeaturesColVol(pos, radius, ..) list nothing at all? Marks nothing, so all threads may ask at once
	bool NothingNearColVol(const float3& pos, float radius);
	/// KT1: adds what GetUnitsAndFeaturesColVol(pos, radius, ..) lists, in the same order. Marks nothing, so all threads may ask at once
	void ListNearColVol(const float3& pos, float radius, std::vector<CUnit*>& units, std::vector<CFeature*>& features, std::vector<CPlasmaRepulser*>& repulsers);
	/// the candidates of an area blast, the ones only its cube reaches included (KT1 Core/Damage/BlastArea.h)
	void GetBlastTargets(const float3& pos, float radius, std::vector<CUnit*>& units, std::vector<CFeature*>& features);

	/**
	 * Returns all units within @c radius of @c pos,
	 * and treats each unit as a 3D point object
	 */
	void GetUnits(QuadFieldQuery& qfq, const float3& pos, float radius);
	/**
	 * Returns all units within @c radius of @c pos,
	 * takes the 3D model radius of each unit into account,
 	 * and performs the search within a sphere or cylinder depending on @c spherical
	 */
	void GetUnitsExact(QuadFieldQuery& qfq, const float3& pos, float radius, bool spherical = true);
	// KT1: the immobile ones of GetUnitsExact(qfq, pos, radius, false), in the same order. The place of a mobile unit is not read:
	// another thread may be writing it (StepAhead.h)
	void GetImmobileUnitsExact(QuadFieldQuery& qfq, const float3& pos, float radius);
	// KT1: the same units in the same order as GetUnitsExact(qfq, pos, radius, false), testing the distance on the copies
	// by unit id, so a unit out of reach is not read
	void GetUnitsExactMirrored(QuadFieldQuery& qfq, const float3& pos, float radius);
	// KT1: the unit's collision volume or mid point was changed without refiling it (MovedUnit)
	void VolumeChanged(CUnit* unit);
	/**
	 * Returns all units within the rectangle defined by
	 * mins and maxs, which extends infinitely along the y-axis
	 */
	void GetUnitsExact(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);
	/**
	 * KT1 hook: as above, by each unit's mid point instead of its position (DS-000146);
	 * for callers that then test the mid point
	 */
	void GetUnitsExactMid(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);
	// KT1: of GetUnitsExactMid's list for the square around pos, in its order, every unit whose mid point lies within radius, and some
	// farther ones: the copies by unit id leave out the rest without reading them, and the caller tests the distance
	void GetUnitsNearMid(QuadFieldQuery& qfq, const float3& pos, float radius);
	/**
	 * Returns all features within @c radius of @c pos,
	 * takes the 3D model radius of each feature into account,
	 * and performs the search within a sphere or cylinder depending on @c spherical
	 */
	void GetFeaturesExact(QuadFieldQuery& qfq, const float3& pos, float radius, bool spherical = true);
	/**
	 * Returns all features within the rectangle defined by
	 * mins and maxs, which extends infinitely along the y-axis
	 */
	void GetFeaturesExact(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);

	void GetProjectilesExact(QuadFieldQuery& qfq, const float3& pos, float radius);
	void GetProjectilesExact(QuadFieldQuery& qfq, const float3& mins, const float3& maxs);

	void GetSolidsExact(
		QuadFieldQuery& qfq,
		const float3& pos,
		const float radius,
		const unsigned int physicalStateBits = 0xFFFFFFFF,
		const unsigned int collisionStateBits = 0xFFFFFFFF
	);

	bool NoSolidsExact(
		const float3& pos,
		const float radius,
		const unsigned int physicalStateBits = 0xFFFFFFFF,
		const unsigned int collisionStateBits = 0xFFFFFFFF
	);


	/**
	 * Returns false only if no unit of an allyteam that is not allied to
	 * @c allyTeam is in any of the quads GetQuads(pos, radius) returns;
	 * checks coarse per-allyteam counts, so may also return true otherwise
	 */
	bool MayHaveEnemyUnits(float3 pos, float radius, int allyTeam) const;

	bool InsertUnitIf(CUnit* unit, const float3& wpos);
	bool RemoveUnitIf(CUnit* unit, const float3& wpos);

	void MovedUnit(CUnit* unit);
	void RemoveUnit(CUnit* unit);

	void AddFeature(CFeature* feature);
	void RemoveFeature(CFeature* feature);

	void MovedProjectile(CProjectile* projectile);
	void AddProjectile(CProjectile* projectile);
	void RemoveProjectile(CProjectile* projectile);

	void MovedRepulser(CPlasmaRepulser* repulser);
	void RemoveRepulser(CPlasmaRepulser* repulser);

	// Note: ensure ReleaseVector is called in the same thread as original quad field query generated.

	void ReleaseVector(std::vector<CUnit*>* v       , int onThread = 0) { tempUnits[onThread].ReleaseVector(v); }
	void ReleaseVector(std::vector<CFeature*>* v    , int onThread = 0) { tempFeatures[onThread].ReleaseVector(v); }
	void ReleaseVector(std::vector<CProjectile*>* v ) { tempProjectiles.ReleaseVector(v); }
	void ReleaseVector(std::vector<CSolidObject*>* v, int onThread = 0) { tempSolids[onThread].ReleaseVector(v); }
	void ReleaseVector(std::vector<int>* v          , int onThread = 0) { tempQuads[onThread].ReleaseVector(v); }

	struct Quad {
	public:
		CR_DECLARE_STRUCT(Quad)

		Quad() = default;
		Quad(const Quad& q) = delete;
		Quad(Quad&& q) { *this = std::move(q); }

		Quad& operator = (const Quad& q) = delete;
		Quad& operator = (Quad&& q) {
			units = std::move(q.units);
			unitIds = std::move(q.unitIds);
			teamUnits = std::move(q.teamUnits);
			features = std::move(q.features);
			projectiles = std::move(q.projectiles);
			repulsers = std::move(q.repulsers);
			return *this;
		}

		void PostLoad();
		void Resize(int numAllyTeams) { teamUnits.resize(numAllyTeams); }
		void Clear() {
			units.clear();
			unitIds.clear();
			// reuse inner vectors when reloading
			// teamUnits.clear();
			for (auto& v: teamUnits) {
				v.clear();
			}
			features.clear();
			projectiles.clear();
			repulsers.clear();
		}

	public:
		std::vector<CUnit*> units;
		std::vector<uint16_t> unitIds; // KT1: the ids of units, in the same order (GetUnitsExactMirrored)
		std::vector< std::vector<CUnit*> > teamUnits;
		std::vector<CFeature*> features;
		std::vector<CProjectile*> projectiles;
		std::vector<CPlasmaRepulser*> repulsers;
	};

	const Quad& GetQuad(unsigned i) const {
		assert(i < baseQuads.size());
		return baseQuads[i];
	}
	const Quad& GetQuadAt(unsigned x, unsigned z) const {
		assert(unsigned(numQuadsX * z + x) < baseQuads.size());
		return baseQuads[numQuadsX * z + x];
	}


	uint32_t OrderDigest() const; // KT1: of every list of units in the cells, in its order; a load must make the same

	int GetNumQuadsX() const { return numQuadsX; }
	int GetNumQuadsZ() const { return numQuadsZ; }

	int GetQuadSizeX() const { return quadSizeX; }
	int GetQuadSizeZ() const { return quadSizeZ; }

	constexpr static unsigned int BASE_QUAD_SIZE = 128;

private:
	int2 WorldPosToQuadField(const float3 p) const;
	int WorldPosToQuadFieldIdx(const float3 p) const;

	int CellUnitsIndex(int quadIdx, int allyTeam) const;
	void AddTeamUnit(int quadIdx, CUnit* unit);
	void EraseTeamUnit(int quadIdx, CUnit* unit);
	void CountTeamUnits();

private:
	// side length (in quads) of the cells in allyTeamCellUnits
	static constexpr int CELL_QUADS = 4;

	std::vector<Quad> baseQuads;
	std::vector<KT1::Core::Move::QuadMirror> unitMirrors; // KT1: by unit id
	void AddQuadUnit(int quadIdx, CUnit* unit);
	void EraseQuadUnit(int quadIdx, CUnit* unit);
	void AttachMirror(CUnit* unit);

	// number of Quad::teamUnits entries per (cell, allyteam), for MayHaveEnemyUnits
	std::vector<int> allyTeamCellUnits;
	int numCellsX = 0;
	int numAllyTeams = 0;

	// preallocated vectors for Get*Exact functions
	std::array< QueryVectorCache<CUnit*>, ThreadPool::MAX_THREADS >  tempUnits;
	std::array< QueryVectorCache<CFeature*>, ThreadPool::MAX_THREADS >  tempFeatures;
	QueryVectorCache<CProjectile*> tempProjectiles;
	std::array< QueryVectorCache<CSolidObject*>, ThreadPool::MAX_THREADS > tempSolids;
	std::array< QueryVectorCache<int>, ThreadPool::MAX_THREADS > tempQuads;

	float2 invQuadSize;

	int numQuadsX;
	int numQuadsZ;

	int quadSizeX;
	int quadSizeZ;
};

extern CQuadField quadField;


struct QuadFieldQuery {
	~QuadFieldQuery() {
		quadField.ReleaseVector(units, threadOwner);
		quadField.ReleaseVector(features, threadOwner);
		quadField.ReleaseVector(projectiles);
		quadField.ReleaseVector(solids, threadOwner);
		quadField.ReleaseVector(quads, threadOwner);
	}

	std::vector<CUnit*>* units = nullptr;
	std::vector<CFeature*>* features = nullptr;
	std::vector<CProjectile*>* projectiles = nullptr;
	std::vector<CSolidObject*>* solids = nullptr;
	std::vector<int>* quads = nullptr;
	int threadOwner = ThreadPool::GetThreadNum(); // supcom: default to the calling thread own query slot (desync 11460)
};


#endif /* QUAD_FIELD_H */
