/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// #undef NDEBUG

#include "PathManager.h"
#include "Game/KT1/Host/StepCosts.h" // KT1 hook: opt-in wall times
#include "Game/KT1/Core/Move/PathQueue.h"
#include "Game/KT1/Core/Move/TrafficChecks.h"
#include "System/SupComSimSwitch.h"
#include "System/Threading/SupComPathRequests.h"
#include "PathingState.h"
#include "PathConstants.h"
#include "PathFinder.h"
#include "PathEstimator.h"
#include "PathFlowMap.hpp"
#include "PathHeatMap.h"
#include "PathLog.h"
#include "PathMemPool.h"
#include "PathSearch.h"
#include "SupComPathBatch.h"
#include "SupComPathStats.h"
#include <optional>
#include <algorithm>
#include <vector>
#include "Registry.h"
#include "Map/MapInfo.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"
#include "System/Threading/ThreadPool.h"

#include "PathGlobal.h"
#include "SupComPathEarlyStop.h"
#include "System/Config/ConfigHandler.h"
#include "Sim/Misc/GlobalSynced.h"

CONFIG(bool, SupComPathLog).defaultValue(false).description("supcom: log each path request's searches (raw line, max-, med- and low-res results), for diagnosis; no effect on the game.");
static bool SupComPathLogOn() { static const bool on = configHandler->GetBool("SupComPathLog"); return on; }

#include "System/Misc/TracyDefs.h"

// #include "Game/GlobalUnsynced.h"
// #include "Game/SelectedUnitsHandler.h"
// #include "Rendering/IPathDrawer.h"
// #define DEBUG_DRAWING_ENABLED ((gs->cheatEnabled || gu->spectatingFullView) && pathDrawer->IsEnabled())

// MH Note: Init NumThreads * 3 Finders (IPAthFinder) rather than static init here.

/*
static CPathFinder    gMaxResPF;
static CPathEstimator gMedResPE;
static CPathEstimator gLowResPE;
*/

namespace HAPFS {

int debugLoggingActive = -1;

// KT1 development, mod option kt1pathtakeovers (default 0, main thread only, changes nothing): how often a unit's waiting next piece of a route
// is taken over by a whole new route, and how often two such routes of one step start in one block of a rough map with goals in one block. Only
// then could the order in which the threads came reach a route (PathQueue.h, kt1pathinorder 0). A line each 10 s.
namespace {
struct TakeoverCount {
	struct Route { int pathType; int2 start, goal; float radius; };
	std::vector<Route> step;
	int all = 0, steps = 0, two = 0, medium = 0, low = 0;

	static bool On() { static const SupComSimSwitch::Switch on{"KT1PathTakeovers", false}; return on; }
	void Note(const MoveDef* md, const float3& start, const float3& goal, float radius) {
		const auto square = [](const float3& p) { return int2(int(p.x) / SQUARE_SIZE, int(p.z) / SQUARE_SIZE); };
		step.push_back({ int(md->pathType), square(start), square(goal), radius });
	}
	bool Shared(int block) const {
		const auto same = [block](const int2& a, const int2& b) { return a.x / block == b.x / block && a.y / block == b.y / block; };
		for (size_t i = 0; i < step.size(); ++i) {
			for (size_t j = i + 1; j < step.size(); ++j) {
				const Route& a = step[i];
				const Route& b = step[j];
				if (a.pathType == b.pathType && a.radius == b.radius && same(a.start, b.start) && same(a.goal, b.goal)) return true;
			}
		}
		return false;
	}
	void EndStep(int frame) {
		all += int(step.size());
		steps += !step.empty();
		two += step.size() > 1;
		medium += Shared(MEDRES_PE_BLOCKSIZE);
		low += Shared(LOWRES_PE_BLOCKSIZE);
		step.clear();
		if (frame > 0 && frame % (10 * GAME_SPEED) == 0)
			LOG("[KT1PathTakeovers] frame=%d taken over=%d in %d steps, steps with two or more=%d, of these in one block: medium map %d, low map %d", frame, all, steps, two, medium, low);
	}
} takeovers;
}

// KT1 hook: PTH-002-G (Core/Move/TrafficChecks.h OtherStart). A max-res search that ran out of squares short of its goal is run again from the
// squares beside the unit's, which reach the rows and columns it stepped over; all of them together test no more squares than one search may.
// Synced mod option SupComPathOtherStart, default 1 (0: the stock single search)
static IPath::SearchResult MaxResPath(
	IPathFinder* pf,
	const MoveDef& moveDef,
	const CPathFinderDef& pfDef,
	const CSolidObject* owner,
	const float3& startPos,
	IPath::Path& path,
	const unsigned int maxNodes
) {
	const IPath::SearchResult first = pf->GetPath(moveDef, pfDef, owner, startPos, path, maxNodes);

	static const SupComSimSwitch::Switch on{"SupComPathOtherStart", true};
	if (!on || owner == nullptr || first == IPath::Error || !pfDef.allowDefPath)
		return first;

	// MO3a (WORKER-ROUND, L22080, L22118): the other gap lay on the rows this search steps over, so the way led through the engineer. Asked only
	// by a unit that plans again round who stands ahead of it (LineHeld), never by every unit of a crowd
	const float idle = moveDef.speedModMults[MoveDef::SPEEDMOD_MOBILE_IDLE_MULT];
	const CUnit* unit = static_cast<const CUnit*>(owner);   // a solid object with a move def is a unit
	const bool costsThrough = KT1::Core::Move::ThroughStander(path.pathCost, idle);
	// PTH-008-E2: or round the end of the wall, past the gap that unit stands in. Synced mod option SupComPathPastGap, default 1
	static const SupComSimSwitch::Switch pastGap{"SupComPathPastGap", true};
	const bool far = pastGap && !costsThrough
		&& KT1::Core::Move::LongerWay(path.pathCost, pfDef.Heuristic(startPos.x / SQUARE_SIZE, startPos.z / SQUARE_SIZE, 1));
	const bool held = first == IPath::Ok && (costsThrough || far) && unit->moveType != nullptr && unit->moveType->LineHeld(startPos, pfDef.wsGoalPos);
	const bool through = held && costsThrough;
	const bool detour = held && far;

	unsigned int tested = pf->openBlockBuffer.GetSize();
	if (!KT1::Core::Move::TriesOtherStart(first == IPath::Ok && !held, pfDef.startInGoalRadius, tested, pf->maxBlocksToBeSearched))
		return first;

	const int thread = ThreadPool::GetThreadNum();
	for (int i = 0; i < 3 && tested < maxNodes; i++) {
		const auto sq = KT1::Core::Move::OtherStart(startPos.x / SQUARE_SIZE, startPos.z / SQUARE_SIZE, i);
		if (sq.x >= mapDims.mapx || sq.z >= mapDims.mapy)
			continue;
		if ((CMoveMath::IsBlocked(moveDef, sq.x, sq.z, owner, thread) & CMoveMath::BLOCK_STRUCTURE) != 0)
			continue;

		IPath::Path other;
		const float3 from((sq.x + 0.5f) * SQUARE_SIZE, startPos.y, (sq.z + 0.5f) * SQUARE_SIZE);
		const IPath::SearchResult result = pf->GetPath(moveDef, pfDef, owner, from, other, maxNodes - tested);
		// a detour: the shortest way of all the starts; a way that leads through the unit costs far more than any of them
		const bool shorter = detour && result == IPath::Ok && KT1::Core::Move::LongerWay(path.pathCost, other.pathCost);
		if (shorter) {
			if (SupComPathLogOn())
				LOG("[SupComPath] f=%d unit %d a way of %.1f steps from (%d, %d), %.1f from its own square", gs->frameNum, owner->id,
					other.pathCost, sq.x, sq.z, path.pathCost);
			path = std::move(other);
		}
		if (result == IPath::Ok && !detour && (!through || KT1::Core::Move::WayRoundStander(other.pathCost, path.pathCost, idle))) {
			if (SupComPathLogOn())
				LOG("[SupComPath] f=%d unit %d no way from square (%d, %d), a way from (%d, %d)", gs->frameNum, owner->id,
					int(startPos.x / SQUARE_SIZE), int(startPos.z / SQUARE_SIZE), sq.x, sq.z);
			path = std::move(other);
			return result;
		}
		tested += pf->openBlockBuffer.GetSize();
	}
	return first;
}

enum {
	PATH_LOW_RES = 0,
	PATH_MED_RES = 1,
	PATH_ESTIMATOR_LEVELS,

