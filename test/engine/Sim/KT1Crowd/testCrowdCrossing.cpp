/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost (kt1crowdfast 8): the give-way look with the step's own copy of the quad lists (Core/Move/CrossField.h) gives
// each unit the cap and the unit to give way to that the plain query gives, in crowds that march, cross, meet and mix, while
// scripts stop, start, turn and move units between two updates, a skidding unit pushes others, and an arriving builder sends units
// off its site. The functions are the engine's own, cut from its files at build time, those that start, stop, move and push a unit
// among them; the units, the quad field and the priority facts around them are small ones. Not covered: the engine's other writers
// (each calls CrowdTouch or counts crowdOutside; kt1crowdfast 15 in the game logs a difference).

#include "CrowdShim.h"

#include <atomic>
#include <numeric>
#include <optional>
#include <thread>
#include <typeinfo>

#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/CrossField.h"
#include "Game/KT1/Core/Move/HashOnce.h"
#include "Game/KT1/Core/Move/Priority.h"
#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Move/SteerCaps.h"
#include "Game/KT1/Core/Move/StepAhead.h"
#include "Game/KT1/Core/Move/StockRate.h"
#include "Game/KT1/Core/Move/StructureRoom.h"
#include "Game/KT1/Core/Move/TrafficChecks.h"

#include <catch_amalgamated.hpp>

namespace KT1::StepCosts {
	enum { CrossQuery };
	static bool Sample(int, int) { return false; }
	struct Slice { Slice(int, bool) {} };
}

namespace {

constexpr int GAME_SPEED = 30;
namespace PerStep = KT1::Core::PerStep;
namespace StockRate = KT1::Core::Move::StockRate;

constexpr int MOST_THREADS = 64;
thread_local int threadNum = 0;
struct ThreadPool { static constexpr int MAX_THREADS = MOST_THREADS; static int GetThreadNum() { return threadNum; } };
// run(i) for 0..n-1 on so many threads, a few at a time in no fixed order, as the engine's pool does
template<class Body> void OnThreads(int threads, int n, const Body& run) {
	std::atomic<int> next{0};
	const auto work = [&](int num) {
		threadNum = num;
		for (int from = next.fetch_add(7); from < n; from = next.fetch_add(7)) {
			for (int i = from; i < std::min(n, from + 7); ++i)
				run(i);
			if (threads > 1)
				std::this_thread::yield();
		}
		threadNum = 0;
	};
	std::vector<std::thread> pool;
	for (int t = 1; t < threads; ++t)
		pool.emplace_back(work, t);
	work(0);
	for (std::thread& t: pool)
		t.join();
}

struct GlobalSynced {
	int frameNum = 0;
	int tempNum[MOST_THREADS] = {};
	int GetMtTempNum(int thread) { return ++tempNum[thread]; }
};
GlobalSynced globalSynced;
GlobalSynced* gs = &globalSynced;

int crowdFast = 0;
int CrowdFast() { return crowdFast; }
bool CrossYieldOn() { return true; }
bool RestAimOn() { return false; }   // off by default
bool LaneAimOn() { return false; }   // off by default
bool HeadOnLookOn() { return true; }
std::array<int, 8> aheadTold{};   // the engine's tally
bool BrakeBehindOn() { return true; }
bool shovedDrives = true;
bool ShovedDrivesOn() { return shovedDrives; }
bool crossFirst = true;   // on by default
bool CrossFirstOn() { return crossFirst; }

constexpr int CMD_MOVE = 10, CMD_GUARD = 25;
struct Command { int id; int GetID() const { return id; } int GetNumParams() const { return 3; } };
struct CommandAI { std::vector<Command> commandQue; };

struct CUnit;
const float3 ZeroVector;
constexpr float COLLISION_DAMAGE_MULT = 0.02f, MAX_UNIT_SPEED = 1000.0f;
#define ASSERT_SANE_OWNER_SPEED(v)
struct DamageArray { explicit DamageArray(float) {} };
struct ModInfo { bool allowUnitCollisionDamage = false; } modInfo;   // damage counts for itself (CUnit::DoDamage)
struct MoveDef {};
struct UnitDef { float minCollisionSpeed = 1.0f; bool IsImmobileUnit() const { return false; } bool IsMobileBuilderUnit() const { return false; } } unitDef;
struct CSolidObject {
	static constexpr int CSTATE_BIT_SOLIDOBJECTS = 1, DAMAGE_COLLISION_OBJECT = 1;
	int id = 0;
	float3 pos, speed;   // the order of the engine's: a unit's own step writes these two spans
	float3 frontdir, rightdir, updir, midPos, aimPos;
	int creationFrame = -1;
	static void Unhashed(float3& to, const float3& v) { to = v; }
	float radius = 8.0f, mass = 100.0f;
	const MoveDef* moveDef = nullptr;
	const UnitDef* unitDef = &::unitDef;
	void Move(const float3& v, bool relative);
	void Kt1Mirror() { mirror = pos; }
	float3 mirror;
	void Kt1Placed() const {}   // no shots here
	void CondUpdatePrevTransform() {}
	bool HasCollidableStateBit(int) const { return true; }
	bool wreck = false;
	int GetBlockingMapID() const { return wreck ? id + 4096 : id; }   // as the engine's
	void SetVelocity(const float3& v) { speed = v; }
	void SetSpeed(const float3&) {}
	void SetVelocityAndSpeed(const float3& v) { speed = v; }
	void DoDamage(const DamageArray&, const float3&, CSolidObject*, int, int) {}
};
struct CFeature: CSolidObject {};
struct CMoveMath { static bool IgnoresStructure(const MoveDef&, const CSolidObject*) { return false; } };
struct AMoveType {
	virtual ~AMoveType() = default;
	enum ProgressState { Done, Active, Failed };
	CUnit* owner = nullptr;
	ProgressState progressState = Active;
	float maxSpeed = 1.0f, accRate = 0.1f, decRate = 0.1f;
	float3 goalPos;
	float GetMaxSpeed() const { return maxSpeed; }
};

struct CUnit: CSolidObject {
	int team = 0;
	int mtTempNum[MOST_THREADS] = {};
	int exitFactoryId = -1, xsize = 2, zsize = 2;   // no unit here comes from a factory
	bool requestRemoveUnloadTransportId = false;
	bool IsSkidding() const { return false; }
	bool IsFalling() const { return false; }
	bool isDead = false, carried = false, flying = false, blocking = true, underWater = false;
	AMoveType* moveType = nullptr;
	CommandAI* commandAI = nullptr;
	const CUnit* GetTransporter() const { return carried ? this : nullptr; }
	bool IsFlying() const { return flying; }
	bool IsBlocking() const { return blocking; }
	bool IsUnderWater() const { return underWater; }
};

struct QuadFieldQuery {
	std::vector<CUnit*> own;
	std::vector<int> ownQuads;
	std::vector<CUnit*>* units = &own;
	std::vector<int>* quads = &ownQuads;
	std::vector<CFeature*> ownFeatures;
	std::vector<CFeature*>* features = &ownFeatures;
	int threadOwner = 0;
};

// lists as the engine's: a unit stands in every quad it touches, a new one goes last, the last takes a leaver's place
struct QuadField {
	static constexpr int SIDE = 32, SIZE = 128;
	struct Quad { std::vector<CUnit*> units; };
	std::vector<Quad> baseQuads = std::vector<Quad>(SIDE * SIDE);
	std::vector<std::vector<int>> of;
	long listed = 0;

