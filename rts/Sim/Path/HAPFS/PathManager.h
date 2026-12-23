/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef HAPFS_PATHMANAGER_H
#define HAPFS_PATHMANAGER_H

#include "System/LoadSave/SupComSaveState.h"
#include <cinttypes>

#include "Sim/Misc/ModInfo.h"
#include "Sim/Path/IPathManager.h"
#include "IPath.h"
#include "IPathFinder.h"
#include "PathFinderDef.h"
#include "Registry.h"
#include "Game/KT1/Core/Move/CallerIndex.h"
#include "System/UnorderedMap.hpp"
#include "System/Threading/ThreadPool.h"

#include <mutex>

class CSolidObject;
class PathFlowMap;

class CPathFinderDef;
struct MoveDef;

namespace HAPFS {

class CPathEstimator;
class PathHeatMap;
class PathingState;
class CPathFinder;

class CPathManager: public IPathManager {
public:
	struct MultiPath {
		MultiPath(): moveDef(nullptr), caller(nullptr) {}
		MultiPath(const MoveDef* moveDef, const float3& startPos, const float3& goalPos, float goalRadius)
			: searchResult(IPath::Error)
			, start(startPos)
			, peDef(startPos, goalPos, goalRadius, 3.0f, 2000)
			, moveDef(moveDef)
			, caller(nullptr)
		{}

		//MultiPath(const MultiPath& mp) = delete;
		MultiPath(const MultiPath& mp) {
			*this = mp;
		}
		MultiPath(MultiPath&& mp) { *this = std::move(mp); }

		//MultiPath& operator = (const MultiPath& mp) = delete;
		MultiPath& operator = (const MultiPath& mp) {
			lowResPath = mp.lowResPath;
			medResPath = mp.medResPath;
			maxResPath = mp.maxResPath;

			searchResult = mp.searchResult;

			start = mp.start;
			finalGoal = mp.finalGoal;

			peDef   = mp.peDef;
			moveDef = mp.moveDef;
			caller  = mp.caller;

			updated = mp.updated;

			return *this;
		}
		MultiPath& operator = (MultiPath&& mp) {
			lowResPath = std::move(mp.lowResPath);
			medResPath = std::move(mp.medResPath);
			maxResPath = std::move(mp.maxResPath);

			searchResult = mp.searchResult;

			start = mp.start;
			finalGoal = mp.finalGoal;

			peDef   = mp.peDef;
			moveDef = mp.moveDef;
			caller  = mp.caller;

			mp.moveDef = nullptr;
			mp.caller  = nullptr;

			updated = mp.updated;
			
			return *this;
		}

		// paths
		IPath::Path lowResPath;
		IPath::Path medResPath;
		IPath::Path maxResPath;

		IPath::SearchResult searchResult = IPath::Error;

		// request definition; start is const after ctor
		float3 start;
		float3 finalGoal;

		CCircularSearchConstraint peDef;

		const MoveDef* moveDef;

		// additional information
		CSolidObject* caller;

		bool updated = false;
	};

public:
	CPathManager();
	~CPathManager();

	std::int32_t GetPathFinderType() const override { return HAPFS_TYPE; }
	std::uint32_t GetPathCheckSum() const override;

	std::int64_t Finalize() override;
	std::int64_t PostFinalizeRefresh() override;

	bool SavesState() const override { return SupComSaveState::FullState(); } // supcom hook: SaveGameFullState
	void SaveState(std::ostream& os) const override;
	void LoadState(std::istream& is) override;

	bool AllowDirectionalPathing() override { return true; }

	void RemoveCacheFiles() override;
	void Update() override;
	void UpdatePath(const CSolidObject*, unsigned int) override;
	void DeletePath(unsigned int pathID, bool force = false) override;

	float3 NextWayPoint(
		const CSolidObject* owner,
		unsigned int pathID,
		unsigned int numRetries,
		float3 callerPos,
		float radius,
		bool synced
	) override;

	// The mover asks this from a worker when its last two waypoints coincide.
	bool CurrentWaypointIsUnreachable(unsigned int pathID) override {
		std::lock_guard<std::mutex> lock(pathMapUpdate);
		const auto it = pathMap.find(pathID);
		return it != pathMap.end() && it->second.searchResult == IPath::GoalOutOfRange;
	}

	unsigned int RequestPath(
		CSolidObject* caller,
		const MoveDef* moveDef,
		float3 startPos,
		float3 goalPos,
		float goalRadius,
		bool synced,
		bool immediateResult = false
	) override;

	/**
	 * Returns waypoints of the max-resolution path segments.
	 * @param pathID
	 *     The path-id returned by RequestPath.
	 * @param points
	 *     The list of detail waypoints.
	 */
	void GetDetailedPath(unsigned pathID, std::vector<float3>& points) const;

	/**
	 * Returns waypoints of the max-resolution path segments as a square list.
	 *
	 * @param pathID
	 *     The path-id returned by RequestPath.
	 * @param points
	 *     The list of detail waypoints.
	 */
	void GetDetailedPathSquares(unsigned pathID, std::vector<int2>& points) const;

