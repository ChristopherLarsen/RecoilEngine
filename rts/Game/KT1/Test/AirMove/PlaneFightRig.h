/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the engine's own fight of a plane, word for word, with small stand-ins for what it touches. PlaneFightTest.cpp includes this once for
// each step rate, in a namespace that has STEPS: so no include guard and no includes here.
// KT1 slice: rts/Sim/MoveTypes/SupComAirMoveType.cpp | Lead LeadOf ResetCombat UpdateCombat
// The flight itself (turning, gaining speed) is NOT the engine's: Fly() below is a plain copy of today's rule, good enough to bring a plane
// round. Map units (8 elmos) and seconds on the outside, elmos and steps inside.

constexpr int GAME_SPEED = STEPS, SQUARE_SIZE = 8;
constexpr float PI = 3.14159265f;
struct MapDims { int mapx = 512, mapy = 512; } const mapDims;
struct Clock { int frameNum = 1000; };
struct Draws { std::mt19937 gen; int NextInt(int n) { return n > 0 ? static_cast<int>(gen() % static_cast<unsigned>(n)) : 0; } };
inline Clock theClock;
inline Clock* const gs = &theClock;
inline Draws gsRNG;

struct float3 {
	float x = 0, y = 0, z = 0;
	constexpr float3() = default;
	constexpr float3(float x, float y, float z): x(x), y(y), z(z) {}
	constexpr float3 operator+(const float3& o) const { return {x + o.x, y + o.y, z + o.z}; }
	constexpr float3 operator-(const float3& o) const { return {x - o.x, y - o.y, z - o.z}; }
	constexpr float3 operator*(const float3& o) const { return {x * o.x, y * o.y, z * o.z}; }
	constexpr float3 operator*(float k) const { return {x * k, y * k, z * k}; }
	constexpr float3 operator/(float k) const { return {x / k, y / k, z / k}; }
	float3& operator+=(const float3& o) { return *this = *this + o; }
	constexpr float dot(const float3& o) const { return x * o.x + y * o.y + z * o.z; }
	constexpr float SqLength() const { return dot(*this); }
	constexpr float SqLength2D() const { return x * x + z * z; }
	float Length() const { return std::sqrt(SqLength()); }
	float Length2D() const { return std::sqrt(SqLength2D()); }
};
inline constexpr float3 ZeroVector, XZVector{1, 0, 1};
namespace math { inline float cos(float a) { return std::cos(a); } inline float sin(float a) { return std::sin(a); } }
inline short GetHeadingFromVector(float x, float z) { return static_cast<short>(static_cast<int>(std::lround(std::atan2(x, z) * 32768.0f / PI))); }
inline float3 GetVectorFromHeading(short h) { return {std::sin(h * PI / 32768.0f), 0, std::cos(h * PI / 32768.0f)}; }

struct AMoveType { virtual ~AMoveType() = default; };
struct UnitDef { float wantedHeight = 0; };
struct CUnit {
	float3 pos, speed, frontdir{0, 0, 1};
	short heading = 0;
	bool flies = false;
	UnitDef def;
	const UnitDef* unitDef = &def;
	AMoveType* moveType = nullptr;
	bool IsInAir() const { return flies; }
};

struct CSupComAirMoveType: AMoveType {
#include "Game/KT1/Test/AirMove/PlaneFightStates.slice.inc"

	CUnit self;
	CUnit* owner = &self;
	const CUnit* foe = nullptr;      // the unit the attack order at the front names
	bool winged = true, fighterBomber = false, breakOffNearNew = false;
	float maxSpeed = 0, minSpeedShare = 1, turnStep = 0, cruiseHeight = 0, attackHeight = 0, bombLead = 0;
	float engageDist = 0, runRange = 0, breakOffTrigger = 0, breakOffDist = 0, breakOffMult = 1;
	float bomberSpeedShare = 1, bomberTriggerMult = 1, bomberDistMult = 1, combatHeight = -1;
	int combatState = ACS_NONE, combatUntil = -1, turnFrames = 0;
	int sustainedTurn = int(SUSTAINED_TURN_S * GAME_SPEED);
	short wantedHeading = 0;

	const CUnit* AttackTarget() const { return foe; }
	bool BomberActive() const { return foe != nullptr && KT1::Core::AirAttack::BomberOn(fighterBomber, true, foe->IsInAir(), false); }
	float EffectiveCruise() const { return cruiseHeight; }
	static float3 Lead(const CUnit* target, float seconds);
	float3 LeadOf(const CUnit* target) const;
	void ResetCombat();
	bool UpdateCombat(const float3& tpos, const CUnit* target, float& topSpeed);
};