	int GetNumQuadsX() const { return SIDE; }
	int GetNumQuadsZ() const { return SIDE; }
	const Quad& GetQuad(int i) const { return baseQuads[i]; }
	void GetQuads(QuadFieldQuery& q, const float3& p, float r) {
		const auto cell = [](float f) { return std::clamp(int(f / SIZE), 0, SIDE - 1); };
		q.quads->clear();
		for (int z = cell(p.z - r); z <= cell(p.z + r); ++z) {
			for (int x = cell(p.x - r); x <= cell(p.x + r); ++x) {
				const float far = r + SIZE * 0.72f;
				if (p.SqDistance2D({(x + 0.5f) * SIZE, 0.0f, (z + 0.5f) * SIZE}) < far * far)
					q.quads->push_back(z * SIDE + x);
			}
		}
	}
	void GetUnitsExact(QuadFieldQuery& q, const float3& p, float r, bool) {
		GetQuads(q, p, r);
		q.units->clear();
		const int seen = gs->GetMtTempNum(0);
		for (const int i: *q.quads) {
			for (CUnit* u: baseQuads[i].units) {
				if (u->mtTempNum[0] == seen)
					continue;
				u->mtTempNum[0] = seen;
				if (!(p.SqDistance2D(u->pos) >= Square(r + u->radius)))
					q.units->push_back(u);
			}
		}
		listed += q.units->size();
	}
	void GetUnitsExact(QuadFieldQuery& q, const float3& p, float r) { const long before = listed; GetUnitsExact(q, p, r, true); listed = before; }
	void GetFeaturesExact(QuadFieldQuery&, const float3&, float) {}
	void GetUnitsExactMirrored(QuadFieldQuery& q, const float3& p, float r) { GetUnitsExact(q, p, r, false); }
	void MovedUnit(CUnit* u) {
		QuadFieldQuery q;
		GetQuads(q, u->pos, u->radius);
		std::vector<int>& old = of[u->id];
		if (*q.quads == old)
			return;
		KT1::Core::Move::crowdOutside++;
		for (const int i: old) {
			std::vector<CUnit*>& v = baseQuads[i].units;
			*std::find(v.begin(), v.end(), u) = v.back();
			v.pop_back();
		}
		for (const int i: *q.quads)
			baseQuads[i].units.push_back(u);
		old = *q.quads;
	}
};
QuadField quadField;
struct UnitHandler { unsigned MaxUnits() const { return 4096; } const CUnit* GetUnit(int) const { return nullptr; } } unitHandler;
// bug 32's return pad: these crowds hold no factory and no builder that left one
bool RearPadRoomOn() { return false; }
bool ValidReturnPad(const CUnit*, const CUnit*) { return false; }
void SetReturnPad(CUnit*, int) {}
int ReturnPad(const CUnit*) { return -1; }
bool YieldLog() { return false; }
namespace SupComExactVerify { bool On() { return false; } }
std::vector<int> waterLineMemos;
bool stepLoop = false, facesWanted = false, looksHold = false, stepsMade = false;
bool standsFast = false;
bool PathBounded() { return false; }
uint32_t stepOutside = 0;
int logged = 0;   // the engine's own compare found a difference
#undef LOG_L
#define LOG_L(...) (++logged)

constexpr float CROSS_MAX_COS = 0.71f, CROSS_MARGIN = 2.0f, CROSS_LOOK = 16.0f, CROSS_CREEP = 0.1f, HEAD_ON_KEEP = 0.25f;

class CGroundMoveType: public AMoveType {
public:
	bool useRawMovement = false, rawFromFactory = false;
	float3 earlyCurrWayPoint;
	void CheckCollisionSkid();
	void StartMovingRaw(const float3 goal, float) { goalPos = goal; progressState = Active; }
	void StartMoving(float3 goal, float) { goalPos = goal; progressState = Active; }
	void StopMoving(bool, bool, bool) { goalPos = owner->pos; progressState = Done; }
};

class CSupComGroundMoveType: public CGroundMoveType {
public:
	static void BeginCrossStep(bool on);
	static void BeginCrossUnit(const CUnit* u);
	void StartMovingRaw(const float3 moveGoalPos, float moveGoalRadius);
	void StartMoving(float3 moveGoalPos, float moveGoalRadius);
	void StopMoving(bool callScript = false, bool hardStop = false, bool cancelRaw = false);
	void StartFollowing(const float3& goal, float radius) { StartMovingRaw(goal, radius); }
	void ExactGoalRadius() {}
	void ResetForNewOrder() {}
	void ClassifyCoveredGoal(const float3&, std::vector<float3>* = nullptr) {}
	static void CrossUnitDone(const CUnit* u);
	static bool OtherPart(const CUnit&, const CUnit&) { return false; }   // every unit here is on the surface
	static KT1::Core::Move::CrossMover CrossMoverOf(const CUnit* u);
	static bool CrossFieldReady();
	static bool BuildCrossField();
	static bool BeginLooksAhead();
	void LookAhead() const;
	bool CrossingAhead(const KT1::Core::Move::CrossLook& look, int thread) const;
	float CrossReach() const;
	KT1::Core::Move::CrossLook CrossLookOf(const float3& dir, float reach) const;
	void CrossingUnits(const float3& dir, float reach) const;
	float BehindLook() const;
	void GiveWayAmong(const std::vector<CUnit*>& units, const float3& dir, int held);
	void UpdateCrossing();
	static KT1::Core::Move::CrossMover CrossMoverBy(const CUnit* u, bool& line);
	struct LiveFaces;
	struct FacesAhead;
	struct FaceReader;
	template<class Faces> KT1::Core::Move::CrossChoice GiveWay(const std::vector<CUnit*>& units, const float3& dir, int held, const Faces& faces) const;
	void NoteStanding() const;
	void NoteStepped() const;
	bool FaceHolds() const;
	bool LookedAhead(KT1::Core::Move::CrossChoice& choice) const;
	static void LookTurnOver(const CUnit* u);
	static bool BeginFacesAhead(const std::vector<int>& turns);
	static bool BeginLooksRoundAhead();
	void LookRoundAhead() const;
	static KT1::Core::Move::HeadOn HeadOnPartBy(const KT1::Core::Move::PriorityFacts& own, const KT1::Core::Move::PriorityFacts& other, bool sameTeam, bool arrives);
	KT1::Core::Move::HeadOn HeadOnPartOf(const KT1::Core::Move::PriorityFacts& own, const CUnit* u, const CSupComGroundMoveType* mt) const;
	enum StepBits { STEP_MOVED = 1, STEP_GOES_ON = 2, STEP_NO_GAP = 4 };
	std::array<KT1::Core::Move::StepSpan, 4> StepSpans();
	static bool BeginStepsAhead(int units);
	static void StandsFast();
	void WorkOutStep();
	bool StepWorkedOut(int& step);
	int TakeStep();
	bool NoGapOnWay() const { return (int(owner->pos.x * 16.0f) & 3) != 0; }   // of the place its step takes it to
	bool WaypointsSynced() const { return owner->id % 151 != 0; }
	float3 resultantForces, recoil;
	bool submarine = false;
	float3 flatFrontDir;
	bool ArrivingFrom(const float3& pos) const { return goalPos.SqDistance2D(pos) < Square(HalfSize() * 8.0f); }
	bool Arriving() const { return goalPos.SqDistance2D(owner->pos) < Square(HalfSize() * 8.0f); }
	// as the engine's, of both places
	bool HeadOnRoom(const CSupComGroundMoveType*, const float3&, const float3& opos, const float3& theirs) const { return (int(opos.x * 8.0f) + int(theirs.x * 8.0f)) % 7 != 0; }
	bool HeadOnRoom(const CSupComGroundMoveType* mt, const float3& udir, const float3& opos) const { return HeadOnRoom(mt, udir, opos, mt->owner->pos); }
	float HalfSize() const { return 0.5f * std::max(footprintX, footprintZ); }
	KT1::Core::Move::PriorityFacts PriorityFactsOf(const CUnit* u, const CSupComGroundMoveType* mt) const {
		KT1::Core::Move::PriorityFacts f;
		f.id = u->id;
		f.moving = mt->progressState == Active && u->speed.SqLength2D() >= 0.01f;
		f.x = u->pos.x;
		f.z = u->pos.z;
		f.dirX = u->frontdir.x;
		f.dirZ = u->frontdir.z;
		f.footprint = int(std::ceil(HalfSize() * 2.0f / SQUARE_SIZE));
		f.role = static_cast<KT1::Core::Move::Role>(mt->role);
		f.formation = mt->group;
		f.lead = mt->group;
		f.order = u->id;
		return f;
	}