	void GetPathWayPoints(unsigned int pathID, std::vector<float3>& points, std::vector<int>& starts) const override;
	const char* GetPathSearchResult(unsigned int pathID) const override {
		const MultiPath* mp = GetMultiPathConst(pathID);
		if (mp == nullptr)
			return nullptr;
		switch (mp->searchResult) {
			case IPath::Unitialized:    return "pending";
			case IPath::Ok:             return "ok";
			case IPath::CantGetCloser:  return "cantgetcloser";
			case IPath::GoalOutOfRange: return "outofrange";
			default:                    return "error";
		}
	}

	void TerrainChange(unsigned int x1, unsigned int z1, unsigned int x2, unsigned int z2, unsigned int type) override;

	bool SetNodeExtraCost(unsigned int, unsigned int, float, bool) override;
	bool SetNodeExtraCosts(const float*, unsigned int, unsigned int, bool) override;
	float GetNodeExtraCost(unsigned int, unsigned int, bool) const override;
	const float* GetNodeExtraCosts(bool) const override;

	int2 GetNumQueuedUpdates() const override;

	const CPathFinder* GetMaxResPF() const;
	const CPathEstimator* GetMedResPE() const;
	const CPathEstimator* GetLowResPE() const;
	const PathingState* GetMedResPS() const;
	const PathingState* GetLowResPS() const;

	const PathFlowMap* GetPathFlowMap() const { return pathFlowMap; }
	const PathHeatMap* GetPathHeatMap() const { return pathHeatMap; }
	int GetPathFinderGroups() const { return pathFinderGroups; }

	const spring::unordered_map<unsigned int, MultiPath>& GetPathMap() const { return pathMap; }

private:

	void InitStatic();

	MultiPath IssuePathRequest(
		CSolidObject* caller,
		const MoveDef* moveDef,
		float3 startPos,
		float3 goalPos,
		float goalRadius,
		bool synced
	);

	MultiPath ExpandCurrentPath(
		const CSolidObject* owner,
		unsigned int pathID,
		unsigned int numRetries,
		float3 callerPos,
		float radius,
		bool extendMedResPath
	);

	IPath::SearchResult ArrangePath(
		MultiPath* newPath,
		const MoveDef* moveDef,
		const float3& startPos,
		const float3& goalPos,
		CSolidObject* caller
	) const;

	MultiPath* GetMultiPath(int pathID) {return (const_cast<MultiPath*>(GetMultiPathConst(pathID))); }

	// Used by MT code - a copy must be taken
	MultiPath GetMultiPathMT(int pathID) const {
		std::lock_guard<std::mutex> lock(pathMapUpdate);
		const auto pi = pathMap.find(pathID);
		if (pi == pathMap.end())
			return MultiPath();
		return pi->second;
	}

	// Used by MT code
	void UpdateMultiPathMT(int pathID, MultiPath& updatedPath) {
		std::lock_guard<std::mutex> lock(pathMapUpdate);
		const auto pi = pathMap.find(pathID);
		if (pi != pathMap.end())
			pi->second = updatedPath;
	}

	const MultiPath* GetMultiPathConst(int pathID) const {
		assert(!ThreadPool::IsInMultiThreadedSection());
		const auto pi = pathMap.find(pathID);
		if (pi == pathMap.end())
			return nullptr;
		return &(pi->second);
	}

	unsigned int Store(MultiPath& path) {
		unsigned int assignedId = 0;
		{
			std::lock_guard<std::mutex> lock(pathMapUpdate);
			assignedId = ++nextPathID;
			pathMap[assignedId] = std::move(path);
		}
		return assignedId;
	}


	static void FinalizePath(MultiPath* path, const float3 startPos, const float3 goalPos);

	void LowRes2MaxRes(MultiPath& path, const float3& startPos, const CSolidObject* owner, bool synced) const;

	bool IsFinalized() const { return finalized; }

	void SavePathCacheForPathId(int pathIdToSave) override;

	static void SaveMultiPath(std::ostream& os, const MultiPath& mp);
	static void LoadMultiPath(std::istream& is, MultiPath& mp);

private:
	mutable std::mutex pathMapUpdate;


	bool finalized = false;
	// supcom: set by LoadState; the estimators keep the loaded costs instead of a full refresh
	bool stateLoaded = false;

	PathFlowMap* pathFlowMap;
	PathHeatMap* pathHeatMap;

	spring::unordered_map<unsigned int, MultiPath> pathMap;

	unsigned int nextPathID;
	int pathRequestCap = -1; // mod options belong to this match

	// KT1 (march-speed): finds a caller's queued request without scanning (mod option SupComCallerIndex, default off)
	KT1::Core::CallerIndex::Index<entt::entity> callerIndex;
	int callerIndexSwitch = -1;
	bool CallerIndexOn();
	entt::entity FindSearchOf(const CSolidObject* caller);

	std::int32_t frameNumToRefreshPathStateWorkloadRatio = 0;
	std::uint32_t pathStateWorkloadRatio = 0;

	int pathFinderGroups = 0;

	PathingState* highPriorityResPS;
	PathingState* lowPriorityResPS;
	CPathEstimator* medResPEs;
	CPathEstimator* lowResPEs;
	CPathFinder* maxResPFs;

	std::vector<IPathFinder*> pathFinders;
};

}

#endif