	PATH_MAX_RES = 2,
	PATH_ALL_LEVELS,
};

static PathingState pathingStates[PATH_ESTIMATOR_LEVELS];

const CPathFinder* CPathManager::GetMaxResPF() const { return &maxResPFs[0]; }
const CPathEstimator* CPathManager::GetMedResPE() const { return &medResPEs[0]; }
const CPathEstimator* CPathManager::GetLowResPE() const { return &lowResPEs[0]; }
const PathingState* CPathManager::GetMedResPS() const { return &pathingStates[PATH_MED_RES]; }
const PathingState* CPathManager::GetLowResPS() const { return &pathingStates[PATH_LOW_RES]; }

CPathManager::CPathManager()
// : maxResPF(nullptr)
// , medResPE(nullptr)
// , lowResPE(nullptr)
: pathFlowMap(nullptr)
, pathHeatMap(nullptr)
, nextPathID(0)
{
	IPathFinder::InitStatic();
	CPathFinder::InitStatic();

	InitStatic();

	pathFlowMap = PathFlowMap::GetInstance();
	gPathHeatMap.Init(PATH_HEATMAP_XSCALE, PATH_HEATMAP_ZSCALE);
	pathHeatMap = &gPathHeatMap;

	constexpr size_t initialPathMapSize = 1024;
	pathMap.reserve(initialPathMapSize);

	// PathNode::nodePos is an ushort2, PathNode::nodeNum is an int
	// therefore the maximum map size is limited to 64k*64k squares
	assert(mapDims.mapx <= 0xFFFFU && mapDims.mapy <= 0xFFFFU);
}

void CPathManager::InitStatic()
{
	RECOIL_DETAILED_TRACY_ZONE;
	pathFinderGroups = std::max(ThreadPool::GetNumThreads(), SupComThreading::PATH_LANES); // supcom: PathLanes keeps PATH_LANES groups

	LOG("TK CPathManager::InitStatic: %d threads available", pathFinderGroups);

	// pathFinders[i] = pfMemPool.alloc<CPathFinder>(true);

	const size_t pathFinderCount = PATH_ALL_LEVELS * pathFinderGroups;
	const size_t medLowResMem = sizeof(CPathEstimator) * pathFinderGroups;
	const size_t maxResMem = sizeof(CPathFinder) * pathFinderGroups;

	const size_t totalMem = medLowResMem*PATH_ESTIMATOR_LEVELS + maxResMem;

	const size_t lowResPEsOffset = 0;
	const size_t medResPEsOffset = lowResPEsOffset + medLowResMem;
	const size_t maxResPFsOffset = medResPEsOffset + medLowResMem;

	char* baseAddr = reinterpret_cast<char*>(::operator new(totalMem));
	lowResPEs = reinterpret_cast<CPathEstimator*>( baseAddr + lowResPEsOffset );
	medResPEs = reinterpret_cast<CPathEstimator*>( baseAddr + medResPEsOffset );
	maxResPFs = reinterpret_cast<CPathFinder*>   ( baseAddr + maxResPFsOffset );

	for (int i = 0; i<pathFinderGroups; ++i){
		new (&lowResPEs[i]) CPathEstimator();
		new (&medResPEs[i]) CPathEstimator();
		new (&maxResPFs[i]) CPathFinder();
	}

	std::vector<IPathFinder*> newPathFinders(pathFinderCount);
	for (int i = 0; i<pathFinderGroups; ++i){
		newPathFinders[i*PATH_ALL_LEVELS + PATH_LOW_RES] = &lowResPEs[i];
		newPathFinders[i*PATH_ALL_LEVELS + PATH_MED_RES] = &medResPEs[i];
		newPathFinders[i*PATH_ALL_LEVELS + PATH_MAX_RES] = &maxResPFs[i];
	}

	pathFinders = std::move(newPathFinders);

	constexpr size_t memoryPageSize = 4096;

	//finalized = true;
}

CPathManager::~CPathManager()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// Finalize is not called in case of forced exit
	// if (maxResPF != nullptr) {
	// 	lowResPE->Kill();
	// 	medResPE->Kill();
	// 	maxResPF->Kill();

	// 	maxResPF = nullptr;
	// 	medResPE = nullptr;
	// 	lowResPE = nullptr;
	// }

	for (int i = 0; i<pathFinders.size(); ++i){
		if (pathFinders[i] != nullptr){
			pathFinders[i]->Kill();
			(*pathFinders[i]).~IPathFinder();
		}
	}

	pathFinders.clear();

	if (lowResPEs != nullptr) {
		::operator delete(lowResPEs);
		lowResPEs = nullptr;
	}

	for (int i=0; i<PATH_ESTIMATOR_LEVELS; ++i)
		pathingStates[i].Terminate();

	PathHeatMap::FreeInstance(pathHeatMap);
	PathFlowMap::FreeInstance(pathFlowMap);
	IPathFinder::KillStatic();
	PathingState::KillStatic();

	registry.clear();
	callerIndex.Clear();
}


void CPathManager::RemoveCacheFiles()
{
	RECOIL_DETAILED_TRACY_ZONE;
	pathingStates[PATH_MED_RES].RemoveCacheFile("pe" , mapInfo->map.name);
	pathingStates[PATH_LOW_RES].RemoveCacheFile("pe2", mapInfo->map.name);
}


std::uint32_t CPathManager::GetPathCheckSum() const {
	assert(IsFinalized());

	// MH: At the moment, blockstate cannot be synced.
	//     VertexCost can but need next phase work to make that happen.
	return ( pathingStates[PATH_MED_RES].GetPathChecksum()
		   + pathingStates[PATH_LOW_RES].GetPathChecksum() );

	//return (medResPE->GetPathChecksum() + lowResPE->GetPathChecksum());
}