#include "Game/KT1/Test/AirMove/PlaneFightRig.slice.inc"

using Air = CSupComAirMoveType;

// a unit's numbers as the played table has them (docs/movement/AIRCRAFT-RULES.md, held by tools/data/tests/test_aircraft_numbers.py)
struct Kind { float top, least, turn, height, attackHeight, trigger, straight, mult, run, lead; bool near, fb; };
constexpr Kind FIGHTER{22, 8, 109, 18, 18, 20, 15, 1.5f, 0, 0, true, true};          // T3-AIR-FIGHT-A. MEND-F1: near and fb become false
constexpr Kind HEAVY{17, 15, 69, 18, 18, 30, 50, 1, 64, 3, true, false};              // T3-AIR-HBOMB-Z
constexpr Kind DROPPER{15, 10, 86, 18, 18, 10, 5, 1.5f, 60, 4, true, true};           // T2-AIR-FB-A

struct Plane: Air {
	float v = 0, wish = 0;           // elmos a step: its speed, and the top speed the fight leaves it
	bool fights = false;
	explicit Plane(const Kind& k, unsigned seed = 1) {
		gsRNG.gen.seed(seed);
		constexpr float MU = SQUARE_SIZE;
		maxSpeed = k.top * MU / GAME_SPEED;
		minSpeedShare = k.least / k.top;
		turnStep = k.turn * PI / 180 / GAME_SPEED;
		cruiseHeight = k.height * MU, attackHeight = k.attackHeight * MU, bombLead = k.lead;
		engageDist = KT1::Core::AirAttack::WINGED_ENGAGE_DISTANCE * MU, runRange = k.run * MU;
		breakOffTrigger = k.trigger * MU, breakOffDist = k.straight * MU, breakOffMult = k.mult;
		breakOffNearNew = k.near, fighterBomber = k.fb;
		if (k.fb) bomberSpeedShare = 0.67f, bomberTriggerMult = KT1::Core::AirMove::BOMBER_TRIGGER_MULT, bomberDistMult = KT1::Core::AirMove::BOMBER_DISTANCE_MULT;
		self.moveType = this, self.flies = true, self.def.wantedHeight = cruiseHeight;
		v = maxSpeed;
		Put(256, 256, 0);
	}
	Plane(const Plane&) = delete;
	// map units, and degrees to the right of straight down the map
	void Put(float x, float z, float degrees) {
		self.pos = {x * SQUARE_SIZE, cruiseHeight, z * SQUARE_SIZE};
		self.heading = static_cast<short>(static_cast<int>(std::lround(degrees * 32768 / 180)));
	}
	/// one step's decision, nothing moves
	int Decide() {
		const float top = KT1::Core::AirAttack::BomberScale(maxSpeed, bomberSpeedShare, BomberActive());
		wish = std::max(top, maxSpeed * minSpeedShare);
		fights = UpdateCombat(foe->pos, foe, wish);
		++theClock.frameNum;
		return combatState;
	}
	/// the decision and today's flight: the nose at the full rate at once, a tenth of the gap gained each 0.1 s, slower at once (MEND-S1)
	int Fly() {
		const int state = Decide();
		if (!fights) wantedHeading = GetHeadingFromVector(foe->pos.x - self.pos.x, foe->pos.z - self.pos.z);
		const int most = static_cast<int>(turnStep * 32768 / PI), off = static_cast<short>(wantedHeading - self.heading);
		self.heading = static_cast<short>(self.heading + std::clamp(off, -most, most));
		v = std::min(wish, wish - (wish - v) * std::exp(std::log(0.9f) * 10 / GAME_SPEED));
		self.frontdir = GetVectorFromHeading(self.heading);
		self.speed = self.frontdir * v;
		self.pos += self.speed;
		return state;
	}
	float Away() const { return (foe->pos - self.pos).Length2D() / SQUARE_SIZE; }
	float Speed() const { return wish * GAME_SPEED / SQUARE_SIZE; }
	float WayOff(float degrees) const { return std::fabs(static_cast<short>(wantedHeading - static_cast<short>(std::lround(degrees * 32768 / 180)))) * 180.0f / 32768; }
};

