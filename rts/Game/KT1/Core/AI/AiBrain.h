/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the computer opponent's rules (ai_kardashev.lua, AI-001 to AI-019). No engine include.
//
// The gadget's call-ins are the public functions. An order can call back into one of them (an order that ends at once makes
// its unit idle), so nothing here holds a reference to an entry of a team's tables across World::Give.
// Order of everything: the Lua's; its pairs loops over id tables are ascending ids.

#ifndef KT1_CORE_AI_BRAIN_H
#define KT1_CORE_AI_BRAIN_H

#include "Game/KT1/Core/AI/AiPicks.h"
#include "Game/KT1/Core/AI/AiTech.h"
#include "Game/KT1/Core/AI/AiState.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"

namespace KT1::Core::AI {

// AI-004 uses this radius to distinguish local resources from expansion areas.
// KT1 has no named base managers. Group active and queued factories by area.
constexpr float EXPAND = 50 * MU;   // DESIGN: map units
struct BaseAreas {
	std::vector<Point2> sites;
	bool Contains(float x, float z) const;
	void Add(float x, float z);
	bool Allows(int limit, float x, float z) const;
};

struct Counts {
	std::array<int, KINDS> n{};
	int fac = 0, eng2 = 0, land2 = 0;
	float engineerTier = 0;
	Tech::Have tech;
	bool extractorCanUpgrade = false;
	bool CanAdvance(float tier) const {
		if (tier >= 2 && extractorCanUpgrade && tech.eco2 == 0) return false;
		if (tier >= 3 && tech.units2 == 0 && tech.units3 == 0) return false;
		return true;
	}
	bool buildingFac = false, upgrading = false;
	int operator[](Kind k) const { return n[At(k)]; }
};

// DS-000066 / AI-020 v3 R6: base defences and sensors wait for the build-up: the stores' factory count finished (a
// factory still being built does not count) and, where offered, both stores standing. PARITY: the original's
// T1BaseDefenses builder waits on stored mass and economy efficiency, which the build-up holds back.
inline bool DefencesOpen(const Counts& c, float afterFac, bool storeOffered) {
	const float done = static_cast<float>(c.fac - (c.buildingFac ? 1 : 0));
	return done >= afterFac && (!storeOffered || (c[Kind::Mstor] >= 1 && c[Kind::Estor] >= 1));
}

struct Options {
	std::array<std::vector<int>, KINDS> of;                     // the highest tier's, by kind
	std::vector<int> fighter;
	std::map<Kind, std::map<int, int>> facBy;                   // factories by kind and tier
	bool Any(Kind k) const { return !of[At(k)].empty(); }
	int First(Kind k) const { return of[At(k)][0]; }
	const std::vector<int>& operator[](Kind k) const { return of[At(k)]; }
	int FacAt(Kind k, float tier) const;                        // NONE: not offered
};

class Brain {
public:
	Brain(World& w) : world(w) {}

	Config config;
	State state;

	void UseConfig();                                           // after config was filled: the values start from its own
	void AfterLoad();                                           // after state was read back: the values in use again

	// The match's own data (config.points and the rest, the Lua tables the world reads) is not in the save. The gadget's saved
	// Lua state does not know that it is gone, so the gadget asks before each call-in. `frame`: the call-in is GameFrame, when a
	// new match first has it; a running match that was loaded needs it before any call-in.
	bool NeedsMatch(bool frame) const { return !matched && (frame || state.started); }
	void MatchGiven() { matched = true; }
	void MatchGone() { matched = false; }

	// the gadget's call-ins
	void GameFrame(int f);
	std::map<int, bool> OmniAllies(int removed = NONE);
	void Adopt(int team);                                       // an army taken over in a running match
	void UnitFromFactory(int factory, int team);
	void UnitIdle(int unit, int def, int team);
	void UnitFinished(int unit, int def, int team);
	void UnitGiven(int unit, int def, int team, int oldTeam);
	void EnhancementRates(int team, int def, float& rate, float& mass, float& energy) const;
	void UnitDamaged(int unit, int def, int team, int attacker, int attackerDef, int attackerTeam);   // NONE: none
	void UnitDestroyed(int unit, int team);

	Counts Count(int team);
	const Values& Now() const { return A; }