std::int64_t CPathManager::Finalize()
{
	RECOIL_DETAILED_TRACY_ZONE;
	const spring_time t0 = spring_gettime();

	{
		std::vector<IPathFinder*> maxResList(pathFinderGroups);
		std::vector<IPathFinder*> medResList(pathFinderGroups);

		for (int i = 0; i<pathFinderGroups; ++i){
			maxResPFs[i].Init(true);
			medResPEs[i].Init(&maxResPFs[i], MEDRES_PE_BLOCKSIZE, &pathingStates[PATH_MED_RES]);
			lowResPEs[i].Init(&medResPEs[i], LOWRES_PE_BLOCKSIZE, &pathingStates[PATH_LOW_RES]);
			maxResList[i] = &maxResPFs[i];
			medResList[i] = &medResPEs[i];
			LOG("TK CPathManager::Finalize PathFinder 0x%p has BLOCKSIZE %d", &maxResPFs[i], maxResPFs[i].BLOCK_SIZE);
		}
		
		pathingStates[PATH_MED_RES].Init(std::move(maxResList), nullptr,                      MEDRES_PE_BLOCKSIZE, "pe" , mapInfo->map.name);
		pathingStates[PATH_LOW_RES].Init(std::move(medResList), &pathingStates[PATH_MED_RES], LOWRES_PE_BLOCKSIZE, "pe2", mapInfo->map.name);
	}

	finalized = true;

	const spring_time dt = spring_gettime() - t0;
	return (dt.toMilliSecsi());
}

std::int64_t CPathManager::PostFinalizeRefresh()
{
	RECOIL_DETAILED_TRACY_ZONE;
	const spring_time t0 = spring_gettime();

	// supcom: after a load the estimators hold the saved costs and update queues; a
	// full refresh here would apply queued updates the saved game had not done yet
	if (finalized && !stateLoaded)
	{
		pathingStates[PATH_MED_RES].UpdateVertexPathCosts(-1);
		pathingStates[PATH_LOW_RES].UpdateVertexPathCosts(-1);
	}

	const spring_time dt = spring_gettime() - t0;
	return (dt.toMilliSecsi());
}

void CPathManager::FinalizePath(MultiPath* path, const float3 startPos, const float3 goalPos)
{
	ZoneScoped;
	IPath::Path* sp = &path->lowResPath;
	IPath::Path* ep = &path->maxResPath;

	if (!path->medResPath.path.empty())
		sp = &path->medResPath;
	if (!path->maxResPath.path.empty())
		sp = &path->maxResPath;

	if (!sp->path.empty()) {
		sp->path.back() = startPos;
		sp->path.back().y = CMoveMath::yLevel(*path->moveDef, sp->path.back());
	}

	if (!path->maxResPath.path.empty() && !path->medResPath.path.empty())
		path->medResPath.path.back() = path->maxResPath.path.front();

	if (!path->medResPath.path.empty() && !path->lowResPath.path.empty())
		path->lowResPath.path.back() = path->medResPath.path.front();

	// A bounded search may stop at the closest reachable point. Replacing it
	// with the requested goal would add a segment that was never searched.
	if (path->searchResult != IPath::Ok)
		return;


	if (!path->medResPath.path.empty())
		ep = &path->medResPath;
	if (!path->lowResPath.path.empty())
		ep = &path->lowResPath;

	if (!ep->path.empty()) {
		ep->path.front() = goalPos;
		ep->path.front().y = CMoveMath::yLevel(*path->moveDef, ep->path.front());
	}
}