	float footprintX = 8.0f, footprintZ = 12.0f, scSpeed = 0.0f, crossCap = -1.0f;
	int crossYieldTo = -1, headOnTo = -1, role = 0, group = 0, priorityGroup = 0;
	bool scYielding = false;
	float3 scPushBack;
	// what the engine's order starts and stops write
	enum { COVERED_NONE, COVERED_CROSS, PHASE_REST };
	static constexpr float COVER_CROSS_RADIUS = 8.0f;
	int coveredGoal = COVERED_NONE, yieldMover = -1, wpDipUntil = 0, wpDipFrames = 0, scPhase = 0;
	bool wpFromCoast = false, wpCoast = false, wpAdvance = false, wpThrough = false, coverCrossOk = false, coverHolding = false, coverStopped = false, coverTaken = false;
	bool followOn = false, followFinal = false, followOwn = false, yieldInternal = false, yieldReturning = false, scStopNow = false;
	float wpDip = 0.0f, dipCap = 0.0f;
	float3 coverCross, coverFor;
	std::vector<float3> coverRoute;
	int coverRouteAt = 0;
};
bool CornerLog() { return false; }

}
namespace KT1::FormationMoves { static bool FollowsLeader(const CUnit*, const float3&) { return false; } }
namespace SupComFactoryPad { static void LetOut(CUnit*) {} }   // no factories here
namespace {

#include "CrowdMove.inc"
#include "CrowdSkid.inc"
#include "CrowdCrossing.inc"

enum Crowd { COLUMN, CROSSING, HEAD_ON, MIXED };
enum Fault { NONE, UNIT_NOT_NOTED, SCRIPT_NOT_COUNTED };
// what happens inside a unit's own update, by the engine's functions: a script (any of its writes, counted as the engine counts the
// script's run), a skid into other units, an arrival whose orders send units off a site or stop them
enum Event { SCRIPT, SKID, ORDERS, NOTHING };
// when a unit drives and turns: in its own update, or as in the engine before all of them, with a push and a tilt left for its own
enum Drive { IN_UPDATE, BEFORE };

struct Tally {
	std::vector<std::tuple<int, float, int>> steps;   // each unit's crossYieldTo, crossCap and headOnTo, each step
	long yields = 0, caps = 0, fieldLooks = 0, looks = 0, listed = 0, kept = 0, touched = 0;
	std::vector<int> lists;     // every list made ahead: the unit, its length, its entries
	long aheadLooks = 0, aheadWrong = 0, looseUnits = 0, pushed = 0;
};

// seen false: the engine's writers do not count (as before they called CrowdTouch)
Tally Run(Crowd crowd, unsigned seed, int fast, Fault fault = NONE, Event event = SCRIPT, bool seen = true,
	Drive drive = IN_UPDATE, int threads = 1)
{
	constexpr int UNITS = 700, STEPS = 60;
	crowdFast = fast;
	crossLooksBefore = 0;
	quadField = QuadField();
	quadField.of.resize(UNITS + 1);
	Dice dice(seed);
	std::vector<CUnit> units(UNITS);
	std::vector<CSupComGroundMoveType> moves(UNITS);
	std::vector<AMoveType> others(UNITS);
	std::vector<CommandAI> orders(UNITS);
	Tally tally;

	for (int i = 0; i < UNITS; ++i) {
		CUnit& u = units[i];
		CSupComGroundMoveType& m = moves[i];
		u.id = i + 1;
		u.team = dice.Roll(crowd == MIXED ? 3 : 8) == 0;
		u.moveType = &m;
		u.commandAI = &orders[i];
		orders[i].commandQue = {{dice.Roll(30) == 0 ? CMD_GUARD : CMD_MOVE}};
		m.owner = others[i].owner = &u;
		if (dice.Roll(6) == 0) {
			m.footprintX = 16.0f;
			m.footprintZ = 24.0f;
		}
		u.radius = m.HalfSize() * 1.4f;
		m.maxSpeed = dice.In(1.0f, 2.4f);
		m.accRate = dice.In(0.02f, 0.2f);
		m.decRate = m.accRate * 2.0f;
		m.role = dice.Roll(4);
		m.group = m.priorityGroup = dice.Roll(4);
		u.underWater = dice.Roll(40) == 0;
		u.flying = dice.Roll(60) == 0;
		u.carried = dice.Roll(60) == 0;
		u.blocking = dice.Roll(60) != 0;
		if (dice.Roll(40) == 0)
			u.moveType = &others[i];   // another kind of mover

		const int way = crowd == COLUMN ? 0 : (crowd == CROSSING ? dice.Roll(2) : (crowd == HEAD_ON ? 2 * dice.Roll(2) : dice.Roll(4)));
		const float3 heading = std::array<float3, 4>{float3(1, 0, 0), {0, 0, 1}, {-1, 0, 0}, {0, 0, -1}}[way];
		u.pos = float3(2000.0f, 0.0f, 2000.0f) - heading * dice.In(0.0f, 420.0f) + float3(heading.z, 0.0f, heading.x) * dice.In(-210.0f, 210.0f);
		m.goalPos = u.pos + heading * 1500.0f + float3(dice.In(-300.0f, 300.0f), 0.0f, dice.In(-300.0f, 300.0f));
		u.frontdir = (m.goalPos - u.pos).SafeNormalize2D();
		quadField.MovedUnit(&u);
	}

	for (int step = 0; step < STEPS; ++step) {
		gs->frameNum = step;
		const auto drives = [&](int i) {
			CUnit& u = units[i];
			CSupComGroundMoveType& m = moves[i];
			const float want = m.crossCap >= 0.0f ? std::min(m.crossCap, m.maxSpeed) : m.maxSpeed;
			m.scSpeed = m.progressState == AMoveType::Active ? std::clamp(want, m.scSpeed - m.accRate * 2.0f, m.scSpeed + m.accRate) : 0.0f;
			const float3 turn = float3(dice.In(-0.2f, 0.2f), 0.0f, dice.In(-0.2f, 0.2f));
			u.frontdir = (u.frontdir + (m.goalPos - u.pos).SafeNormalize2D() * 0.2f + turn).SafeNormalize2D();
			u.speed = u.frontdir * (dice.Roll(15) == 0 ? -m.scSpeed : m.scSpeed);
		};
		if (drive == BEFORE) {
			for (int i = 0; i < UNITS; ++i) {
				drives(i);
				units[i].pos = units[i].pos + units[i].speed;
			}
		}
		CSupComGroundMoveType::BeginCrossStep(true);
		if (CSupComGroundMoveType::BeginLooksAhead()) {
			OnThreads(threads, UNITS, [&](int i) {
				if (units[i].moveType == &moves[i])
					moves[i].LookAhead();
			});
			for (int i = 0; i < UNITS; ++i) {
				const CrossAhead& list = crossAhead[i + 1];
				if (list.step != crossAheadStep)
					continue;
				tally.lists.push_back(i + 1);
				tally.lists.push_back(list.count);
				tally.lists.insert(tally.lists.end(), list.entries, list.entries + list.count);
			}
		}
		for (int i = 0; i < UNITS; ++i) {
			CUnit& u = units[i];
			CSupComGroundMoveType& m = moves[i];
			CSupComGroundMoveType::BeginCrossUnit(&u);
			// the unit's own update
			if (drive == IN_UPDATE) {
				drives(i);
			} else {
				// the ground's tilt turns the line a little, now and then a lot; a push is short, now and then long
				const float tilt = dice.Roll(60) == 0 ? 0.3f : 0.012f;
				u.frontdir = (u.frontdir + float3(dice.In(-tilt, tilt), 0.0f, dice.In(-tilt, tilt))).SafeNormalize2D();
				if (dice.Roll(3) == 0) {
					const float push = dice.Roll(20) == 0 ? 6.0f : 0.9f;
					u.pos = u.pos + float3(dice.In(-push, push), 0.0f, dice.In(-push, push));
					tally.pushed++;
				}
				if (dice.Roll(40) == 0)
					u.speed = ZeroVector;   // it came to a stop
			}
			// one pushed aside: no speed of its own while the push lasts
			m.scPushBack = dice.Roll(12) == 0 ? float3(dice.In(-1.0f, 1.0f), 0.0f, dice.In(-1.0f, 1.0f)) : ZeroVector;
			if (m.scPushBack.SqLength2D() > 0.0f) {
				u.speed = ZeroVector;
				u.pos = u.pos + m.scPushBack;
			}
			if (drive == IN_UPDATE)
				u.pos = u.pos + u.speed;

			const long listed = quadField.listed;
			m.UpdateCrossing();
			tally.looks++;
			if (quadField.listed == listed && crossBuilt && !crossUnits.empty()) {
				tally.fieldLooks++;
				tally.kept += crossUnits.size();
			}
			tally.listed += quadField.listed - listed;
			// what the list gives is what the copies give, unit for unit and in their order
			if ((fast & 512) != 0 && KT1::Core::Move::CrossLine(TravelDirOf(&u).x, TravelDirOf(&u).z)) {
				const float3 dir = TravelDirOf(&u);
				crossUnits.clear();
				if (u.moveType == &m && m.CrossingAhead(m.CrossLookOf(dir, m.CrossReach()), 0)) {
					const std::vector<CUnit*> ahead = crossUnits;
					crowdFast = fast & ~512;
					m.CrossingUnits(dir, m.CrossReach());
					crowdFast = fast;
					tally.aheadLooks++;
					tally.aheadWrong += ahead != crossUnits;
				}
			}
			if (event != SCRIPT) {
				if (!seen)
					KT1::Core::Move::crowdUnit = KT1::Core::Move::NO_GROUND_STEP;
				if (event == SKID && dice.Roll(40) == 0) {
					const uint32_t before = KT1::Core::Move::crowdOutside;
					m.CheckCollisionSkid();
					tally.touched += KT1::Core::Move::crowdOutside != before;
				}
				if (event == ORDERS && dice.Roll(200) == 0) {
					const uint32_t before = KT1::Core::Move::crowdOutside;
					for (int k = 0; k < 4; ++k) {
						const int j = dice.Roll(UNITS);
						if (j == i)
							continue;
						if (moves[j].progressState != AMoveType::Active)
							moves[j].StartMoving(units[j].pos + float3(dice.In(-300.0f, 300.0f), 0.0f, dice.In(-300.0f, 300.0f)), 8.0f);
						else
							moves[j].StopMoving();
					}
					tally.touched += KT1::Core::Move::crowdOutside != before;
				}
			}
			if (fault != UNIT_NOT_NOTED)
				CSupComGroundMoveType::CrossUnitDone(&u);

			// a script changes some other unit
			if (event == SCRIPT && dice.Roll(fault == SCRIPT_NOT_COUNTED ? 5 : 400) == 0) {
				const int j = dice.Roll(UNITS);
				switch (dice.Roll(4)) {
					case 0: moves[j].progressState = AMoveType::Active; break;
					case 1: moves[j].progressState = AMoveType::Done; break;
					case 2: units[j].pos = units[j].pos + float3(dice.In(-60.0f, 60.0f), 0.0f, dice.In(-60.0f, 60.0f)); break;
					case 3: units[j].frontdir = units[j].frontdir * -1.0f; units[j].speed = units[j].speed * -1.0f; break;
				}
				if (fault != SCRIPT_NOT_COUNTED)
					KT1::Core::Move::crowdOutside++;
			}
		}
		tally.looseUnits += crossField.Loose();
		CSupComGroundMoveType::BeginCrossStep(false);
		for (int i = 0; i < UNITS; ++i) {
			tally.steps.emplace_back(moves[i].crossYieldTo, moves[i].crossCap, moves[i].headOnTo);
			tally.yields += moves[i].crossYieldTo >= 0;
			tally.caps += moves[i].crossCap >= 0.0f;
			// the lists may lag the positions
			if (dice.Roll(3) != 0)
				quadField.MovedUnit(&units[i]);
		}
	}
	return tally;
}

}