	// asked by the core cases as well
	std::vector<int> Offers(int unit);                          // its build list less what the tier rule bars now
	Options OptionsOf(int unit);
	bool FleetFirst(const Team& t);                             // its ferries wait for its fleet
	struct Tiers { float land = 0, air = 0, naval = 0; float& Of(Kind k) { return k == Kind::FacLand ? land : k == Kind::FacAir ? air : naval; } };
	Tiers FacTiers(int team);

private:
	// AiBase.cpp: shared pieces
	float F(float seconds) const { return seconds * static_cast<float>(config.fps); }
	float Frame() { return static_cast<float>(world.Frame()); }
	float Retask(float seconds) const;                          // math.floor(seconds * FPS + 0.5)
	float Seconds() { return Frame() / static_cast<float>(config.fps); }
	bool Valid(int unit) { return world.DefOf(unit) != NONE; }
	bool Alive(int unit) { return Valid(unit) && !world.Dead(unit); }
	const Def& DefOf(int unit) { return config.DefAt(world.DefOf(unit)); }
	Kind KindOf(int unit) { return DefOf(unit).kind; }
	const std::string& NameOf(int unit) { return DefOf(unit).name; }
	Team* Find(int team);
	Values TeamValues(const Team& t) const;
	std::pair<float, float> Multipliers(int owner) const;
	void OwnerRates(int unit, const Def& d, int team, int oldTeam);
	void Use(const Team& t);
	const Template* Tpl(const Team& t) const;
	Event Make(const char* kind, int team);
	void Emit(const Event& e) { world.Emit(e); }
	bool FreePoint(float x, float z);
	bool Spot(Team& t, int def, float ax, float az, float maxR, Vec& out);
	void DropStale(Team& t);
	int Ordered(Team& t, Kind kind);                            // sites reserved for one whose frame is not begun
	BaseAreas Bases(Team& t, bool naval);
	bool Reserved(Team& t, int def, const Vec& p);
	void Reserve(Team& t, int unit, int def, const Vec& p);
	static Point2 Toward(float ax, float az, float bx, float bz, float d);
	struct Way { std::shared_ptr<const Route> r; bool pending = false; bool noApi = false; explicit operator bool() const { return r != nullptr; } };
	Way FindRoute(const std::string& move, float x0, float z0, float x1, float z1);
	static Point2 AlongRoute(const Route& r, float share);
	void Give(Team& t, int unit, int cmd, const std::vector<float>& params, const char* why);   // the Lua's Order
	void Fight(int unit, float x, float y, float z) { world.Give(unit, CMD_FIGHT, {x, y, z}, 0); }
	// AI-005 v3 R6: a main attack group moves in its attack formation after the gather, at its slowest member's pace (FRM-004 R3):
	// the formation order (Formations: one group from the units given it in one frame) carrying the game's attack-move
	void FormationAttack(const std::vector<int>& units, float x, float z);
	void SetOff(Team& t, Wave& w, const char* why);   // AI-005 v2 R3, R6: the gather is over
	bool MoveOver(const std::vector<int>& units);
	int PointCount() const { return static_cast<int>(config.points.size()); }

	// AiBuild.cpp: builders
	bool DryWay(float x, float z, float px, float pz);
	int PickPoint(Team& t, int unit, bool outward);
	void Build(Team& t, int unit, int def, const Vec& p, const std::string& why);
	void SetJob(Team& t, int unit, const std::string& what, int target);
	bool SalvageJob(Team& t, int unit);
	bool Assist(Team& t, int unit);
	float ExpandersWanted(const Team& t);
	struct Eco { bool mass = false, energy = false, capped = false; };
	Eco Economy(Team& t);
	void SetPhase(Team& t, const Counts& c, float time);
	bool UpgradeDue(const Team& t, bool naval, float time, int mex, int ships) const;
	int Helpers(const Team& t, int structure) const;
	bool Withdraw(Team& t, int unit, const Vec& p);
	void Task(Team& t, int unit);
	void Help(Team& t, int unit, int target, const char* what);
	bool TaskExpand(Team& t, int unit, const Options& o, const Counts& c);
	bool TaskFrames(Team& t, int unit, const Options& o, const Counts& c);
	bool GenNear(Team& t, int unit, const Options& o, float reach);
	bool MexFor(Team& t, int unit, const Options& o);
	bool TaskStore(Team& t, int unit, const Options& o, const Counts& c);
	bool TaskAirPad(Team& t, int unit, const Options& o, const Counts& c);
	bool TaskGiant(Team& t, int unit, const Counts& c);
	bool TaskGantry(Team& t, int unit, int def);
	bool PollsProducts(const Def& d) const { return IsFactory(d.kind) || d.giantFactory || d.mobileFactory; }
	int ProduceGiant(Team& t, int factory, const Eco& eco);
	void Park(Team& t, int unit);
	bool TaskDefences(Team& t, int unit, const Options& o, const Counts& c);
	bool TaskTech(Team& t, int unit, const Options& o, const Counts& c, Tiers& tops, float time);
	bool TaskFactory(Team& t, int unit, const Options& o, const Counts& c, Tiers& tops, float time);
	bool TaskOutpost(Team& t, int unit, int land, int naval);
	bool TaskStrike(Team& t, int unit, const Options& o, const Counts& c, float time);