IPath::SearchResult CPathManager::ArrangePath(
	MultiPath* newPath,
	const MoveDef* moveDef,
	const float3& startPos,
	const float3& goalPos,
	CSolidObject* caller
) const {
	RECOIL_DETAILED_TRACY_ZONE;
	CPathFinderDef* pfDef = &newPath->peDef;

	// choose the PF or the PE depending on the projected 2D goal-distance
	// NOTE: this distance can be far smaller than the actual path length!
	// NOTE: take height difference into consideration for "special" cases
	// (unit at top of cliff, goal at bottom or vv.)
	const float heurGoalDist2D = pfDef->Heuristic(startPos.x / SQUARE_SIZE, startPos.z / SQUARE_SIZE, 1) + math::fabs(goalPos.y - startPos.y) / SQUARE_SIZE;
	const float searchDistances[] = {std::numeric_limits<float>::max(), MEDRES_SEARCH_DISTANCE, MAXRES_SEARCH_DISTANCE};

	// MAX_SEARCHED_NODES_PF is 65536, MAXRES_SEARCH_DISTANCE is 50 squares
	// the circular-constraint area therefore is PI*50*50 squares (i.e. 7854
	// rounded up to nearest integer) which means MAX_SEARCHED_NODES_*>>3 is
	// only slightly larger (8192) so the constraint has no purpose even for
	// max-res queries (!)
	assert(MAX_SEARCHED_NODES_PF <= 65536u);
	assert(MAXRES_SEARCH_DISTANCE <= 50.0f);

	constexpr unsigned int nodeLimits[] = {MAX_SEARCHED_NODES_PE >> 3, MAX_SEARCHED_NODES_PE >> 3, MAX_SEARCHED_NODES_PF >> 3};

	constexpr bool useConstraints[] = {false, false, false};
	constexpr bool allowRawSearch[] = {false, false, false};

	// supcom (SupComThreading.h, PathLanes): inside a batch lane the lane's finder group, else the thread's
	const int currentThread = (SupComThreading::pathLane >= 0) ? SupComThreading::pathLane : ThreadPool::GetThreadNum(); // thread ids start at 1.

	IPathFinder* ownPathFinders[] =	{ pathFinders[currentThread*PATH_ALL_LEVELS + PATH_LOW_RES]
									, pathFinders[currentThread*PATH_ALL_LEVELS + PATH_MED_RES]
									, pathFinders[currentThread*PATH_ALL_LEVELS + PATH_MAX_RES]
									};
	//{lowResPE, medResPE, maxResPF};
	IPath::Path* pathObjects[] = {&newPath->lowResPath, &newPath->medResPath, &newPath->maxResPath};

	IPath::SearchResult bestResult = IPath::Error;

	unsigned int bestSearch = -1u; // index
	int logRaw = -1, logLevel[3] = {-1, -1, -1}; // supcom: SupComPathLog

	pfDef->useVerifiedStartBlock = true; // ((caller != nullptr) && ThreadPool::IsInMultiThreadedSection());

	{
		RECOIL_DETAILED_TRACY_ZONE;
		if (heurGoalDist2D <= (MAXRES_SEARCH_DISTANCE * modInfo.pfRawDistMult)) {
			pfDef->AllowRawPathSearch( true);
			pfDef->AllowDefPathSearch(false); // block default search

			// only the max-res CPathFinder implements DoRawSearch
			bestResult = ownPathFinders[PATH_MAX_RES]->GetPath(*moveDef, *pfDef, caller, startPos, *pathObjects[PATH_MAX_RES], nodeLimits[PATH_MAX_RES]);
			bestSearch = PATH_MAX_RES;
			logRaw = int(bestResult);

			pfDef->AllowRawPathSearch(false);
			pfDef->AllowDefPathSearch( true);

			// if (debugLoggingActive == currentThread){
			// 	LOG("RAW PATH Search Result is: %d", bestResult);
			// }
		}

		if (bestResult != IPath::Ok) {
			// try each pathfinder in order from MAX to LOW limited by distance,
			// with constraints disabled for all three since these break search
			// completeness (CPU usage is still limited by MAX_SEARCHED_NODES_*)
			for (int n = PATH_MAX_RES; n >= PATH_LOW_RES; n--) {
				// distance-limits are in ascending order
				if (heurGoalDist2D > searchDistances[n])
					continue;

				pfDef->DisableConstraint(!useConstraints[n]);
				pfDef->AllowRawPathSearch(allowRawSearch[n]);

				const IPath::SearchResult currResult = (n == PATH_MAX_RES)?
					MaxResPath(ownPathFinders[n], *moveDef, *pfDef, caller, startPos, *pathObjects[n], nodeLimits[n]):
					ownPathFinders[n]->GetPath(*moveDef, *pfDef, caller, startPos, *pathObjects[n], nodeLimits[n]);
				logLevel[n] = int(currResult);

				// if (debugLoggingActive == currentThread){
				// 	LOG("PATH level %d Search Result is: %d",  n, currResult);
				// }

				// note: GEQ s.t. MED-OK will be preferred over LOW-OK, etc
				if (currResult >= bestResult)
					continue;

				bestResult = currResult;
				bestSearch = n;

				// if (debugLoggingActive == currentThread){
				// 	LOG("PATH Best level %d Search Result is: %d",  bestSearch, bestResult);
				// }

				if (currResult == IPath::Ok)
					break;
			}
		}
	}

	if (SupComPathLogOn() && caller != nullptr)
		LOG("[SupComPath] f=%d unit %d start (%d, %d) goal (%d, %d) heur %.1f raw %d max %d med %d low %d best %d level %d points %d",
			gs->frameNum, caller->id, int(startPos.x / SQUARE_SIZE), int(startPos.z / SQUARE_SIZE), int(pfDef->goalSquareX), int(pfDef->goalSquareZ),
			heurGoalDist2D, logRaw, logLevel[PATH_MAX_RES], logLevel[PATH_MED_RES], logLevel[PATH_LOW_RES], int(bestResult), int(bestSearch),
			(bestSearch <= PATH_MAX_RES)? int(pathObjects[bestSearch]->path.size()): -1);

	for (unsigned int n = PATH_LOW_RES; n <= PATH_MAX_RES; n++) {
		if (n != bestSearch) {
			pathObjects[n]->path.clear();
			pathObjects[n]->squares.clear();

			// if (debugLoggingActive == currentThread){
			// 	LOG("PATH level %d clearing paths",  n);
			// }
		}
	}

	if (bestResult == IPath::Ok)
		return bestResult;

	// if we did not get a complete path with distance/search
	// constraints enabled, run a final unconstrained fallback
	// MED search (unconstrained MAX search is not useful with
	// current node limits and could kill performance without)
	if (heurGoalDist2D > searchDistances[PATH_MED_RES]) {
		pfDef->DisableConstraint(true);

		// Keep the route belonging to the winning search. A failed fallback must
		// not erase the low-resolution route to the closest reachable point.
		const auto fallback = ownPathFinders[PATH_MED_RES]->GetPath(*moveDef, *pfDef, caller, startPos, *pathObjects[PATH_MED_RES], nodeLimits[PATH_MED_RES]);
		const int discarded = fallback <= bestResult ? PATH_LOW_RES : PATH_MED_RES;
		pathObjects[discarded]->path.clear();
		pathObjects[discarded]->squares.clear();
		bestResult = std::min(bestResult, fallback);

		// if (debugLoggingActive == currentThread){
		// 	LOG("Last ditched pathing attempt result is", bestResult);
		// }
	
	}

	return bestResult;
}

void CPathManager::DeletePath(unsigned int pathID, bool /* force ignored*/) {
	if (pathID == 0)
		return;
	{
		RECOIL_DETAILED_TRACY_ZONE;
		const std::lock_guard<std::mutex> lock(pathMapUpdate); // TODO: remove this? not called in MT sections anymore?
		const auto pi = pathMap.find(pathID);

		if (pi == pathMap.end())
			return;

		pathMap.erase(pi);

		PathSearch* existingSearch = nullptr;
		auto searchView = registry.view<PathSearch>();
		for ( entt::entity entity : searchView ) {
			auto& search = searchView.get<PathSearch>(entity);
			if (search.pathId == pathID) {
				callerIndex.Remove(search.caller, entity);
				registry.destroy(entity);
			}
		};
	}
}

/*
KT1 (march-speed): the queued request of one caller, or entt::null. With the SupComCallerIndex mod option on, an index
answers instead of the scan over every queued request (n orders cost n*n steps in a large group order). A caller has
at most one queued request, so both give the same entity. The index rebuilds by one scan whenever its count differs
from the registry's, and every answer is checked against the registry.
*/
bool CPathManager::CallerIndexOn()
{
	if (callerIndexSwitch < 0)
		callerIndexSwitch = SupComSimSwitch::Get("SupComCallerIndex", false) ? 1 : 0;
	return (callerIndexSwitch == 1);
}

entt::entity CPathManager::FindSearchOf(const CSolidObject* caller)
{
	auto searchView = registry.view<PathSearch>();

	if (caller != nullptr && CallerIndexOn()) {
		if (!callerIndex.InSync(searchView.size())) {
			callerIndex.Rebuild(searchView, [&](entt::entity e) -> const void* {
				return searchView.get<PathSearch>(e).caller;
			});
		}
		entt::entity found = entt::null;
		const bool hit = callerIndex.Find(caller, [&](entt::entity e) {
			return registry.valid(e) && registry.all_of<PathSearch>(e) && registry.get<PathSearch>(e).caller == caller;
		}, found);
		return (hit ? found : entt::entity(entt::null));
	}

	for ( entt::entity entity : searchView ) {
		if (searchView.get<PathSearch>(entity).caller == caller)
			return entity;
	}
	return entt::null;
}