// the units' own steps (kt1hashonce 8): Core/Move/StepAhead.h and the engine's own functions round it, on a step made for the test: a push out of
// a collision, the map's or a bridge's edge, the lift of a deck, the tilt, a recoil that dies away. Then each looks at the others, by the engine's
// functions, and now and then something happens to other units in the middle of the loop
namespace {

enum Scene { CROWD, COLLISIONS, BRIDGE, FACTORY_EXITS };
enum Way { IN_TURN, AHEAD, CHECKED, LOOKS, LOOKS_CHECKED };   // the last two: the looks too (16)
struct Ground {
	Scene scene = CROWD;
	unsigned seed = 0;
	std::vector<float3> centres;   // of bridges and factories
} ground;
constexpr float HALF_X = 60.0f, HALF_Z = 26.0f;   // of a deck
// one ramp up, a level bed, one ramp down: x, z, height of four corners each
const float DECK[36] = {
	-60, -26, 0, -30, -26, 9, -60, 26, 0, -30, 26, 9,
	-30, -26, 9, 30, -26, 9, -30, 26, 9, 30, 26, 9,
	30, -26, 9, 60, -26, 0, 30, 26, 9, 60, 26, 0};
float GroundAt(float x, float z) { return 3.0f * std::sin(x * 0.02f) * std::cos(z * 0.017f); }
const float3* DeckAt(const float3& p)
{
	for (const float3& c: ground.centres) {
		if (std::fabs(p.x - c.x) < HALF_X + 8.0f && std::fabs(p.z - c.z) < HALF_Z + 8.0f)
			return &c;
	}
	return nullptr;
}

int CSupComGroundMoveType::TakeStep()
{
	CUnit& u = *owner;
	Dice dice(ground.seed * 7919u + unsigned(gs->frameNum) * 104729u + unsigned(u.id));
	if (size_t(u.id) < waterLineMemos.size())
		waterLineMemos[u.id]++;   // its record outside the mover
	const float3* deck = DeckAt(u.pos);
	if (u.exitFactoryId >= 0 && deck == nullptr)
		u.exitFactoryId = -1;   // outside the spans: such a unit is left to its turn
	if (dice.Roll(90) == 0) {   // held
		u.speed = ZeroVector;
		return 0;
	}
	const float3 from = u.pos;
	if (resultantForces.SqLength() > 0.0f)
		u.Move(resultantForces, true);
	if (deck != nullptr && ground.scene == BRIDGE) {   // it does not fall off
		const float z = std::clamp(u.pos.z, deck->z - HALF_Z + footprintX * 0.5f, deck->z + HALF_Z - footprintX * 0.5f);
		if (z != u.pos.z)
			u.Move({0.0f, 0.0f, z - u.pos.z}, true);
	}
	const auto height = [&](float x, float z) {
		return GroundAt(x, z) + (deck != nullptr ? KT1::Core::Move::Lift(DECK, 36, deck->x, deck->z, x, z) : 0.0f);
	};
	u.Move({0.0f, height(u.pos.x, u.pos.z) - u.pos.y, 0.0f}, true);
	recoil = recoil * 0.8f;
	if (dice.Roll(20) == 0)
		recoil = {dice.In(-0.1f, 0.1f), 0.0f, dice.In(-0.1f, 0.1f)};
	const float across = height(u.pos.x + 4.0f, u.pos.z) - height(u.pos.x - 4.0f, u.pos.z);
	const float along = height(u.pos.x, u.pos.z + 4.0f) - height(u.pos.x, u.pos.z - 4.0f);
	u.updir = (float3(-across, 8.0f, -along) + recoil).SafeNormalize();
	u.frontdir = (u.frontdir + float3(dice.In(-0.01f, 0.01f), 0.0f, dice.In(-0.01f, 0.01f))).SafeNormalize2D();
	u.rightdir = float3(-u.frontdir.z, 0.0f, u.frontdir.x);
	KT1::Core::Move::hashOnce.Takes(u.id, &u);
	KT1::Core::Move::CrowdTouch(u.id);
	u.midPos = u.pos + u.updir * 4.0f;
	u.aimPos = u.midPos + u.frontdir;
	scPushBack = dice.Roll(12) == 0 ? resultantForces * 0.5f : ZeroVector;
	if (dice.Roll(40) == 0) {
		scSpeed = 0.0f;
		u.speed = ZeroVector;
	}
	resultantForces = ZeroVector;
	return STEP_GOES_ON | (from.SqDistance2D(u.pos) > 0.0f ? STEP_MOVED : 0);
}

struct Record {
	std::vector<uint32_t> words;   // every step: every unit's place, line and choices, and the step's checksum
	long given = 0, inTurn = 0, onDeck = 0, exits = 0, pushed = 0, different = 0, noGap = 0, looked = 0, active = 0;
	int logged = 0;
};

// quiet: a write to another unit that nobody counts, on a word its step changes (1) or only reads (2)
Record Steps(Scene scene, unsigned seed, Way way, int threads, Event event = SCRIPT, int quiet = 0)
{
	using namespace KT1::Core::Move;
	constexpr int UNITS = 700;
	const int STEPS = scene == FACTORY_EXITS ? 80 : 40;   // time to drive off the deck
	crowdFast = 8 + 128 + 512;
	crossLooksBefore = 0;
	aheadTold = {};
	matchSpeed.hashOnce = HASH_ONCE | (way == IN_TURN ? 0 : HASH_STEPS) | (way == CHECKED || way == LOOKS_CHECKED ? HASH_CHECK : 0) | (way >= LOOKS ? HASH_LOOKS : 0);
	logged = 0;
	quadField = QuadField();
	quadField.of.resize(UNITS + 1);
	ground = {scene, seed, {}};
	if (scene == BRIDGE || scene == FACTORY_EXITS) {
		for (int i = 0; i < 6; ++i)
			ground.centres.emplace_back(1850.0f + 150.0f * (i % 3), 0.0f, 1900.0f + 200.0f * (i / 3));
	}
	Dice dice(seed);
	std::vector<CUnit> units(UNITS);
	std::vector<CSupComGroundMoveType> moves(UNITS);
	std::vector<CommandAI> orders(UNITS);
	Record record;

	for (int i = 0; i < UNITS; ++i) {
		CUnit& u = units[i];
		CSupComGroundMoveType& m = moves[i];
		u.id = i + 1;
		u.team = dice.Roll(6) == 0;
		u.moveType = &m;
		u.commandAI = &orders[i];
		orders[i].commandQue = {{CMD_MOVE}};
		m.owner = &u;
		if (dice.Roll(6) == 0) {
			m.footprintX = 16.0f;
			m.footprintZ = 24.0f;
		}
		u.radius = m.HalfSize() * 1.4f;
		m.maxSpeed = dice.In(1.0f, 2.4f);
		m.accRate = dice.In(0.02f, 0.2f);
		m.decRate = m.accRate * 2.0f;
		m.role = dice.Roll(4);
		m.group = m.priorityGroup = dice.Roll(4);
		m.submarine = dice.Roll(150) == 0;
		u.carried = dice.Roll(70) == 0;
		const float close = scene == COLLISIONS ? 90.0f : 260.0f;
		if (scene == FACTORY_EXITS && i % 4 == 0) {
			const float3& c = ground.centres[dice.Roll(6)];
			u.pos = c + float3(dice.In(-66.0f, 66.0f), 0.0f, dice.In(-20.0f, 20.0f));
			u.exitFactoryId = 7;
		} else {
			u.pos = {2000.0f + dice.In(-close, close), 0.0f, 2000.0f + dice.In(-close, close)};
		}
		m.goalPos = {2000.0f + (dice.Roll(2) ? 900.0f : -900.0f), 0.0f, u.pos.z + dice.In(-60.0f, 60.0f)};
		u.frontdir = (m.goalPos - u.pos).SafeNormalize2D();
		quadField.MovedUnit(&u);
	}

	for (int step = 0; step < STEPS; ++step) {
		gs->frameNum = step;
		hashOnce.Begin(unitHandler.MaxUnits());
		for (const CUnit& u: units)
			hashOnce.Add(u.id, &u);
		for (int i = 0; i < UNITS; ++i) {
			CUnit& u = units[i];
			CSupComGroundMoveType& m = moves[i];
			const float want = m.crossCap >= 0.0f ? std::min(m.crossCap, m.maxSpeed) : m.maxSpeed;
			m.scSpeed = m.progressState == AMoveType::Active ? std::clamp(want, m.scSpeed - m.accRate * 2.0f, m.scSpeed + m.accRate) : 0.0f;
			u.frontdir = (u.frontdir + (m.goalPos - u.pos).SafeNormalize2D() * 0.2f).SafeNormalize2D();
			u.speed = u.frontdir * m.scSpeed;
			u.Move(u.speed, true);
		}
		// the collisions: each pushed out of those it stands in, all from the same places
		for (int i = 0; i < UNITS; ++i) {
			QuadFieldQuery q;
			quadField.GetUnitsExact(q, units[i].pos, moves[i].HalfSize(), false);
			for (const CUnit* o: *q.units) {
				const float3 away = (units[i].pos - o->pos) * XZVector;
				const float in = moves[i].HalfSize() + static_cast<const CSupComGroundMoveType*>(o->moveType)->HalfSize() - away.Length2D();
				if (o != &units[i] && in > 0.0f)
					moves[i].resultantForces += (away + float3(0.001f * (units[i].id - o->id), 0.0f, 0.0f)).SafeNormalize2D() * std::min(in * 0.25f, 2.0f);
			}
			record.pushed += moves[i].resultantForces.SqLength() > 0.0f;
		}

		if (CSupComGroundMoveType::BeginStepsAhead(UNITS)) {
			std::vector<int> turns(UNITS);
			std::iota(turns.begin(), turns.end(), 1);
			CSupComGroundMoveType::BeginFacesAhead(turns);
			std::vector<float3> stood(UNITS);
			for (int i = 0; i < UNITS; ++i)
				stood[i] = units[i].pos;
			OnThreads(threads, UNITS, [&](int i) { moves[i].WorkOutStep(); });
			for (int i = 0; i < UNITS; ++i)
				record.different += !stood[i].same(units[i].pos) || !stood[i].same(units[i].mirror);
		}
		CSupComGroundMoveType::BeginCrossStep(true);
		if (CSupComGroundMoveType::BeginLooksRoundAhead())
			OnThreads(threads, UNITS, [&](int i) { moves[i].LookRoundAhead(); });
		else if (CSupComGroundMoveType::BeginLooksAhead())
			OnThreads(threads, UNITS, [&](int i) { moves[i].LookAhead(); });
		for (int i = 0; i < UNITS; ++i) {
			CUnit& u = units[i];
			CSupComGroundMoveType& m = moves[i];
			CSupComGroundMoveType::BeginCrossUnit(&u);
			const bool exits = u.exitFactoryId >= 0;
			int turn = 0;
			if (m.StepWorkedOut(turn)) {
				record.given++;
			} else {
				turn = m.TakeStep();
				turn |= ((turn & CSupComGroundMoveType::STEP_GOES_ON) != 0 && m.NoGapOnWay()) ? CSupComGroundMoveType::STEP_NO_GAP : 0;
				record.inTurn++;
			}
			record.exits += exits && u.exitFactoryId < 0;
			record.onDeck += DeckAt(u.pos) != nullptr;
			record.noGap += (turn & CSupComGroundMoveType::STEP_NO_GAP) != 0;
			record.words.push_back(turn);
			if ((i * 31 + step * 7) % 401 == 0)
				m.scSpeed *= 0.5f;   // a second half that ends the turn otherwise than the step alone would
			if ((turn & CSupComGroundMoveType::STEP_GOES_ON) != 0) {
				CrossChoice choice;
				record.active += m.progressState == AMoveType::Active;
				record.looked += m.LookedAhead(choice);
				m.UpdateCrossing();
			}

			const int j = dice.Roll(UNITS);
			if (event == SKID && dice.Roll(300) == 0)
				m.CheckCollisionSkid();
			if (event == ORDERS && dice.Roll(300) == 0 && j != i) {
				if (moves[j].progressState != AMoveType::Active)
					moves[j].StartMoving(units[j].pos + float3(dice.In(-300.0f, 300.0f), 0.0f, 100.0f), 8.0f);
				else
					moves[j].StopMoving();
			}
			if (event == SCRIPT && dice.Roll(700) == 0) {
				units[j].pos = units[j].pos + float3(dice.In(-20.0f, 20.0f), 0.0f, dice.In(-20.0f, 20.0f));
				moves[j].footprintX = 24.0f - moves[j].footprintX;
				crowdOutside++;
			}
			if (quiet == 1 && dice.Roll(40) == 0)
				units[j].updir.x += 0.25f;
			if (quiet == 3 && dice.Roll(40) == 0)
				moves[j].role = (moves[j].role + 1) % 4;
			if (quiet == 2 && dice.Roll(40) == 0)
				moves[j].footprintX = 24.0f - moves[j].footprintX;
			CSupComGroundMoveType::CrossUnitDone(&u);
		}
		CSupComGroundMoveType::BeginCrossStep(false);
		uint32_t sum = 0;
		hashOnce.End([&](const void* object) {
			const CUnit& u = *static_cast<const CUnit*>(static_cast<const CSolidObject*>(object));
			for (const float3& v: {u.pos, u.midPos, u.frontdir, u.updir}) {
				for (const float f: {v.x, v.y, v.z})
					sum = (sum ^ std::bit_cast<uint32_t>(f)) * 16777619u + uint32_t(u.id);
			}
		});
		record.words.push_back(sum);
		for (int i = 0; i < UNITS; ++i) {
			const CUnit& u = units[i];
			for (const float f: {u.pos.x, u.pos.y, u.pos.z, u.frontdir.x, u.frontdir.z, u.updir.x, u.speed.x, u.speed.z, moves[i].crossCap, moves[i].scPushBack.x, moves[i].recoil.x})
				record.words.push_back(std::bit_cast<uint32_t>(f));
			record.words.push_back(moves[i].crossYieldTo);
			record.words.push_back(moves[i].headOnTo);
			if (dice.Roll(3) != 0)
				quadField.MovedUnit(&units[i]);
		}
	}
	matchSpeed.hashOnce = 0;
	record.logged = logged;
	return record;
}

}