/// a tank, or an aircraft where height is above 0, so far from the middle of the map and so many degrees round it
struct Foe: CUnit {
	Foe(float away, float degrees, float height = 0) {
		def.wantedHeight = height * SQUARE_SIZE, flies = height > 0;
		Move(away, degrees);
	}
	void Move(float away, float degrees) {
		const float a = degrees * PI / 180;
		pos = float3(256 + away * std::sin(a), flies ? def.wantedHeight / SQUARE_SIZE : 0, 256 + away * std::cos(a)) * static_cast<float>(SQUARE_SIZE);
	}
	/// map units a second, and which way
	void Drive(float fast, float degrees) {
		frontdir = {std::sin(degrees * PI / 180), 0, std::cos(degrees * PI / 180)};
		speed = frontdir * (fast * SQUARE_SIZE / GAME_SPEED);
	}
};

inline bool Near(float a, float b, float by) { return std::fabs(a - b) <= by; }
inline bool Turning(int s) { return s == Air::ACS_TURN || s == Air::ACS_TURN_B || s == Air::ACS_REALIGN; }

// ---- the checks. One function a case of PlaneFightTest.cpp

inline void Start(KT1::Test::Case& testCase) {
	for (const bool air : {true, false}) {
		const float from = air ? 50 : 64;                            // against the ground a heavy bomber's run starts at its bomb's own reach
		Plane p(HEAVY);
		Foe far(from + 0.5f, 0, air ? 18.0f : 0.0f), close(from - 0.5f, 0, air ? 18.0f : 0.0f);
		p.breakOffNearNew = false;
		p.foe = &far;
		KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_NONE));
		KT1_CHECK(!p.fights);
		p.foe = &close;
		KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_COMBAT));
		KT1_CHECK(p.fights);
	}
}

inline void Run(KT1::Test::Case& testCase) {
	// nose within 30 degrees: it runs at the target at top speed; further off it turns first
	for (const float off : {-29.0f, 0.0f, 29.0f}) {
		Plane p(HEAVY);
		Foe tank(55, off);
		p.foe = &tank;
		KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_COMBAT));
		KT1_CHECK(Near(p.Speed(), 17, 0.01f) && Near(p.WayOff(off), 0, 0.1f));
		KT1_CHECK_EQ(p.combatHeight, 18.0f * SQUARE_SIZE);
	}
	for (const float off : {-31.0f, 31.0f, 180.0f}) {
		Plane p(HEAVY);
		Foe tank(55, off);
		p.foe = &tank;
		KT1_CHECK(Turning(p.Decide()));
		KT1_CHECK_EQ(p.combatHeight, -1.0f);                         // only the run itself goes to the height of the attack
	}
	// it aims where a driving target will be in 3 s. MEND-B3: the real time of the fall, 2.4 to 3.2 s
	Plane bomber(HEAVY);
	Foe driver(55, 0);
	driver.Drive(4, 90);
	bomber.foe = &driver;
	bomber.Decide();
	KT1_CHECK(Near(bomber.WayOff(std::atan2(12.0f, 55.0f) * 180 / PI), 0, 0.2f));
	// against an aircraft 1 s, and at that one's height, never under 49 % of its own
	Plane fighter(FIGHTER);
	Foe crossing(45, 0, 14), low(45, 0, 4);
	crossing.Drive(10, 90), low.Drive(10, 90);
	fighter.foe = &crossing;
	fighter.Decide();
	KT1_CHECK(Near(fighter.WayOff(std::atan2(10.0f, 45.0f) * 180 / PI), 0, 0.2f));
	KT1_CHECK_EQ(fighter.combatHeight, 14.0f * SQUARE_SIZE);
	fighter.foe = &low;
	fighter.Decide();
	KT1_CHECK(Near(fighter.combatHeight, 0.49f * 18 * SQUARE_SIZE, 0.01f));
	// two kinds of weapon, a target on the ground: the run at two thirds of the top speed. MEND-F1: fighters no longer
	for (const Kind& k : {DROPPER, FIGHTER}) {
		Plane p(k);
		Foe tank(45, 0);
		p.breakOffNearNew = false;
		p.foe = &tank;
		p.Decide();
		KT1_CHECK(Near(p.Speed(), 0.67f * k.top, 0.05f));
	}
}