/*
Request a new multipath, store the result and return a handle-id to it.
*/
unsigned int CPathManager::RequestPath(
	CSolidObject* caller,
	const MoveDef* moveDef,
	float3 startPos,
	float3 goalPos,
	float goalRadius,
	bool synced,
	bool immediateResult
) {
	unsigned int pathId = 0;

	if (!IsFinalized())
		return 0;

	if (synced && !immediateResult) {
		assert(!ThreadPool::IsInMultiThreadedSection());

		PathSearch* existingSearch = nullptr;
		if (caller != nullptr) {
			const entt::entity found = FindSearchOf(caller);
			if (found != entt::null) {
				if (TakeoverCount::On() && registry.all_of<PathExtension>(found))
					takeovers.Note(moveDef, startPos, goalPos, goalRadius);
				// A new destination replaces the whole route. Leaving the extension tag here
				// would refine an empty path and leave its result permanently pending.
				registry.remove<PathExtension>(found);
				existingSearch = &registry.get<PathSearch>(found);
			}
		}

		MultiPath newPath = MultiPath(moveDef, startPos, goalPos, goalRadius);
		newPath.searchResult = IPath::SearchResult::Unitialized;

		if (existingSearch == nullptr) {
			pathId = Store(newPath);
			entt::entity searchEntity = registry.create();
			registry.emplace<PathSearch>(searchEntity, caller, moveDef, startPos, goalPos, goalRadius, pathId);
			callerIndex.Add(caller, searchEntity);
		}
		else {
			pathId = existingSearch->pathId;
			MultiPath* curMultiPath = GetMultiPath(existingSearch->pathId);
			*curMultiPath = std::move(newPath);
			*existingSearch = std::move(PathSearch(caller, moveDef, startPos, goalPos, goalRadius, pathId));
		}
	}
	else {
		MultiPath newPath = IssuePathRequest(caller, moveDef, startPos, goalPos, goalRadius, synced);
		pathId = Store(newPath);
	}

	return pathId;
}

CPathManager::MultiPath CPathManager::IssuePathRequest(
	CSolidObject* caller,
	const MoveDef* moveDef,
	float3 startPos,
	float3 goalPos,
	float goalRadius,
	bool synced
) {
	ZoneScoped;

	startPos.ClampInBounds();
	goalPos.ClampInBounds();

	// Create an estimator definition.
	goalRadius = std::max<float>(goalRadius, PATH_NODE_SPACING * SQUARE_SIZE); //FIXME do on a per PE & PF level?
	assert(moveDef == moveDefHandler.GetMoveDefByPathType(moveDef->pathType));

	MultiPath newPath = MultiPath(moveDef, startPos, goalPos, goalRadius);
	newPath.finalGoal = goalPos;
	newPath.caller = caller;
	newPath.peDef.synced = synced;

	// supcom hook (SupComPathEarlyStop.h, PathEarlyStop): a walled-in start gives the stock result, Error, without the searches
	if (SupComPathEarlyStop::On() && SupComPathEarlyStop::StartWalledIn(*moveDef, startPos, goalPos, goalRadius, caller)) {
		newPath.searchResult = IPath::Error;
		return newPath;
	}

	// supcom (PERF-REVIEW-F P1a): the two parts of a request timed on the main thread (engine timers, "debug 1")
	static TimerNameRegistrar tnrArrange("Sim::PathRequests::Arrange");
	static TimerNameRegistrar tnrRefine("Sim::PathRequests::Refine");
	const bool mainThread = (ThreadPool::GetThreadNum() == 0);
	std::optional<ScopedTimer> arrangeTimer;
	if (mainThread)
		arrangeTimer.emplace(hashString("Sim::PathRequests::Arrange"));
	const IPath::SearchResult result = ArrangePath(&newPath, moveDef, startPos, goalPos, caller);
	arrangeTimer.reset();
	newPath.searchResult = result;
	if (result != IPath::Error) {
		if (newPath.maxResPath.path.empty()) {
			if (result != IPath::CantGetCloser) {
				std::optional<ScopedTimer> refineTimer;
				if (mainThread)
					refineTimer.emplace(hashString("Sim::PathRequests::Refine"));
				LowRes2MaxRes(newPath, startPos, caller, synced);
			} else {
				// add one dummy waypoint so that the calling MoveType
				// does not consider this request a failure, which can
				// happen when startPos is very close to goalPos
				//
				// otherwise, code relying on MoveType::progressState
				// (eg. BuilderCAI::MoveInBuildRange) would misbehave
				// (eg. reject build orders)
				newPath.maxResPath.path.push_back(startPos);
				newPath.maxResPath.squares.push_back(int2(startPos.x / SQUARE_SIZE, startPos.z / SQUARE_SIZE));
			}
		}

		FinalizePath(&newPath, startPos, goalPos);
	}
	return newPath;
}


// converts part of a med-res or low-res that has a path into a max-res path
// HAPFS used to got low -> med, and then med -> max, but there are times when low and med disagree on whether an area
// can be routed through and so could end up with units turning around mid path.
void CPathManager::LowRes2MaxRes(MultiPath& multiPath, const float3& startPos, const CSolidObject* owner, bool synced) const
{
	ZoneScoped;
	assert(IsFinalized());

	IPath::Path& maxResPath = multiPath.maxResPath;
	IPath::Path& lowResPath = (multiPath.medResPath.path.size() > 0) ? multiPath.medResPath : multiPath.lowResPath;

	if (lowResPath.path.empty())
		return;

	lowResPath.path.pop_back();

	// remove med-res waypoints until the next one is far enough
	// note: this should normally never consume the entire path!
	while (!lowResPath.path.empty() && startPos.SqDistance2D(lowResPath.path.back()) < Square(MAXRES_SEARCH_DISTANCE_EXT)) {
		lowResPath.path.pop_back();
	}

	// get the goal of the detailed search
	float3 goalPos = lowResPath.pathGoal;
	if (!lowResPath.path.empty())
		goalPos = lowResPath.path.back();

	// define the search
	CCircularSearchConstraint rangedGoalDef(startPos, goalPos, 0.0f, 2.0f, Square(MAXRES_SEARCH_DISTANCE));
	rangedGoalDef.synced = synced;
	// TODO
	// rangedGoalDef.allowRawPath = true;

	// Perform the search.
	// If this is the final improvement of the path, then use the original goal.
	const auto& pfd = (lowResPath.path.empty()) ? multiPath.peDef : rangedGoalDef;

	auto maxResPF = &maxResPFs[(SupComThreading::pathLane >= 0) ? SupComThreading::pathLane : ThreadPool::GetThreadNum()]; // supcom: PathLanes

	const IPath::SearchResult result = MaxResPath(maxResPF, *multiPath.moveDef, pfd, owner, startPos, maxResPath, MAX_SEARCHED_NODES_ON_REFINE);

	// Final refinement can hit its node limit even when the coarse search succeeded.
	if (lowResPath.path.empty() && result == IPath::GoalOutOfRange)
		multiPath.searchResult = result;

	// If no refined path could be found, set goal as desired goal.
	if (result == IPath::CantGetCloser || result == IPath::Error) {
		maxResPath.pathGoal = goalPos;
	}
}