TEST_CASE("KT1 crowd: the units' own steps worked out ahead are the steps they take in their turn, on any number of threads")
{
	int wrong = 0;   // looks not given: one before them chose otherwise than in the step before
	const int all = std::clamp(int(std::thread::hardware_concurrency()), 8, MOST_THREADS);
	for (const Scene scene: {CROWD, COLLISIONS, BRIDGE, FACTORY_EXITS}) {
		for (const Event event: {SCRIPT, SKID, ORDERS, NOTHING}) {
			const Record turn = Steps(scene, 1 + scene, IN_TURN, 1, event);
			CAPTURE(scene, event, turn.pushed, turn.onDeck, turn.exits, turn.noGap);
			CHECK(turn.given == 0);
			CHECK(turn.pushed > (scene == COLLISIONS ? 12000 : 3000));
			CHECK((scene == BRIDGE || scene == FACTORY_EXITS ? turn.onDeck > 2000 : turn.onDeck == 0));
			CHECK((scene == FACTORY_EXITS ? turn.exits > 30 : turn.exits == 0));
			for (const int threads: {1, 2, 4, 7, all}) {
				const Record ahead = Steps(scene, 1 + scene, AHEAD, threads, event);
				CAPTURE(threads, ahead.given, ahead.inTurn);
				CHECK((turn.words == ahead.words));
				CHECK(ahead.different == 0);   // until its turn each stands where it stood
				CHECK(ahead.given > ahead.inTurn / 4);
				CHECK(ahead.inTurn > (event == NOTHING ? 0 : 300));   // those left out, and those after something from outside
				CHECK(turn.noGap == ahead.noGap);
				if (threads == 4) {
					const Record checked = Steps(scene, 1 + scene, CHECKED, threads, event);
					CHECK((turn.words == checked.words));
					CHECK(checked.logged == 0);
					CHECK(checked.given == ahead.given);
				}
				// and whom each gives way to
				const Record looks = Steps(scene, 1 + scene, LOOKS, threads, event);
				CAPTURE(looks.looked, looks.active, aheadTold[3], aheadTold[4], aheadTold[5], aheadTold[6], aheadTold[7]);
				CHECK((turn.words == looks.words));
				CHECK(looks.looked > looks.active / (event == NOTHING && scene != FACTORY_EXITS ? 10 : 100));
				wrong += aheadTold[7];
				CHECK(looks.looked < looks.active);
				if (threads != 4)
					continue;
				const Record both = Steps(scene, 1 + scene, LOOKS_CHECKED, threads, event);
				CHECK((turn.words == both.words));
				CHECK(both.logged == 0);
				CHECK(both.looked >= looks.looked);   // checking starts with the first step
			}
		}
	}
	CHECK(wrong > 0);
}