/// flies straight at a target until it breaks off, then until that ends: how near it was, how long and how far it flew on
struct Out { float near = 0, secs = 0, far = 0, turned = 0, speed = 0; };
inline Out BreakOff(const Kind& k, bool air, unsigned seed) {
	Plane p(k, seed);
	p.breakOffNearNew = false;
	Foe foe(48, 0, air ? k.height : 0.0f);
	p.foe = &foe;
	Out out;
	for (int i = 0; i < 20 * GAME_SPEED && p.combatState != Air::ACS_BREAK_OFF; ++i) {
		out.near = (foe.pos - p.self.pos).Length() / SQUARE_SIZE;
		p.Fly();
	}
	const float3 at = p.self.pos;
	const short nose = p.self.heading;
	int steps = 0;
	for (; p.combatState == Air::ACS_BREAK_OFF && steps < 60 * GAME_SPEED; ++steps) {
		out.speed = std::max(out.speed, p.Speed());
		out.turned = std::max(out.turned, std::fabs(static_cast<float>(static_cast<short>(p.self.heading - nose))));
		p.Fly();
	}
	out.secs = static_cast<float>(steps) / GAME_SPEED;
	out.far = (p.self.pos - at).Length2D() / SQUARE_SIZE;
	return out;
}
inline void Straight(KT1::Test::Case& testCase) {
	struct Row { Kind k; bool air; float trigger, least, most, speed; };
	// T2-AIR-FB-A against the ground: its trigger twice, its way eight times, at two thirds of its speed
	for (const Row& r : {Row{FIGHTER, true, 20, 15, 22.5f, 22}, Row{HEAVY, false, 30, 50, 50, 17}, Row{DROPPER, false, 20, 40, 60, 10.05f}}) {
		float least = 1e9f, most = 0;
		const float step = r.speed / GAME_SPEED;
		for (unsigned seed = 1; seed <= 60; ++seed) {
			const Out o = BreakOff(r.k, r.air, seed);
			KT1_CHECK(o.near < r.trigger && o.near > r.trigger - 1.1f * step);
			KT1_CHECK_EQ(o.turned, 0.0f);                              // along its nose, also while its gun bears
			KT1_CHECK(Near(o.speed, r.speed, 0.01f));
			least = std::min(least, o.secs * r.speed), most = std::max(most, o.secs * r.speed);
		}
		// MEND-B1: a bomber that has dropped flies on for half its reload instead, and comes back only when its bomb will be ready
		KT1_CHECK(least > r.least - 3 * step && most < r.most + 3 * step);
		KT1_CHECK(most - least >= 0.6f * (r.most - r.least) - step);   // drawn by chance, not one length
	}
}

inline void Close(KT1::Test::Case& testCase) {
	// a new target nearer than it flies straight on: it flies away from it first. MEND-B2 (bombers: only if the bomb is not ready), MEND-F1 (fighters: never)
	struct Row { Kind k; float inside, outside; bool air; };
	for (const Row& r : {Row{HEAVY, 49, 51, false}, Row{FIGHTER, 14, 16, true}}) {
		for (const bool in : {true, false}) {
			Plane p(r.k);
			Foe foe(in ? r.inside : r.outside, 0, r.air ? 18.0f : 0.0f);
			p.foe = &foe;
			KT1_CHECK_EQ(p.Decide(), static_cast<int>(in ? Air::ACS_BREAK_OFF : Air::ACS_COMBAT));
		}
	}
	// a plane without that rule turns into the fight at once
	Plane p(FIGHTER);
	p.breakOffNearNew = false;
	Foe foe(8, 0, 18);
	p.foe = &foe;
	KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_COMBAT));
}

inline void Back(KT1::Test::Case& testCase) {
	// one of three turns by chance; two at the least speed, one at the top speed. MEND-B1: a bomber's own turn, 10 % slower and a fifth tighter
	int seen[8] = {};
	for (unsigned seed = 1; seed <= 300; ++seed) {
		Plane p(FIGHTER, seed);
		Foe foe(40, 180, 18);
		p.foe = &foe;
		const int s = p.Decide();
		++seen[s];
		KT1_CHECK(Near(p.Speed(), s == Air::ACS_REALIGN ? 22.0f : 8.0f, 0.01f));
		const float secs = static_cast<float>(p.combatUntil - (theClock.frameNum - 1)) / GAME_SPEED;
		KT1_CHECK(secs > 2.95f - 1.01f / GAME_SPEED && secs < 5.9f);
		// it ends early once the nose is near the target: 90 degrees for the first kind, 30 for the two others
		foe.Move(40, 80);
		KT1_CHECK_EQ(p.Decide(), s == Air::ACS_TURN ? static_cast<int>(Air::ACS_COMBAT) : s);
		foe.Move(40, 29);
		KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_COMBAT));
	}
	for (const int s : {Air::ACS_TURN, Air::ACS_TURN_B, Air::ACS_REALIGN}) KT1_CHECK(seen[s] > 70 && seen[s] < 130);
}