/*
Removes and return the next waypoint in the multipath corresponding to given id.
*/
float3 CPathManager::NextWayPoint(
	const CSolidObject* owner,
	unsigned int pathID,
	unsigned int numRetries,
	float3 callerPos,
	float radius,
	bool synced
) {
	ZoneScoped;

	const float3 noPathPoint = -XZVector;

	if (!IsFinalized())
		return noPathPoint;

	// 0 indicates the null-path ID
	if (pathID == 0)
		return noPathPoint;

	// find corresponding multipath entry
	MultiPath localMultiPath = GetMultiPathMT(pathID);

	auto createTempWaypoint = [](const float3& sourcePoint, const float3& targetPoint){
		const float3  targetDirec = (targetPoint - sourcePoint).SafeNormalize() * SQUARE_SIZE;
		return float3(sourcePoint.x + targetDirec.x, -1.0f, sourcePoint.z + targetDirec.z);
	};

	if (localMultiPath.searchResult == IPath::SearchResult::Unitialized) {
		return createTempWaypoint(callerPos, localMultiPath.peDef.wsGoalPos);
	}
	else if (localMultiPath.searchResult == IPath::SearchResult::Error) {
		return noPathPoint;
	}

	MultiPath* multiPath = localMultiPath.moveDef != nullptr ? &localMultiPath : nullptr;
	if (multiPath == nullptr)
		return noPathPoint;

	IPath::Path& maxResPath = multiPath->maxResPath;
	IPath::Path& lowResPath = (multiPath->medResPath.path.size() > 0) ? multiPath->medResPath : multiPath->lowResPath;

	if (callerPos == ZeroVector) {
		if (owner != nullptr)
			callerPos = owner->pos;
		else if (!maxResPath.path.empty())
			callerPos = maxResPath.path.back();
	}

	assert(multiPath->peDef.synced == synced);

	using KT1::Core::PathQueue::Refinement;
	const auto nextSegment = [&]() {
		const bool nearSegment = !lowResPath.path.empty() && lowResPath.path.back().SqDistance2D(callerPos) < Square(MAXRES_SEARCH_DISTANCE_EXT);
		return KT1::Core::PathQueue::NextSegment(!lowResPath.path.empty(), maxResPath.path.size(), nearSegment, synced, owner != nullptr);
	};

	// This position is used to resolve maxres query start points.
	// In longer paths, if this isn't updated to the caller's current
	// position, then the query will produce incorrect results.
	multiPath->peDef.wsStartPos = callerPos;

	// Lua scratch paths are immediate even in synced code. Refine the local copy:
	// recursing by ID would fetch the previous segment again before it was saved.
	const auto refine = [&]() {
		assert(!ThreadPool::IsInMultiThreadedSection());
		LowRes2MaxRes(*multiPath, callerPos, owner, synced);
		FinalizePath(multiPath, callerPos, multiPath->finalGoal);
	};
	if (nextSegment() == Refinement::Immediate)
		refine();

	float3 waypoint = noPathPoint;

	for (;;) {
		// eat waypoints from the max-res path until we
		// find one that lies outside the search-radius
		// or equals the goal
		//
		// if this is not possible, then either we are
		// at the goal OR the path could not reach all
		// the way to it (ie. a GoalOutOfRange result)
		// OR we are stuck on an impassable square
		if (maxResPath.path.empty()) {
			if (lowResPath.path.empty()) {
				if (multiPath->searchResult == IPath::Ok)
					waypoint = multiPath->finalGoal;
				// GroundMoveType looks one point ahead. Repeat the last reachable point
				// so it can get there before signalling failure, rather than failing a leg early.
				else if (owner != nullptr && multiPath->searchResult == IPath::GoalOutOfRange && !maxResPath.squares.empty())
					waypoint = maxResPath.pathGoal * XZVector;

				// [else]
				// reached in the CantGetCloser case for any max-res searches
				// that start within their goal radius (ie. have no waypoints)
				// RequestPath always puts startPos into maxResPath to handle
				// this so waypoint will have been set to it (during previous
				// iteration) if we end up here
			} else {
				if (nextSegment() == Refinement::Immediate) {
					if (numRetries >= MAX_PATH_REFINEMENT_DEPTH) break;
					++numRetries;
					refine();
					continue;
				}
				// Refinement owns the coarse cursor. Even a large waypoint radius
				// must not discard the segment while its search waits in the queue.
				if (waypoint == noPathPoint)
					waypoint = createTempWaypoint(callerPos, lowResPath.path.back());
			}

			break;
		} else {
			// y=0 indicates this is not a temporary waypoint
			waypoint = maxResPath.path.back() * XZVector;
			maxResPath.path.pop_back();
		}
		if (callerPos.SqDistance2D(waypoint) >= Square(radius) || waypoint == maxResPath.pathGoal)
			break;
	}

	// Consuming several nearby points can make the next segment due on this call.
	if (nextSegment() == Refinement::Queued) {
		std::lock_guard<std::mutex> lock(pathMapUpdate);

		const bool existingSearch = (FindSearchOf(owner) != entt::null);

		// if found then a full path search is underway, so don't mess with it.
		// Or an extension has been requested, but that doesn't need to be done twice in a row.
		if (!existingSearch) {
			// try to look further ahead for the start point.
			float3 startPos = (!maxResPath.path.empty()) ? maxResPath.path.back() : callerPos;
			if (maxResPath.path.empty() && waypoint.y != (-1.f)) {
				startPos = (!waypoint.same(noPathPoint)) ? waypoint : startPos;
			}
			entt::entity pathExtendEntity = registry.create();
			registry.emplace<PathSearch>(pathExtendEntity
					, const_cast<CSolidObject*>(owner) // TODO: sort this const issue out
					, multiPath->moveDef, startPos, multiPath->peDef.wsGoalPos, radius, pathID);
			registry.emplace<PathExtension>(pathExtendEntity, ExtendPathResType::EXTEND_MAX_RES );
			callerIndex.Add(owner, pathExtendEntity);
		}
	}

	UpdateMultiPathMT(pathID, localMultiPath);
	return waypoint;
}


CPathManager::MultiPath CPathManager::ExpandCurrentPath(
		const CSolidObject* owner,
		unsigned int pathID,
		unsigned int numRetries,
		float3 callerPos,
		float radius,
		bool extendMedResPath
) {
	ZoneScoped;

	// find corresponding multipath entry
	MultiPath localMultiPath = GetMultiPathMT(pathID);
	MultiPath* multiPath = &localMultiPath;

	if (!IsFinalized())
		return localMultiPath;

	// This position is used to resolve maxres query start points.
	// In longer paths, if this isn't updated to the caller's current
	// position, then the query will produce incorrect results.
	multiPath->peDef.wsStartPos = callerPos;

	LowRes2MaxRes(*multiPath, callerPos, owner, true);
	FinalizePath(multiPath, callerPos, multiPath->finalGoal);

	localMultiPath.updated = true;
	return localMultiPath;
}


// Tells estimators about changes in or on the map.
void CPathManager::TerrainChange(unsigned int x1, unsigned int z1, unsigned int x2, unsigned int z2, unsigned int /*type*/) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!IsFinalized())
		return;
		
	auto medResPE = &pathingStates[PATH_MED_RES];
	auto lowResPE = &pathingStates[PATH_LOW_RES];

	medResPE->MapChanged(x1, z1, x2, z2);
	lowResPE->MapChanged(x1, z1, x2, z2);
}