TEST_CASE("KT1 crowd: a write to another unit that nobody counted: seen where its step wrote, found by the compare where it only read")
{
	// on a word the step changed: the note no longer holds, and the unit takes its step in its turn
	CHECK((Steps(CROWD, 1, IN_TURN, 1, ORDERS, 1).words == Steps(CROWD, 1, AHEAD, 4, ORDERS, 1).words));
	// on one it only read: another step than in its turn, and the compare says so
	CHECK((Steps(BRIDGE, 1, IN_TURN, 1, ORDERS, 2).words != Steps(BRIDGE, 1, AHEAD, 4, ORDERS, 2).words));
	const Record checked = Steps(BRIDGE, 1, CHECKED, 4, ORDERS, 2);
	CHECK(checked.logged > 0);
	CHECK(Steps(CROWD, 1, LOOKS_CHECKED, 4, ORDERS, 3).logged > 0);   // on what a look reads
	CHECK((checked.words == Steps(BRIDGE, 1, IN_TURN, 1, ORDERS, 2).words));
}

TEST_CASE("KT1 crowd: steps worked out in one ground step are not given in a later one that made none")
{
	using namespace KT1::Core::Move;
	crowdFast = 251;
	matchSpeed.hashOnce = HASH_ONCE | HASH_STEPS;
	ground = {};
	CUnit u;
	CSupComGroundMoveType m;
	u.id = 1;
	u.moveType = &m;
	m.owner = &u;
	const auto step = [&](int units) {
		hashOnce.Begin(unitHandler.MaxUnits());
		hashOnce.Add(u.id, &u);
		const bool made = CSupComGroundMoveType::BeginStepsAhead(units);
		if (made)
			m.WorkOutStep();
		CSupComGroundMoveType::BeginCrossStep(true);
		return made;
	};
	int turn = 0;
	REQUIRE(step(700));
	crowdOutside++;   // a script: everybody takes the step in the turn, the notes are left over
	CHECK_FALSE(m.StepWorkedOut(turn));
	CSupComGroundMoveType::BeginCrossStep(false);
	REQUIRE_FALSE(step(10));   // the army has shrunk
	CHECK_FALSE(m.StepWorkedOut(turn));
	CSupComGroundMoveType::BeginCrossStep(false);
	REQUIRE(step(700));
	CHECK(m.StepWorkedOut(turn));
	CSupComGroundMoveType::BeginCrossStep(false);
	// without the count of writes to other units (kt1crowdfast 8) none are made
	crowdFast = 251 - 8;
	CHECK_FALSE(step(700));
	CSupComGroundMoveType::BeginCrossStep(false);
	// one that others may not push away counts as a structure in their steps
	crowdFast = 251;
	REQUIRE(step(700));
	CSupComGroundMoveType::BeginCrossStep(false);
	hashOnce.Begin(unitHandler.MaxUnits());
	REQUIRE(CSupComGroundMoveType::BeginStepsAhead(700));
	m.WorkOutStep();
	CSupComGroundMoveType::StandsFast();
	CSupComGroundMoveType::BeginCrossStep(true);
	CHECK_FALSE(m.StepWorkedOut(turn));
	CSupComGroundMoveType::BeginCrossStep(false);
	matchSpeed.hashOnce = 0;
}