	// AiProduce.cpp: factories
	void MexUpgrades(Team& t);
	bool Upgrade(Team& t, int factory, const Counts& c);
	bool SeeAir(Team& t);
	bool AirThreat(const Team& t);
	int PickAir(const std::vector<int>& list, float seq, const std::vector<int>* offered);
	int TplPick(const Template& tpl, int factory, float n);
	int Quickest(const Options& o);
	bool Visible(int unit, int ally);
	AllySeen& Scan(Team& t, float f);
	std::map<std::string, int> Seen(const Team& t);
	std::map<std::string, int> OwnRoles(int team);
	const Mix& BaseMix(Team& t);
	int PickByRole(Team& t, int factory);
	struct Threat { float land = 0, air = 0, naval = 0, surface = 0; int airCount = 0; };
	Threat ThreatNear(const Team& t);
	void Efficiency(Team& t);
	int PickByJob(Team& t, int factory, bool& known);
	int EngQueued(const Team& t, int self);
	void Produce(Team& t, int factory);
	int ProduceLand(Team& t, int factory, const Options& o, const Counts& c);
	int ProduceAir(Team& t, int factory, const Options& o, const Counts& c);
	int ProduceNaval(Team& t, int factory, const Options& o);

	// AiArmy.cpp: waves, carrying, defence
	enum class Reach : uint8_t { Unknown, Yes, No };
	struct Target { float x = 0, z = 0; bool known = false; Reach reach = Reach::Unknown; bool pending = false; };
	Target EnemyTarget(const Team& t, const std::string& move);
	Point2 LandingPoint(const std::vector<int>& loads, float lx, float lz);
	void Carry(Team& t, const std::vector<int>& ground, float tx, float tz);
	void CarryOne(Team& t, int transport, const std::vector<int>& loads, float lx0, float lz0, float tx, float tz);
	void Landed(Team& t);
	void LandedOne(Team& t, int unit);
	struct WavePlan { std::vector<int> units; Target goal; std::string lead, classes; };
	std::vector<int> WavePool(Team& t);
	bool WaveGoal(Team& t, WavePlan& plan);
	void LaunchWave(Team& t, const WavePlan& plan);
	void SendWave(Team& t);
	void JoinFleet(Team& t);
	Wave* Reinforce(Team& t, int unit, const Def& d);
	bool Claimed(const Team& t, const std::string& key);
	void TakeClaim(const Team& t, const std::string& key);
	void Waves(Team& t);
	void WaveWalk(Team& t, Wave& w, int near);
	void WaveFinal(Team& t, size_t index);
	bool HalfIdle(const std::vector<int>& units);
	Target StrikeTarget(const Team& t, int& structure);
	void Strikes(Team& t);
	void NavalGroup(Team& t);
	void PruneFleet(Team& t);
	void DiveFleet(const std::vector<int>& ships);
	void PoolIdle(Team& t, int unit, Kind kind);
	void ResumeUnit(Team& t, int unit, Kind kind);
	void ScoutOut(Team& t, int unit);
	void ReactivePd(Team& t, int structure, float x, float z, int attacker);

	// AiMain.cpp
	void Setup(int team, bool takenOver = false);
	bool NearWater(float cx, float cz, Point2& out);
	void LogFrame(Team& t, int f);
	void Census(Team& t, int f);
	std::vector<int> Keys(const std::map<int, float>& m) const;

	World& world;
	bool matched = false;
	Values A;                                                   // the values in use (the Lua's A)
};

std::string Format(const char* format, ...);

} // namespace KT1::Core::AI

#endif