void CPathManager::Update()
{
	{
		SCOPED_TIMER("Sim::PathUpdates");
		assert(IsFinalized());

		//pathFlowMap->Update();
		pathHeatMap->Update();

		auto medResPE = &pathingStates[PATH_MED_RES];
		auto lowResPE = &pathingStates[PATH_LOW_RES];

		if (gs->frameNum >= frameNumToRefreshPathStateWorkloadRatio) {
			const auto medResUpdatesCount = std::max(0.01f, float(medResPE->getCountOfUpdates()));
			const auto lowResUpdatesCount = std::max(0.01f, float(lowResPE->getCountOfUpdates()));
			const auto ratio = std::min(medResUpdatesCount / lowResUpdatesCount, float(std::numeric_limits<int>::max()));

			if (ratio < 1.f) {
				highPriorityResPS = lowResPE;
				lowPriorityResPS = medResPE;
				const auto invRatio = std::min(1.f / ratio, float(std::numeric_limits<int>::max()));
				pathStateWorkloadRatio = std::clamp(int(invRatio + .5f)+1, 1, GAME_SPEED);
			} else {
				highPriorityResPS = medResPE;
				lowPriorityResPS = lowResPE;
				pathStateWorkloadRatio = std::clamp(int(ratio + .5f)+1, 1, GAME_SPEED);
			}

			// LOG("PATH medResUpdatesCount=%f lowResUpdatesCount=%f ratio=%f pathStateWorkloadRatio=%d"
			// 		, medResUpdatesCount, lowResUpdatesCount, ratio, pathStateWorkloadRatio);

			frameNumToRefreshPathStateWorkloadRatio = gs->frameNum + GAME_SPEED;
		}

		// KT1 hook: rr-052 (SupComCoarseWaits). The two levels share the frames. A coarse level whose blocks all wait for finer ones does nothing
		// with its frame, and the finer level caught up later for it (PTH-CORNER, L22836): the finer level takes the frame then
		PathingState* turn = (gs->frameNum % pathStateWorkloadRatio)? highPriorityResPS: lowPriorityResPS;
		const bool waiting = turn == lowResPE && turn->getCountOfUpdates() > 0;
		if (!turn->Update() && waiting)
			medResPE->Update();
	}
	{
		SCOPED_TIMER("Sim::PathRequests");

		auto pathSearchView = registry.view<PathSearch>();
		// supcom (SupComPathStats.h, PTH-005 v5 R8, R9): at most PathRequestCap() queued requests of one army (the caller's
		// team) are planned in one frame; the rest of that army's wait in order (oldest path id first) for the next frames.
		// Armies never wait for each other (R9: two armies' bursts take the time of one). While no army is over the cap the
		// newest path id goes first. Team and path id are synced, so every client, and a loaded match, plans the same requests in the same order.
		static std::vector<entt::entity> planned;
		static std::vector<int> perTeam(MAX_TEAMS + 1, 0);
		planned.assign(pathSearchView.begin(), pathSearchView.end());
		if (pathRequestCap < 0)
			pathRequestCap = SupComPathStats::PathRequestCap();
		if (TakeoverCount::On())
			takeovers.EndStep(gs->frameNum);
		static const SupComSimSwitch::Switch inOrder{"KT1PathInOrder", true};
		KT1::Core::PathQueue::Select(planned, perTeam, pathRequestCap,
			[&pathSearchView](entt::entity e) {
				const CSolidObject* c = pathSearchView.get<PathSearch>(e).caller;
				return (c != nullptr && c->team >= 0 && c->team < MAX_TEAMS) ? c->team : MAX_TEAMS;
			},
			[&pathSearchView](entt::entity e) { return pathSearchView.get<PathSearch>(e).pathId; }, inOrder);
		const int statRequests = int(planned.size());
		const int statLeft = int(pathSearchView.size()) - statRequests;
		const spring_time statStart = spring_gettime();
		const auto pathSearchFn = [this, &pathSearchView](int idx){
			KT1::StepCosts::Request timing(SupComThreading::pathLane);
			entt::entity searchEntity = planned[idx];

			PathSearch& pathSearch = pathSearchView.get<PathSearch>( searchEntity );
			PathExtension* pathExtend = registry.try_get<PathExtension>( searchEntity );

			MultiPath newPath = (pathExtend == nullptr) ?
					IssuePathRequest
						( pathSearch.caller
						, pathSearch.moveDef
						, pathSearch.startPos
						, pathSearch.goalPos
						, pathSearch.goalRadius
						, true)
					: ExpandCurrentPath
						( pathSearch.caller
						, pathSearch.pathId
						, 0
						, pathSearch.startPos
						, pathSearch.goalRadius
						, pathExtend->pathResToExtend == ExtendPathResType::EXTEND_MED_RES);

			UpdateMultiPathMT(pathSearch.pathId, newPath);

			// LOG("%s: ent = %x, pathId = %d, result = %d, steps = %d", __func__
			// 		, entt::to_integral(entities[idx]), pathSearch.pathId, newPath.searchResult
			// 		, (int)newPath.maxResPath.path.size());
		};
		{
			// supcom (SupComPathBatch.h): a serial batch shares its coarse searches
			std::optional<SupComPathBatch::Scope> batchScope;
			if (SupComThreading::PathRequestsSerial() && planned.size() > 1)
				batchScope.emplace();
			KT1::StepCosts::Mark(KT1::StepCosts::PathPrep);
			SupComThreading::ForPathRequests(int(planned.size()), pathSearchFn);
			KT1::StepCosts::Mark(KT1::StepCosts::PathBatch); // supcom: SupComThreading.h, PathRequestsSerial
			if (batchScope && batchScope->active && planned.size() >= 64) {
				unsigned int h, m, r;
				SupComPathBatch::Counts(h, m, r);
				LOG("[PathBatch] frame %d: %d requests, coarse searches shared %u, searched %u", gs->frameNum, int(planned.size()), h, m);
			}
		}

		// Clear out the planned search entities (the ones over the cap stay queued).
		for ( entt::entity entity : planned ) {
			callerIndex.Remove(registry.get<PathSearch>(entity).caller, entity);
			registry.destroy(entity);
		}
		SupComPathStats::Record(gs->frameNum, statRequests, (spring_gettime() - statStart).toMilliSecsf(), statLeft);
	}
}

// used to deposit heat on the heat-map as a unit moves along its path
void CPathManager::UpdatePath(const CSolidObject* owner, unsigned int pathID)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(IsFinalized());

	//pathFlowMap->AddFlow(owner);
	pathHeatMap->AddHeat(owner, this, pathID);
}