TEST_CASE("KT1 crowd: the give-way look on the step's copy decides as the plain one")
{
	for (const Crowd crowd: {COLUMN, CROSSING, HEAD_ON, MIXED}) {
		for (const unsigned seed: {1u, 2u, 3u}) {
			const Tally plain = Run(crowd, seed, 0);
			const Tally field = Run(crowd, seed, 8);
			CAPTURE(crowd, seed, plain.yields, plain.caps, field.fieldLooks, field.kept, plain.listed);
			CHECK(plain.steps == field.steps);
			CHECK(plain.caps > 300);
			CHECK(field.fieldLooks > field.looks / 10);
			CHECK(plain.fieldLooks == 0);
			CHECK(field.kept < plain.listed / 3);

			const Tally exact = Run(crowd, seed, 8 + 128);
			CAPTURE(exact.kept);
			CHECK(plain.steps == exact.steps);
			CHECK(exact.kept < field.kept / 2);
		}
	}
}

TEST_CASE("KT1 crowd: these crowds meet the rule that one through first does not give way, and every copy of the look has it")
{
	constexpr int AHEAD = 8 + 128 + 512;
	for (const Crowd crowd: {CROSSING, MIXED}) {
		CAPTURE(crowd);
		const Tally plain = Run(crowd, 1, 0, NONE, SCRIPT, true, BEFORE);
		const Tally ahead = Run(crowd, 1, AHEAD, NONE, SCRIPT, true, BEFORE, 4);
		crossFirst = false;
		const Tally plainOff = Run(crowd, 1, 0, NONE, SCRIPT, true, BEFORE);
		const Tally aheadOff = Run(crowd, 1, AHEAD, NONE, SCRIPT, true, BEFORE, 4);
		crossFirst = true;
		CHECK((plain.steps == ahead.steps));
		CHECK((plainOff.steps == aheadOff.steps));
		CHECK((plain.steps != plainOff.steps));
	}
}

TEST_CASE("KT1 crowd: the looks listed ahead decide as the plain one, on any number of threads")
{
	constexpr int AHEAD = 8 + 128 + 512;
	const int all = std::clamp(int(std::thread::hardware_concurrency()), 8, MOST_THREADS);
	for (const Crowd crowd: {COLUMN, CROSSING, HEAD_ON, MIXED}) {
		for (const unsigned seed: {1u, 2u}) {
			const Tally plain = Run(crowd, seed, 0, NONE, SCRIPT, true, BEFORE);
			const Tally one = Run(crowd, seed, AHEAD, NONE, SCRIPT, true, BEFORE, 1);
			CAPTURE(crowd, seed, one.looks, one.fieldLooks, one.aheadLooks, one.kept, one.looseUnits, one.pushed, one.lists.size());
			CHECK(plain.steps == one.steps);
			CHECK(one.aheadWrong == 0);
			CHECK(one.aheadLooks > one.looks / 4);
			// Units that moved or turned further in a step than the lists allow for, over the 60 steps: each later look must test them
			// itself, which this case is there to compare. More than one a step meets that. The exact number hangs on the last digits
			// of the sums: 105 to 162 in the Windows build, 96 and 97 in the Mac's. It says nothing about how many get through.
			CHECK(one.looseUnits > 60);
			CHECK(one.pushed > one.looks / 4);
			CHECK(one.caps > 300);
			for (const int threads: {2, 4, 7, all}) {
				CAPTURE(threads);
				const Tally many = Run(crowd, seed, AHEAD, NONE, SCRIPT, true, BEFORE, threads);
				CHECK((many.steps == one.steps));
				CHECK((many.lists == one.lists));
				CHECK(many.aheadWrong == 0);
				CHECK(many.aheadLooks == one.aheadLooks);
				CHECK(many.looseUnits == one.looseUnits);
				CHECK(many.kept == one.kept);
			}
		}
	}
}