inline void Long(KT1::Test::Case& testCase) {
	// a target it never gets before its nose: after 9.8 s of turning it gives up and flies straight on
	Plane p(FIGHTER);
	Foe foe(40, 120, 18);
	p.foe = &foe;
	int steps = 0;
	while (Turning(p.Decide()) && steps < 30 * GAME_SPEED) ++steps;
	KT1_CHECK_EQ(p.combatState, static_cast<int>(Air::ACS_BREAK_OFF));
	KT1_CHECK(Near(static_cast<float>(steps) / GAME_SPEED, 9.8f, 2.5f / GAME_SPEED));
}

inline void Trail(KT1::Test::Case& testCase) {
	// behind an aircraft that flies the same way: a second of its own flight as gap, no faster than it can, no slower than its least
	Plane p(FIGHTER);
	Foe foe(40, 0, 18);
	foe.Drive(10, 0);
	p.foe = &foe;
	for (const float gap : {40.0f, 22.0f, 15.0f, 9.0f, 5.0f}) {     // also nearer than where a run would break off
		foe.Move(gap, 0);
		KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_NORMAL_TURN));
		KT1_CHECK(Near(p.Speed(), std::clamp(gap, 8.0f, 22.0f), 0.05f));
	}
	foe.Move(5, 170);                                              // passed
	KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_BREAK_OFF));
	// flown: it settles behind a slower one and stays there
	Plane q(FIGHTER);
	Foe ahead(30, 0, 18);
	ahead.Drive(12, 0);
	q.foe = &ahead;
	for (int i = 0; i < 12 * GAME_SPEED; ++i) ahead.pos += ahead.speed, q.Fly();
	KT1_CHECK_EQ(q.combatState, static_cast<int>(Air::ACS_NORMAL_TURN));
	KT1_CHECK(Near(q.Away(), 12, 1.5f));
}

inline void Edge(KT1::Test::Case& testCase) {
	// after an aircraft off the map: back towards the middle until it is 4.9 inside
	Plane p(FIGHTER);
	Foe foe(0, 0, 18);
	foe.pos = {-20.0f * SQUARE_SIZE, 18.0f * SQUARE_SIZE, 256.0f * SQUARE_SIZE};
	p.foe = &foe;
	p.Put(-1, 256, -90);
	KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_RETURN));
	KT1_CHECK(Near(p.WayOff(90), 0, 0.5f));
	p.Put(4, 256, 90);
	KT1_CHECK_EQ(p.Decide(), static_cast<int>(Air::ACS_RETURN));
	p.Put(5.5f, 256, 90);
	KT1_CHECK(p.Decide() != static_cast<int>(Air::ACS_RETURN));
	// a target on the ground never sends it back
	Plane q(HEAVY);
	Foe tank(0, 0);
	tank.pos = {8.0f * SQUARE_SIZE, 0, 256.0f * SQUARE_SIZE};
	q.foe = &tank;
	q.Put(-1, 256, -90);
	KT1_CHECK(q.Decide() != static_cast<int>(Air::ACS_RETURN));
}

inline void Loop(KT1::Test::Case& testCase) {
	// a minute over a standing tank: how often a heavy bomber passes over it. Its bomb takes 8 s. MEND-B1: no pass sooner than the bomb
	float passes = 0, secs = 0;
	for (unsigned seed = 1; seed <= 20; ++seed) {
		Plane p(HEAVY, seed);
		p.Put(256, 156, 0);
		Foe tank(0, 0);
		p.foe = &tank;
		bool over = false;
		int first = -1, last = -1, n = 0;
		for (int i = 0; i < 60 * GAME_SPEED; ++i) {
			p.Fly();
			if (p.Away() < 15 && !over) {
				over = true, last = i, ++n;
				if (first < 0) first = i;
			} else if (p.Away() > 20) over = false;
		}
		passes += static_cast<float>(n - 1), secs += static_cast<float>(last - first) / GAME_SPEED;
	}
	KT1_CHECK(secs / passes > 5.5f && secs / passes < 7.5f);
}