void CPathManager::SavePathCacheForPathId(int pathIdToSave)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const MultiPath* path = GetMultiPathConst(pathIdToSave);
	if (path == nullptr || path->moveDef == nullptr) return;
	const MultiPath& mpath = *path;

	if (!mpath.lowResPath.path.empty()) {
		pathingStates[PATH_LOW_RES].PromotePathForCurrentFrame
				( &mpath.lowResPath
				, mpath.searchResult
				, mpath.peDef.wsStartPos
				, mpath.peDef.wsGoalPos
				, mpath.peDef.sqGoalRadius
				, mpath.moveDef->pathType
				, mpath.peDef.synced
				);
	}
	if (!mpath.medResPath.path.empty())
	{
		pathingStates[PATH_MED_RES].PromotePathForCurrentFrame
				( &mpath.medResPath
				, mpath.searchResult
				, mpath.peDef.wsStartPos
				, mpath.peDef.wsGoalPos
				, mpath.peDef.sqGoalRadius
				, mpath.moveDef->pathType
				, mpath.peDef.synced
				);
	}
	// if (mpath.medResPath.path.empty() && mpath.lowResPath.path.empty())
	// 	LOG("Path resolved to max level ONLY");
}

// get the waypoints in world-coordinates
void CPathManager::GetDetailedPath(unsigned pathID, std::vector<float3>& points) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const MultiPath* multiPath = GetMultiPathConst(pathID);

	if (multiPath == nullptr) {
		points.clear();
		return;
	}

	const IPath::Path& path = multiPath->maxResPath;
	const IPath::path_list_type& maxResPoints = path.path;

	points.clear();
	points.reserve(maxResPoints.size());

	for (auto pvi = maxResPoints.rbegin(); pvi != maxResPoints.rend(); ++pvi) {
		points.push_back(*pvi);
	}
}

void CPathManager::GetDetailedPathSquares(unsigned pathID, std::vector<int2>& squares) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const MultiPath* multiPath = GetMultiPathConst(pathID);

	if (multiPath == nullptr) {
		squares.clear();
		return;
	}

	const IPath::Path& path = multiPath->maxResPath;
	const IPath::square_list_type& maxResSquares = path.squares;

	squares.clear();
	squares.reserve(maxResSquares.size());

	for (auto pvi = maxResSquares.rbegin(); pvi != maxResSquares.rend(); ++pvi) {
		squares.push_back(*pvi);
	}
}



void CPathManager::GetPathWayPoints(
	unsigned int pathID,
	std::vector<float3>& points,
	std::vector<int>& starts
) const {
	RECOIL_DETAILED_TRACY_ZONE;
	points.clear();
	starts.clear();

	const MultiPath* multiPath = GetMultiPathConst(pathID);

	if (multiPath == nullptr)
		return;

	const IPath::path_list_type& maxResPoints = multiPath->maxResPath.path;
	const IPath::path_list_type& medResPoints = multiPath->medResPath.path;
	const IPath::path_list_type& lowResPoints = multiPath->lowResPath.path;

	points.reserve(maxResPoints.size() + medResPoints.size() + lowResPoints.size());
	starts.reserve(3);
	starts.push_back(points.size());

	for (IPath::path_list_type::const_reverse_iterator pvi = maxResPoints.rbegin(); pvi != maxResPoints.rend(); ++pvi) {
		points.push_back(*pvi);
	}

	starts.push_back(points.size());

	for (IPath::path_list_type::const_reverse_iterator pvi = medResPoints.rbegin(); pvi != medResPoints.rend(); ++pvi) {
		points.push_back(*pvi);
	}

	starts.push_back(points.size());

	for (IPath::path_list_type::const_reverse_iterator pvi = lowResPoints.rbegin(); pvi != lowResPoints.rend(); ++pvi) {
		points.push_back(*pvi);
	}
}



bool CPathManager::SetNodeExtraCost(unsigned int x, unsigned int z, float cost, bool synced) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!IsFinalized())
		return false;

	if (x >= mapDims.mapx) { return false; }
	if (z >= mapDims.mapy) { return false; }

	for (int i = 0; i<pathFinderGroups; ++i){
		auto maxResPF = &maxResPFs[i];
		PathNodeStateBuffer& maxResBuf = maxResPF->GetNodeStateBuffer();
		maxResBuf.SetNodeExtraCost(x, z, cost, synced);
	}

	auto medResPE = &pathingStates[PATH_MED_RES];
	auto lowResPE = &pathingStates[PATH_LOW_RES];

	PathNodeStateBuffer& medResBuf = medResPE->GetNodeStateBuffer();
	PathNodeStateBuffer& lowResBuf = lowResPE->GetNodeStateBuffer();
	
	medResBuf.SetNodeExtraCost(x, z, cost, synced);
	lowResBuf.SetNodeExtraCost(x, z, cost, synced);
	return true;
}

bool CPathManager::SetNodeExtraCosts(const float* costs, unsigned int sizex, unsigned int sizez, bool synced) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!IsFinalized())
		return false;

	if (sizex < 1 || sizex > mapDims.mapx) { return false; }
	if (sizez < 1 || sizez > mapDims.mapy) { return false; }

	for (int i = 0; i<pathFinderGroups; ++i){
		auto maxResPF = &maxResPFs[i];
		PathNodeStateBuffer& maxResBuf = maxResPF->GetNodeStateBuffer();
		maxResBuf.SetNodeExtraCosts(costs, sizex, sizez, synced);
	}

	auto medResPE = &pathingStates[PATH_MED_RES];
	auto lowResPE = &pathingStates[PATH_LOW_RES];

	PathNodeStateBuffer& medResBuf = medResPE->GetNodeStateBuffer();
	PathNodeStateBuffer& lowResBuf = lowResPE->GetNodeStateBuffer();

	// make all buffers share the same cost-overlay
	medResBuf.SetNodeExtraCosts(costs, sizex, sizez, synced);
	lowResBuf.SetNodeExtraCosts(costs, sizex, sizez, synced);
	return true;
}

float CPathManager::GetNodeExtraCost(unsigned int x, unsigned int z, bool synced) const {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!IsFinalized())
		return 0.0f;

	if (x >= mapDims.mapx) { return 0.0f; }
	if (z >= mapDims.mapy) { return 0.0f; }

	auto maxResPF = &maxResPFs[ThreadPool::GetThreadNum()];

	const PathNodeStateBuffer& maxResBuf = maxResPF->GetNodeStateBuffer();
	const float cost = maxResBuf.GetNodeExtraCost(x, z, synced);
	return cost;
}

const float* CPathManager::GetNodeExtraCosts(bool synced) const {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!IsFinalized())
		return nullptr;

	auto maxResPF = &maxResPFs[ThreadPool::GetThreadNum()];

	const PathNodeStateBuffer& buf = maxResPF->GetNodeStateBuffer();
	const float* costs = buf.GetNodeExtraCosts(synced);
	return costs;
}

int2 CPathManager::GetNumQueuedUpdates() const {
	RECOIL_DETAILED_TRACY_ZONE;
	int2 data;

	if (IsFinalized()) {
		auto medResPE = &pathingStates[PATH_MED_RES];
		auto lowResPE = &pathingStates[PATH_LOW_RES];

		data.x = medResPE->updatedBlocks.size();
		data.y = lowResPE->updatedBlocks.size();
	}

	return data;
}

}