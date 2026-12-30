/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost (kt1crowdfast 8): the give-way look with the step's own copy of the quad lists (Core/Move/CrossField.h) gives
// each unit the cap and the unit to give way to that the plain query gives, in crowds that march, cross, meet and mix, while
// scripts stop, start, turn and move units between two updates, a skidding unit pushes others, and an arriving builder sends units
// off its site. The functions are the engine's own, cut from its files at build time, those that start, stop, move and push a unit
// among them; the units, the quad field and the priority facts around them are small ones. Not covered: the engine's other writers
// (each calls CrowdTouch or counts crowdOutside; kt1crowdfast 15 in the game logs a difference).

#include "CrowdShim.h"

#include <atomic>
#include <optional>
#include <thread>
#include <typeinfo>

#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/CrossField.h"
#include "Game/KT1/Core/Move/Priority.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Move/SteerCaps.h"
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
struct ThreadPool { static int GetThreadNum() { return threadNum; } };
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
bool BrakeBehindOn() { return true; }
bool shovedDrives = true;
bool ShovedDrivesOn() { return shovedDrives; }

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
	float3 pos, midPos, aimPos, speed, frontdir;
	float radius = 8.0f, mass = 100.0f;
	const MoveDef* moveDef = nullptr;
	const UnitDef* unitDef = &::unitDef;
	void Move(const float3& v, bool relative);
	void Kt1Mirror() {}
	void Kt1Placed() const {}   // no shots here
	void CondUpdatePrevTransform() {}
	bool HasCollidableStateBit(int) const { return true; }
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
struct UnitHandler { int MaxUnits() const { return 4096; } const CUnit* GetUnit(int) const { return nullptr; } } unitHandler;
// bug 32's return pad: these crowds hold no factory and no builder that left one
bool RearPadRoomOn() { return false; }
bool ValidReturnPad(const CUnit*, const CUnit*) { return false; }
void SetReturnPad(CUnit*, int) {}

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
	KT1::Core::Move::HeadOn HeadOnPartOf(const KT1::Core::Move::PriorityFacts& own, const CUnit* u, const CSupComGroundMoveType* mt) const;
	bool Arriving() const { return goalPos.SqDistance2D(owner->pos) < Square(HalfSize() * 8.0f); }
	bool HeadOnRoom(const CSupComGroundMoveType* mt, const float3&, const float3&) const { return mt->owner->id % 7 != 0; }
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
enum Event { SCRIPT, SKID, ORDERS };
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
			CHECK(one.looseUnits > 100);
			CHECK(one.pushed > one.looks / 4);
			CHECK(one.caps > 300);
			for (const int threads: {2, 4, all}) {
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