TEST_CASE("KT1 crowd: the looks listed ahead hold where units drive in their own update, skid, and are given orders")
{
	constexpr int AHEAD = 8 + 128 + 512;
	for (const Crowd crowd: {CROSSING, MIXED}) {
		for (const unsigned seed: {1u, 2u}) {
			CAPTURE(crowd, seed);
			const Tally drives = Run(crowd, seed, AHEAD, NONE, SCRIPT, true, IN_UPDATE, 4);
			CHECK(Run(crowd, seed, 0).steps == drives.steps);
			CHECK(drives.aheadWrong == 0);
			for (const Event event: {SKID, ORDERS}) {
				const Tally ahead = Run(crowd, seed, AHEAD, NONE, event, true, BEFORE, 4);
				CAPTURE(event, ahead.touched, ahead.aheadLooks);
				CHECK(Run(crowd, seed, 0, NONE, event, true, BEFORE).steps == ahead.steps);
				CHECK(ahead.aheadWrong == 0);
				CHECK(ahead.aheadLooks > 0);
				CHECK(ahead.touched > 20);
			}
		}
	}
}

TEST_CASE("KT1 crowd: the one behind brakes for one that is pushed aside, not for one that stands")
{
	CUnit front, back;
	CSupComGroundMoveType frontMove, backMove;
	CommandAI orders;
	orders.commandQue = {{CMD_MOVE}};
	for (auto [u, m]: {std::pair{&front, &frontMove}, std::pair{&back, &backMove}}) {
		u->moveType = m;
		u->commandAI = &orders;
		u->frontdir = float3(1, 0, 0);
		m->owner = u;
		m->footprintX = m->footprintZ = 8.0f;
		m->maxSpeed = 0.9f;
		m->accRate = m->decRate = 0.03f;
		m->goalPos = float3(3000.0f, 0.0f, 1000.0f);
	}
	front.id = 1;   // the one behind does not outrank it
	back.id = 2;
	front.pos = float3(1012.0f, 0.0f, 1000.0f);
	back.pos = float3(1000.0f, 0.0f, 1000.0f);
	back.speed = float3(0.5f, 0, 0);
	backMove.scSpeed = 0.5f;

	const auto cap = [&](const float3& push, bool on) {
		shovedDrives = on;
		frontMove.scPushBack = push;
		backMove.crossYieldTo = -1;
		backMove.crossCap = -1.0f;
		backMove.GiveWayAmong({&front, &back}, float3(1, 0, 0), -1);
		shovedDrives = true;
		return backMove.crossCap;
	};
	CHECK(cap(ZeroVector, true) < 0.0f);
	CHECK(cap(float3(-0.3f, 0.0f, 0.4f), false) < 0.0f);
	CHECK(cap(float3(-0.3f, 0.0f, 0.4f), true) >= 0.0f);
	CHECK(cap(float3(-0.3f, 0.0f, 0.4f), true) < 0.9f);
}

TEST_CASE("KT1 crowd: a skid into other units and orders to other units are seen by the step's copy")
{
	for (const Event event: {SKID, ORDERS}) {
		bool missed = false;
		for (const Crowd crowd: {CROSSING, HEAD_ON, MIXED}) {
			for (const unsigned seed: {1u, 2u}) {
				const Tally plain = Run(crowd, seed, 0, NONE, event);
				const Tally field = Run(crowd, seed, 8, NONE, event);
				CAPTURE(event, crowd, seed, field.touched, field.fieldLooks);
				CHECK(plain.steps == field.steps);
				CHECK(plain.steps == Run(crowd, seed, 8 + 128, NONE, event).steps);
				CHECK(plain.touched == 0);
				CHECK(field.touched > 20);
				CHECK(field.fieldLooks > field.looks / 10);
				missed = missed || plain.steps != Run(crowd, seed, 8, NONE, event, false).steps;
			}
		}
		// without the count the copy is out of date, and the replay shows it
		CHECK(missed);
	}
}

TEST_CASE("KT1 crowd: the comparison sees a unit whose update was not noted, and a script that was not counted")
{
	const Tally unnoted = Run(CROSSING, 1, 8 + 128 + 512, UNIT_NOT_NOTED, SCRIPT, true, BEFORE);
	CHECK(Run(CROSSING, 1, 0, NONE, SCRIPT, true, BEFORE).steps != unnoted.steps);
	CHECK(Run(CROSSING, 1, 0).steps != Run(CROSSING, 1, 8, UNIT_NOT_NOTED).steps);
	CHECK(Run(MIXED, 1, 0, SCRIPT_NOT_COUNTED).steps != Run(MIXED, 1, 8, SCRIPT_NOT_COUNTED).steps);
}

TEST_CASE("KT1 crowd: a step worked out ahead and not given leaves no mark for the checksum")
{
	using namespace KT1::Core::Move;
	crowdFast = 251;
	ground = {};
	CUnit u;
	CSupComGroundMoveType m;
	u.id = 1;
	u.moveType = &m;
	m.owner = &u;
	// how many units the end of the step hashes, for one whose turn wrote nothing itself
	const auto hashed = [&](int choices, bool outside, bool given) {
		matchSpeed.hashOnce = choices;
		hashOnce.Begin(unitHandler.MaxUnits());
		hashOnce.Add(u.id, &u);
		REQUIRE(CSupComGroundMoveType::BeginStepsAhead(700));
		m.WorkOutStep();
		CSupComGroundMoveType::BeginCrossStep(true);
		crowdOutside += outside;
		int turn = 0;
		CHECK(m.StepWorkedOut(turn) == given);
		CSupComGroundMoveType::BeginCrossStep(false);
		int count = 0;
		hashOnce.End([&](const void*) { count++; });
		return count;
	};
	logged = 0;
	CHECK(hashed(HASH_ONCE | HASH_STEPS, true, false) == 0);   // as on a machine that works out none (SupComYieldLog)
	CHECK(hashed(HASH_ONCE | HASH_STEPS, false, true) == 1);
	CHECK(hashed(HASH_ONCE | HASH_STEPS | HASH_CHECK, false, true) == 1);
	CHECK(logged == 0);
	matchSpeed.hashOnce = 0;
}

TEST_CASE("KT1 crowd: a step worked out ahead leaves the unit's water line record as it was, and gives it with the step")
{
	using namespace KT1::Core::Move;
	crowdFast = 251;
	ground = {};
	CUnit u;
	CSupComGroundMoveType m;
	u.id = 1;
	u.moveType = &m;
	m.owner = &u;
	for (const int choices: {HASH_ONCE | HASH_STEPS, HASH_ONCE | HASH_STEPS | HASH_CHECK}) {
		for (const bool outside: {false, true}) {
			matchSpeed.hashOnce = choices;
			hashOnce.Begin(unitHandler.MaxUnits());
			hashOnce.Add(u.id, &u);
			REQUIRE(CSupComGroundMoveType::BeginStepsAhead(700));
			const int before = waterLineMemos[u.id];
			m.WorkOutStep();
			CHECK(waterLineMemos[u.id] == before);
			CSupComGroundMoveType::BeginCrossStep(true);
			crowdOutside += outside;
			int turn = 0;
			CHECK(m.StepWorkedOut(turn) == !outside);
			CHECK(waterLineMemos[u.id] == before + !outside);
			CSupComGroundMoveType::BeginCrossStep(false);
		}
	}
	matchSpeed.hashOnce = 0;
}

TEST_CASE("KT1 crowd: a wreck changed in the turn of the unit with the same number is counted, the unit itself is not")
{
	using namespace KT1::Core::Move;
	CUnit unit;
	CFeature wreck;
	unit.id = wreck.id = 7;
	wreck.wreck = true;
	crowdUnit = unit.id;
	const uint32_t before = crowdOutside;
	unit.Move({1.0f, 0.0f, 0.0f}, true);
	CHECK(crowdOutside == before);
	wreck.Move({1.0f, 0.0f, 0.0f}, true);
	CHECK(crowdOutside == before + 1);
	crowdUnit = NO_GROUND_STEP;
}
