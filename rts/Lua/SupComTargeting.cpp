/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComTargeting.h. A line-for-line port of the per-frame part of the game's cmb_targeting.lua (GameFrame, Scan,
// Acceptable, LayerOK, LineClear), design: game docs/engine/TARGETING-ENGINE-DESIGN.md. Doubles where the Lua computed in doubles;
// floats where the Lua passed a value through a float API (cylinder radius, ground height sample point).

#include "SupComTargeting.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Common/SortedIdList.h"
#include "Game/KT1/Core/Targeting/PreferredClass.h"
#include "Game/KT1/Core/Targeting/OrderFollow.h"
#include "Game/KT1/Core/Targeting/Blacklist.h"
#include "Game/KT1/Core/Targeting/VisitsAhead.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"   // KT1 hook: kt1listenahead 256
#include "Game/KT1/Core/Targeting/TerrainBlock.h"   // KT1 hook: HIT-LOF
#include "Game/KT1/Core/SubDive/LayerTarget.h"     // KT1 hook: shooter-layer cap

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <istream>
#include <ostream>
#include <type_traits>
#include <variant>
#include <vector>

#include "LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Path/HAPFS/PathStateIO.h"   // supcom: the save-game Put/Get helpers (SaveState/LoadState)
#include "Map/Ground.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/CategoryHandler.h"
#include "System/SpringMath.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "System/SupComSimSwitch.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/BuilderCaches.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"   // KT1 hook: DS-000268, the no-rush circle
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"   // KT1 hook: IN2, false contacts
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h" // KT1 hook: use the HUD mode bit
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "Game/KT1/Core/Targeting/TargetPick.h"
#include "Game/KT1/Core/UnitScript/Shots.h"   // KT1 hook: CO18, LiveReload
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"   // KT1 hook: the playable rectangle

namespace {

struct WDef {
	bool used = false;
	int scan = 1;            // frames: max(1, s_to_frames(scan_interval)), from Lua
	int notice = 0;          // frames between a scan finding a target and the gun taking it (CMB-004 v6 R1)
	double track = 1.0;
	bool retarget = false, direct = false;
	double rangeMin = 0.0;   // elmos
	int arc = 0;             // KT1 hook: HIT-LOF, KT1::Core::Targeting::LofArc of customParams.arc
	bool air = false, surface = false, under = false, seafloor = false, above = false, below = false, noGround = false;
};

struct Gun {
	int n = 0;               // weapon index, 0-based
	int wd = 0;
	int target = -1;
	int nextScan = 0;
	int nextBetter = 0;
	int reg = -1;
	bool groundOff = false;
	int avoid0 = -1;
	std::vector<std::pair<int, int>> skip; // (target, until frame)
	bool hasSkip = false;
	int skipEnd = 0;
	bool noticing = false;   // a target was seen; the next scan takes it
	int misses = 0;          // port 06-063: shots in a row that missed a still target from a still unit
	int since = -1;          // CO18: the frame it got a target where it had none; -1: it has none
	int counted = -1;        // pr-combat-03: the target they missed, the gun's own or the ordered one
	int snipe = 0;           // port 06-061: 0 the default priorities; 1 the snipe list without commanders; 2 with them
	int pref = 0;            // port 17-199: the preferred class (KT1::Targeting::PreferredClass), 0 none
	std::vector<unsigned char> own;   // port 06-069: a script's own rank per unit def for this gun; empty: the def's ranks
	KT1::Core::Targeting::Blacklist black;   // port 06-066: targets given up after repeated misses, (target, agings left)
	bool operator==(const Gun&) const = default;
};

int mode = 0;
double inset = 0.0;
int skipFrames = 0;
bool overkill = false;
std::vector<WDef> wdefs;
std::vector<std::vector<unsigned char>> ranks;           // [wd][ud]; 0 = not a target
std::vector<unsigned short> classMask;                  // [ud]; port 17-199: bit n set = the type is in class n
std::vector<unsigned char> snipeRank;                    // [ud]; port 06-061: place on the snipe list, 0 none
std::vector<std::vector<Gun>> guns;                      // [unit]
std::vector<int> nextVisit;                              // [unit]; -1 none
std::map<int, std::vector<int>> due;                     // frame -> units
std::vector<std::vector<int>> shooters;                  // [target] -> shooters (only schedules wakes; order-free)
std::vector<int> focus;                                  // [unit] -> attack-move focus; -1 none
KT1::Core::SortedIdList focusUnits;
std::vector<double> inflight;                            // [target] -> damage in flight
std::vector<int> deadNow;
std::vector<char> deadFlag;
std::vector<int> todo;
int stScans = 0, stCand = 0, stHolds = 0;

constexpr int HOLD_CHECK = KT1::Core::Rate::Of30(3, GAME_SPEED);   // as cmb_targeting.lua (DESIGN, T12)
constexpr int HOLD_REST = KT1::Core::Rate::Of30(30, GAME_SPEED);   // as cmb_targeting.lua
constexpr int NOGROUND = 64;
constexpr int STEPS_PER_TICK = GAME_SPEED / 10;   // the original's 0.1 s tick

void Grow(int u) {
	if (u < 0)
		return;
	const size_t n = std::max<size_t>(u + 1, unitHandler.MaxUnits());
	if (guns.size() >= n)
		return;
	guns.resize(n); nextVisit.resize(n, -1); shooters.resize(n); focus.resize(n, -1); inflight.resize(n, 0.0); deadFlag.resize(n, 0);
}

const CUnit* U(int id) { return (id < 0)? nullptr: unitHandler.GetUnit(id); }
// KT1 hook: IN2, a false contact is judged by its jammer: class, layer, neutral, orders on it. Its place and its contact are its own
const CUnit* Body(const CUnit* t) { return KT1::IntelCoverageApi::BodyOf(t); }
bool Mobile(const CUnit* u) { return u->moveDef != nullptr || u->unitDef->canfly; }

void Wake(int u, int frame) {
	if (u < 0)
		return;
	Grow(u);
	const int nv = nextVisit[u];
	if (nv >= 0 && nv <= frame)
		return;
	nextVisit[u] = frame;
	due[frame].push_back(u);
}

int Rank(const Gun& g, const CUnit* t) {
	const auto& r = g.own.empty()? ranks[g.wd]: g.own;   // port 06-069: a replaced list wins
	const int ud = Body(t)->unitDef->id;
	int r0 = (ud >= 0 && ud < (int)r.size())? r[ud]: 0;
	if (g.pref != 0 && r0 != 0) {   // port 17-199: the preferred class goes first; the rest keep their order behind it
		const unsigned short m = (ud < (int)classMask.size())? classMask[ud]: 0;
		r0 = KT1::Core::Targeting::PreferredRank((uint8_t)g.pref, m, r0);
	}
	if (g.snipe == 0 || r0 == 0)
		return r0;
	constexpr int SNIPE_ROWS = 9;   // PARITY:06-061: the snipe list's length; the default ranks follow it
	const int s = (ud < (int)snipeRank.size())? snipeRank[ud]: 0;
	if (s > 0 && (s != 1 || g.snipe == 2))
		return s;
	return std::min(r0 + SNIPE_ROWS, 255);
}

// where a gun points. A new unit's guns have no direction before their first update, and it may look for a target before that:
// its turret stands at rest then, along the body (the original reads the bone, UnitWeapon::GetForwardVector)
float3 GunForward(const CWeapon* wp) {
	if (wp == nullptr)
		return float3(0.0f, 0.0f, 0.0f);
	return (wp->weaponDir.SqLength() > 0.0f)? wp->weaponDir: float3(wp->owner->frontdir);
}

double HDist(const CUnit* a, const CUnit* b) {
	if (a == nullptr || b == nullptr)
		return HUGE_VAL;
	const double dx = (double)a->pos.x - (double)b->pos.x;
	const double dz = (double)a->pos.z - (double)b->pos.z;
	return std::sqrt(dx * dx + dz * dz);
}

bool LayerOK(const WDef& w, const CUnit* target) {
	const CUnit* t = Body(target);
	const std::string_view l = SupComLayer::Name(*t);
	if (l == "air")   // a landed aircraft is on the land layer (DS-000112)
		return (!w.below && w.air);
	// PARITY: a gun for aircraft only that lists the ground layers takes a landed one (unit/core/UnitWeapon.cpp:417-507)
	if (w.noGround && !(w.surface && t->unitDef->canfly))
		return false;
	if (l == "seabed") {
		if (!w.above && (w.seafloor || w.under)) return true;
		// PARITY: UnitWeapon.cpp, an above-water-only weapon takes a seabed target with a point above the water
		return (w.above && !w.below && w.surface && ((double)t->pos.y + (double)t->height) > 0.0);
	}
	if (l == "sub") return (!w.above && w.under);
	if (l == "water") return w.surface;
	return (!w.below && w.surface);
}

// KT1 hook: shooter-layer cap (kt1_air_only_when_down): in flight such a unit's gun passes over aircraft in flight
bool ShooterTakes(const CUnit* u, const CUnit* t) {
	return !u->unitDef->kt1AirOnlyWhenDown
		|| KT1::Core::SubDive::ShooterLayerTakesAir(true, u->category, t->category, CCategoryHandler::Instance()->GetCategory("air"));
}

// KT1 hook: HIT-LOF. The original's terrain line of fire (Game/KT1/Core/Targeting/TerrainBlock.h): from the shooter's
// position raised by its SizeZ x 2 (customParams.lof_rise, elmos, from the game's HIT-VOL data; without it DESIGN: twice
// the def's collision volume depth) to the target's position raised by a quarter map unit, straight or along the weapon's
// arc. The rise is read once per unit def.
std::vector<float> lofRise;   // by unit def id; < 0 not read yet
float LofRise(const UnitDef* ud) {
	if (ud->id >= (int)lofRise.size())
		lofRise.resize(ud->id + 1, -1.0f);
	float& r = lofRise[ud->id];
	if (r < 0.0f) {
		const auto it = ud->customParams.find("lof_rise");
		r = (it != ud->customParams.end()) ? std::max(0.0f, (float)std::atof(it->second.c_str()))
			: KT1::Core::Targeting::LOF_RISE_PER_SIZE_Z * ud->collisionVolume.GetScale(2);
	}
	return r;
}

bool LineClear(const CUnit* u, const CUnit* t, const WDef& w) {
	constexpr float ELMOS_PER_MU = 8.0f;   // REQ OUT-0001: elmos a map unit
	const auto arc = static_cast<KT1::Core::Targeting::LofArc>(w.arc);
	return !KT1::Core::Targeting::TerrainBlocks(u->IsInAir(), u->pos, LofRise(u->unitDef), t->pos,
		KT1::Core::Targeting::LOF_END_RISE_MU * ELMOS_PER_MU, arc,
		[](const float3& a, const float3& b) { return CGround::LineGroundCol(a, b, true) >= 0.0f; });
}

bool Arriving(const CUnit* t) {
	const auto it = t->modParams.find("cmd_arriving");
	if (it == t->modParams.end())
		return false;
	if (const float* v = std::get_if<float>(&it->second.value))
		return (*v == 1.0f);
	return false;
}

// true when t is acceptable; failed = a check failed (sight, layer, line: skip memory) rather than the target being gone
// port 06-055 (the original's target exemption): a unit the shooter itself is ordered to reclaim or capture, or one an
// engineer of the shooter's team is reclaiming or capturing right now, is not a target
bool Exempt(const CUnit* u, const CUnit* t) {
	if (u->commandAI != nullptr) {
		for (const Command& c : u->commandAI->commandQue) {
			if ((c.GetID() == CMD_RECLAIM || c.GetID() == CMD_CAPTURE) && c.GetNumParams() == 1
			    && static_cast<int>(c.GetParam(0)) == t->id)
				return true;
		}
	}
	// Consult the small active builder set rather than walking an entire
	// army for each candidate. Check the live job in case a row went stale.
	for (const int id: CBuilderCaches::reclaimers) {
		const auto* b = dynamic_cast<const CBuilder*>(U(id));
		if (b != nullptr && !b->isDead && b->team == u->team && b->curReclaim == t) return true;
	}
	if (!(t->captureProgress > 0.0f))
		return false;
	for (const CUnit* b : unitHandler.GetUnitsByTeam(u->team)) {
		const CBuilder* builder = dynamic_cast<const CBuilder*>(b);
		if (builder != nullptr && !b->isDead && builder->curCapture == t)
			return true;
	}
	return false;
}

bool Acceptable(const CUnit* u, const WDef& w, int tid, bool noLine, bool& failed, bool keepsLost = false) {
	failed = false;
	const CUnit* t = U(tid);
	if (t == nullptr || t->isDead)
		return false;
	const CUnit* b = Body(t);
	if (b->IsNeutral())   // 06-112: also applies to held, inherited and focused ids
		return false;
	if (teamHandler.AlliedTeams(u->team, t->team))
		return false;
	if (Arriving(b))
		return false;
	if (Exempt(u, b))
		return false;
	// CMB-027 v1: a candidate (and a held target) needs contact for the shooter allyteam: raw LOS status bits & 7
	// (1 in sight, 2 radar or sonar/omni via int_coverage, 4 seen before: structures only); the 0xF0 mask bits do not count.
	// No contact is like a gone target (not a failed check): no skip memory, so it is taken as soon as it is detected (CMB-027-G)
	// KT1 hook: IN2, but a gun keeps a false contact that its army has come to know (a scan passes it over)
	if ((t->losStatus[u->allyteam] & 7) == 0 && !KT1::IntelCoverageApi::HoldsFalse(u->allyteam, t, Mobile(u))
	    && !(keepsLost && Body(t) == t)   // IN2: nor a gun's own hold before its next look
	    && !u->commandAI->KT1FollowsLost(t))   // IN2: nor does the target of the unit's attack end with the contact
		return false;
	failed = true;
	if (!LayerOK(w, t) || !ShooterTakes(u, t))
		return false;
	if (noLine || LineClear(u, t, w)) {   // KT1 hook: HIT-LOF, every weapon by its arc (was: direct weapons only)
		failed = false;
		return true;
	}
	return false;
}

bool Skipped(Gun& g, int t, int f) {
	if (!g.hasSkip)
		return false;
	if (f >= g.skipEnd) {
		g.skip.clear();
		g.hasSkip = false;
		return false;
	}
	for (size_t i = 0; i < g.skip.size(); i++) {
		if (g.skip[i].first != t)
			continue;
		if (f < g.skip[i].second)
			return true;
		g.skip.erase(g.skip.begin() + i);
		return false;
	}
	return false;
}

bool Doomed(int t) {
	if (t < 0 || t >= (int)inflight.size() || inflight[t] <= 0.0)
		return false;
	const CUnit* tu = U(t);
	return (tu != nullptr && inflight[t] >= (double)tu->health);
}

// PARITY RECON_LOSEver: the army has had the unit in its own sight (LOS status 1 in sight, 4 seen before), not radar alone
bool SeenEver(const CUnit* u, const CUnit* t) { return (t->losStatus[u->allyteam] & (1 | 4)) != 0; }

bool WFlag(const CWeapon* wp, const char* key);
int SniperMode(const CWeapon* wp);

// Costs only, no result changes. 1: a scan passes over quads and units out of reach by the quad field's copies, asks the dear questions of a
// candidate last and only of one that would be taken, and the def's values below are read once. 0: as before
bool ScanFast() { static const SupComSimSwitch::Switch on{"SupComScanFast", true}; return on; }
// a test's: every scan is made both ways and a different answer is logged
bool ScanCheck() { static const SupComSimSwitch::Switch on{"SupComScanCheck", false}; return on; }
int stChecked = 0, stDiffer = 0;
// a number from the weapon def's customParams (fallback when absent)
double WNum(const CWeapon* wp, const char* key, double fallback) {
	const auto& cp = wp->weaponDef->customParams;
	const auto it = cp.find(key);
	return it != cp.end() ? std::atof(it->second.c_str()) : fallback;
}

// what the def's customParams say of a gun, read at its first use in a match (Reset drops it); not saved
struct GunDef {
	bool read = false;
	bool autoInit = false, slaved = false, prefersPrimary = false, lockReload = false;
	bool neverTooLong = false;   // ReadyTooLong leaves it alone
	int sniper = -1;
	double maxHeightGap = 0.0, arcCentre = 0.0, arcRange = 0.0;
	double firePeriod = 0.0, chargeTime = 0.0, chargeDelay = 0.0;   // firePeriod < 0: the def names none
};
std::vector<GunDef> gunDefs;   // by weapon def id

GunDef ReadGunDef(const CWeapon* wp) {
	GunDef d;
	d.read = true;
	d.autoInit = WFlag(wp, "auto_initiate");
	d.slaved = WFlag(wp, "slaved_to_body");
	d.prefersPrimary = WFlag(wp, "prefers_primary");
	d.lockReload = WFlag(wp, "disable_while_reloading");
	d.sniper = SniperMode(wp);
	d.maxHeightGap = WNum(wp, "max_height_diff", 1.0e30);
	d.arcCentre = WNum(wp, "heading_arc_center", 0.0);
	d.arcRange = WNum(wp, "heading_arc_range", 180.0);
	const auto& cp = wp->weaponDef->customParams;
	const auto arc = cp.find("arc");
	d.neverTooLong = (arc != cp.end() && arc->second == "drop") || wp->weaponDef->manualfire || wp->weaponDef->stockpile || WNum(wp, "shot_cost_energy", 0.0) > 0.0;
	d.firePeriod = WNum(wp, "fire_period", -1.0);
	d.chargeTime = WNum(wp, "charge_time", 0.0);
	d.chargeDelay = WNum(wp, "muzzle_charge_delay", 0.0);
	return d;
}
const GunDef& DefOf(const CWeapon* wp) {
	const size_t id = wp->weaponDef->id;
	if (id >= gunDefs.size())
		gunDefs.resize(std::max<size_t>(id + 1, wdefs.size()));   // before a reference is given out: wdefs has a place for every def
	GunDef& d = gunDefs[id];
	if (!d.read)
		d = ReadGunDef(wp);
	return d;
}
bool GunFlag(const CWeapon* wp, bool GunDef::* flag, const char* key) { return ScanFast()? DefOf(wp).*flag: WFlag(wp, key); }

// the same of a unit's def
struct BodyDef { bool read = false, dropBehind = false, needUnpack = false, sniperSlow = false; };
std::vector<BodyDef> bodyDefs;   // by unit def id
BodyDef ReadBodyDef(const UnitDef* ud) {
	const auto& cp = ud->customParams;
	const auto unpack = cp.find("need_unpack");
	return {true, cp.count("spc_drop_behind") > 0, unpack != cp.end() && (unpack->second == "1" || unpack->second == "true"), cp.count("spc_sniper_slow") > 0};
}
BodyDef BodyDefOf(const UnitDef* ud) {
	if (!ScanFast())
		return ReadBodyDef(ud);
	if (ud->id >= (int)bodyDefs.size())
		bodyDefs.resize(ud->id + 1);
	BodyDef& d = bodyDefs[ud->id];
	if (!d.read)
		d = ReadBodyDef(ud);
	return d;
}

// KT1 hook: may a gun choose this unit by itself? A unit under construction in a factory counts as attached to it, as in
// the original (ours is held there by the factory, not by a transporter).
bool Open(const CUnit* t) {
	const CUnit* b = Body(t);
	const CUnit* maker = (b->beingBuilt && b->exitFactoryId >= 0)? unitHandler.GetUnit(b->exitFactoryId): nullptr;
	const bool attached = b->GetTransporter() != nullptr || (maker != nullptr && maker->unitDef->IsFactoryUnit());
	const auto& play = KT1::Core::TerrainTypes::PathBounds();
	const bool inside = !play.bounded ||
		(t->pos.x >= play.x0 && t->pos.x <= play.x1 && t->pos.z >= play.z0 && t->pos.z <= play.z1);
	return KT1::Core::Targeting::OpenToPick(SupComLayer::PickedAsAir(*b), attached, b->beingBuilt, inside);
}

// KT1 hook: IN2, how far the unit looks for the jammer of a false contact (FalseContact.h)
double FalseScanRadius(const CUnit* u) {
	const CCommandQueue& q = u->commandAI->commandQue;
	const bool guards = !q.empty() && (q.front().GetID() == CMD_GUARD || q.front().GetID() == KT1::Core::Orders::CUSTOM_GUARD_GROUND
		|| std::any_of(q.begin(), q.end(), [](const Command& c) { return c.GetID() == CMD_PATROL; }));
	return KT1::Core::Targeting::ScanRadius(guards, guards? KT1::Orders::GuardScanOf(KT1::Doors::Now(), u->unitDef->id): 0.0f, u->maxRange);
}
// known to be false, and held all the same
bool KnownFalse(const CUnit* u, const CUnit* t) { return Body(t) != t && (t->losStatus[u->allyteam] & 7) == 0; }

// Scan's answer at less cost. A candidate is taken when every test passes and it beats the best so far, and no test changes anything another
// one reads, so their order is free: first what the copies and the def's rank tell, then whether it would win, then the rest
int ScanQuick(const CUnit* u, Gun& g, const WDef& w, double range, int f, int avoid) {
	const double reach = range - inset;
	const float fr = (float)reach;
	const float3 at(u->pos.x, 0.0f, u->pos.z);
	if (!(reach >= 0.0) || !quadField.MayHaveEnemyUnits(at, fr, u->allyteam))
		return -1;
	namespace TG = KT1::Core::Targeting;
	const float radSqr = fr * fr;
	const BodyDef body = BodyDefOf(u->unitDef);
	const bool behindOff = u->speed.w > 0.1f && body.dropBehind;
	const CWeapon* wp = (g.n >= 0 && g.n < (int)u->weapons.size())? u->weapons[g.n]: nullptr;
	GunDef def;
	if (wp != nullptr) def = DefOf(wp);
	else def.maxHeightGap = 1.0e30, def.arcRange = 180.0;
	const bool facing = wp != nullptr && (def.slaved || wp->weaponDef->turret);
	const bool mobile = Mobile(u);
	const float3 fwd = GunForward(wp);
	const bool arced = def.arcRange < 180.0;   // GunSolution asks the heading only then
	const double unitHeading = arced? math::atan2(u->frontdir.x, u->frontdir.z): 0.0;
	const auto noRush = KT1::MatchStartApi::NoRushOf(u->team);
	double falseRadius = -1.0;

	QuadFieldQuery qfq;
	quadField.GetUnitsNearMid(qfq, at, fr);
	TG::Candidate best;
	for (const CUnit* t: *qfq.units) {
		if (t->allyteam == u->allyteam || t->midPos.SqDistance2D(at) > radSqr)
			continue;
		const int r = Rank(g, t);
		if (r == 0)
			continue;
		const double d = HDist(u, t);
		if (!(d <= reach))
			continue;
		const double heading = arced? math::atan2(t->pos.x - u->pos.x, t->pos.z - u->pos.z): 0.0;
		const int sol = TG::GunSolution(d, reach, w.rangeMin, t->pos.y - u->pos.y, def.maxHeightGap, heading - unitHeading, def.arcCentre, def.arcRange);
		if (!TG::SolutionKept(sol, mobile, def.autoInit, def.slaved) || !TG::UnpackKept(sol, body.needUnpack))
			continue;
		TG::Candidate c;
		c.id = t->id;
		c.rank = TG::PickRank(r, SeenEver(u, t));
		double key = d * d;
		if (facing) {
			const float3 dv = u->pos - t->pos;
			key = TG::FacingKey(dv.x, dv.y, dv.z, fwd.x, fwd.y, fwd.z);
		}
		c.distSq = TG::NotReadyKey(key, facing, sol == TG::SOL_AVAILABLE, def.autoInit);
		c.solution = sol;
		c.doomed = (t->id == avoid) || Doomed(t->id);
		if (!TG::BetterPick(c, best, g.target))
			continue;

		const CUnit* b = Body(t);
		if (b->IsNeutral())
			continue;
		if (b != t) {
			if (KnownFalse(u, t))
				continue;
			if (falseRadius < 0.0)
				falseRadius = FalseScanRadius(u);
			if (HDist(u, b) > falseRadius)
				continue;
		}
		if (!noRush.Contains(t->pos.x, t->pos.z) || !TG::WallOpen(SupComTargeting::ClassMaskOf(b->unitDef->id), g.pref))
			continue;
		if (behindOff && (t->pos.x - at.x) * u->frontdir.x + (t->pos.z - at.z) * u->frontdir.z < 0.0f)
			continue;
		if (Skipped(g, t->id, f) || TG::Blacklisted(g.black, t->id) || !Open(t))
			continue;
		bool failed;
		if (Acceptable(u, w, t->id, false, failed))
			best = c;
	}
	return best.id;
}

int ScanFull(const CUnit* u, Gun& g, const WDef& w, double range, int f, int avoid) {
	const double reach = range - inset;
	// as Spring.GetUnitsInCylinder(x, z, reach): float radius, candidates by midPos in 2D
	const float fr = (float)reach;
	const float fx = u->pos.x;
	const float fz = u->pos.z;
	const float radSqr = fr * fr;
	const bool behindOff = u->speed.w > 0.1f && u->unitDef->customParams.count("spc_drop_behind") > 0;
	QuadFieldQuery qfq;
	quadField.GetUnitsExactMid(qfq, float3(fx - fr, 0.0f, fz - fr), float3(fx + fr, 0.0f, fz + fr));
	namespace TG = KT1::Core::Targeting;
	const CWeapon* wp = (g.n >= 0 && g.n < (int)u->weapons.size())? u->weapons[g.n]: nullptr;
	const bool autoInit = wp != nullptr && WFlag(wp, "auto_initiate");
	// PARITY use3DDistance: a turreted or body-slaved weapon ranks by facing, not distance
	const bool slaved = wp != nullptr && WFlag(wp, "slaved_to_body");
	const bool facing = wp != nullptr && (slaved || wp->weaponDef->turret);
	const bool mobile = Mobile(u);
	double falseRadius = -1.0;   // read at the first false contact
	const float3 fwd = GunForward(wp);
	// PARITY TargetSolutionStatusGun: max_height_diff, heading_arc_center / heading_arc_range (degrees; 180: no arc); and
	// the unit's need_unpack (customParams, the original's AI.NeedUnpack)
	const double maxHeightGap = (wp != nullptr)? WNum(wp, "max_height_diff", 1.0e30): 1.0e30;
	const double arcCentre = (wp != nullptr)? WNum(wp, "heading_arc_center", 0.0): 0.0;
	const double arcRange = (wp != nullptr)? WNum(wp, "heading_arc_range", 180.0): 180.0;
	const bool needUnpack = [&] { const auto it = u->unitDef->customParams.find("need_unpack");
		return it != u->unitDef->customParams.end() && (it->second == "1" || it->second == "true"); }();
	const double unitHeading = math::atan2(u->frontdir.x, u->frontdir.z);   // the engine's: the C library's differs between processors
	const auto noRush = KT1::MatchStartApi::NoRushOf(u->team);   // KT1 hook: DS-000268, a target already held is kept
	TG::Candidate best;
	for (const CUnit* t: *qfq.units) {
		if (t->midPos.SqDistance2D(float3(fx, 0.0f, fz)) > radSqr)
			continue;
		stCand++;
		if (t->allyteam == u->allyteam)
			continue;
		const CUnit* b = Body(t);
		if (b->IsNeutral())   // 06-112: a docked drone is neutral, never picked
			continue;
		if (b != t) {   // KT1 hook: IN2, a false contact: not known to be false, and its jammer in the unit's own scan
			if (KnownFalse(u, t))
				continue;
			if (falseRadius < 0.0)
				falseRadius = FalseScanRadius(u);
			if (HDist(u, b) > falseRadius)
				continue;
		}
		if (!Open(t) || !noRush.Contains(t->pos.x, t->pos.z) || !TG::WallOpen(SupComTargeting::ClassMaskOf(b->unitDef->id), g.pref))
			continue;
		if (behindOff && (t->pos.x - fx) * u->frontdir.x + (t->pos.z - fz) * u->frontdir.z < 0.0f)
			continue;   // port 06-109: a moving walker re-picks only ahead
		const int r = Rank(g, t);
		if (r == 0)
			continue;
		const double d = HDist(u, t);
		if (!(d <= reach))
			continue;
		// PARITY solution status: inside the minimum range is kept only for a mobile AutoInitiate or body-slaved weapon
		const double heading = math::atan2(t->pos.x - u->pos.x, t->pos.z - u->pos.z);
		const int sol = TG::GunSolution(d, reach, w.rangeMin, t->pos.y - u->pos.y, maxHeightGap, heading - unitHeading,
			arcCentre, arcRange);
		if (!TG::SolutionKept(sol, mobile, autoInit, slaved) || !TG::UnpackKept(sol, needUnpack))
			continue;
		if (Skipped(g, t->id, f) || KT1::Core::Targeting::Blacklisted(g.black, t->id))   // port 06-066
			continue;
		// overkill: a target the shots in flight already kill ranks after every other one
		const bool doomed = (t->id == avoid) || Doomed(t->id);
		TG::Candidate c;
		c.id = t->id;
		c.rank = TG::PickRank(r, SeenEver(u, t));   // E3
		double key = d * d;
		if (facing) {
			const float3 dv = u->pos - t->pos;   // the original's unit minus candidate
			key = TG::FacingKey(dv.x, dv.y, dv.z, fwd.x, fwd.y, fwd.z);
		}
		c.distSq = TG::NotReadyKey(key, facing, sol == TG::SOL_AVAILABLE, autoInit);   // E1: PARITY keyed on the solution status, not the reload
		c.solution = sol;
		c.doomed = doomed;
		bool failed;
		if (TG::BetterPick(c, best, g.target) && Acceptable(u, w, t->id, false, failed))   // E2: rank, then distance only
			best = c;
	}
	return best.id;
}

int Scan(const CUnit* u, Gun& g, const WDef& w, double range, int f, int avoid, int& scans) {
	scans++;
	if (!ScanCheck())
		return ScanFast()? ScanQuick(u, g, w, range, f, avoid): ScanFull(u, g, w, range, f, avoid);
	Gun copy = g;   // both start from the same skip list
	const int full = ScanFull(u, copy, w, range, f, avoid);
	const int quick = ScanQuick(u, g, w, range, f, avoid);
	stChecked++;
	if (full != quick && stDiffer++ < 50)
		LOG("[TgtScan] DIFFERENT f=%d unit %d gun %d full %d quick %d", f, u->id, g.n, full, quick);
	return full;
}

// hold fire, or a player (not internal) attack / manual-fire order at the front of the queue
// orderUnit: the ordered unit (-1 for none or a ground order); orderGround: the order names a ground position
void Overridden(const CUnit* u, bool& over, bool& attack, bool& hold, int& orderUnit, bool& orderGround) {
	over = attack = hold = orderGround = false;
	orderUnit = -1;
	if (u->fireState == 0) {
		over = true;
		hold = true;
		return;
	}
	const CCommandAI* cai = u->commandAI;
	const CFactoryCAI* fcai = dynamic_cast<const CFactoryCAI*>(cai);
	const CCommandQueue& q = (fcai == nullptr)? cai->commandQue: fcai->newUnitCommands;
	if (q.empty())
		return;
	const Command& c = q.front();
	const bool order = (c.GetID() == CMD_ATTACK || c.GetID() == CMD_MANUALFIRE) && !c.IsInternalOrder();
	over = order;
	attack = order && (c.GetID() == CMD_ATTACK);
	if (order) {
		if (c.GetNumParams() >= 3)
			orderGround = true;
		else if (c.GetNumParams() >= 1)
			orderUnit = (int)c.GetParam(0);
	}
}

void FireIntoGround(CWeapon* wp, Gun& g, bool on) {
	g.groundOff = on;
	wp->avoidFlags = KT1::Core::Targeting::GroundAvoidFlags(wp->avoidFlags, NOGROUND, on, g.avoid0);
}

void SetReg(int u, Gun& g) {
	const int t = g.target;
	if (t == g.reg)
		return;
	const int previous = g.reg;
	g.reg = t;
	if (previous >= 0 && previous < (int)shooters.size() && !KT1::Core::Targeting::StillRegistered(guns[u], previous)) {
		auto& sh = shooters[previous];
		sh.erase(std::remove(sh.begin(), sh.end(), u), sh.end());
	}
	if (t >= 0) {
		Grow(t);
		auto& sh = shooters[t];
		if (std::find(sh.begin(), sh.end(), u) == sh.end())
			sh.push_back(u);
	}
}

// weapon flags read from the weapon def (not saved: defs are rebuilt on load)
bool WFlag(const CWeapon* wp, const char* key) {
	const auto& cp = wp->weaponDef->customParams;
	const auto it = cp.find(key);
	return it != cp.end() && (it->second == "1" || it->second == "true");
}

// port 13-027: a gun of a two-mode unit (weapon customParam sniper_mode "0": the normal gun, "1": the sniper gun); -1: not one
int SniperMode(const CWeapon* wp) {
	const auto& cp = wp->weaponDef->customParams;
	const auto it = cp.find("sniper_mode");
	return it == cp.end() ? -1 : (it->second == "1" ? 1 : 0);
}
constexpr int LOOK_EVERY = KT1::Core::Rate::Of30(3, GAME_SPEED), RECHECK_EVERY = KT1::Core::Rate::Of30(15, GAME_SPEED);  // DESIGN: steps
constexpr float STILL_SQ = 0.01f * (30.0f / GAME_SPEED) * (30.0f / GAME_SPEED);  // KT1 lint: allow frame-literal DESIGN: elmos per frame of 30, squared, below which a unit counts as still
// port 06-066: the gun took a new target since `seen`: its blacklist ages (an entry whose target moved or is gone leaves)
void AgeOnNewTarget(Gun& g, int& seen) {
	if (g.target != seen) g.misses = 0;
	if (g.target >= 0 && g.target != seen && !g.black.empty())
		KT1::Core::Targeting::BlacklistAge(g.black, [](int32_t t) {
			const CUnit* tu = U(t);
			return tu != nullptr && Body(tu)->speed.SqLength() <= STILL_SQ;
		});
	seen = g.target;
}
// ORD-003 v3 R15: a large target's edge can be in range with its centre outside, so the weapon itself is asked there
bool ReachesOrder(const CUnit* u, CWeapon& wp, const WDef& w, const CUnit* ordered) {
	const double dist = HDist(u, ordered);
	if (KT1::Core::Targeting::OrderInReach(u->unitDef->canfly, dist, w.rangeMin, wp.range))
		return true;
	return dist > w.rangeMin && dist <= wp.range + ordered->radius && wp.TryTarget(SWeaponTarget(ordered, true));
}
// CO18. Left out: a bomb's gun (NeedToComputeBombDrop), one fired by hand or from a store, and one that waits for its energy or is in a salvo
bool ReadyTooLong(const CWeapon* wp, const Gun& g, int f) {
	constexpr int WAIT = 3 * GAME_SPEED;   // PARITY:lua DefaultProjectileWeapon.lua:932
	if (ScanFast()) {
		if (g.since < 0 || f - g.since < WAIT || wp->salvoLeft > 0)   // the count starts no earlier than since
			return false;
		const GunDef& d = DefOf(wp);
		namespace US = KT1::Core::UnitScript;
		const int period = US::Frames(float((d.firePeriod >= 0.0? d.firePeriod: wp->reloadTime / double(GAME_SPEED)) + d.chargeTime + d.chargeDelay), GAME_SPEED);
		return !d.neverTooLong && KT1::Core::Targeting::ReadyTooLong(f, g.since, wp->reloadStatus - US::LiveReload(wp->reloadTime, wp->owner->reloadSpeed, GAME_SPEED), period, WAIT);
	}
	const auto& cp = wp->weaponDef->customParams;
	const auto arc = cp.find("arc");
	if ((arc != cp.end() && arc->second == "drop") || wp->weaponDef->manualfire || wp->weaponDef->stockpile || wp->salvoLeft > 0 || WNum(wp, "shot_cost_energy", 0.0) > 0.0)
		return false;
	namespace US = KT1::Core::UnitScript;
	const int period = US::Frames(float(WNum(wp, "fire_period", wp->reloadTime / double(GAME_SPEED)) + WNum(wp, "charge_time", 0.0) + WNum(wp, "muzzle_charge_delay", 0.0)), GAME_SPEED);
	const int shotAt = wp->reloadStatus - US::LiveReload(wp->reloadTime, wp->owner->reloadSpeed, GAME_SPEED);
	return KT1::Core::Targeting::ReadyTooLong(f, g.since, shotAt, period, WAIT);
}
constexpr int MODE_RECHECK = KT1::Core::Rate::Of30(15, GAME_SPEED);   // DESIGN: maximum interval between visits to an inactive mode

using AheadVisit = KT1::Core::Targeting::AheadVisit<Gun>;
using WeaponCall = KT1::Core::Targeting::WeaponCall;

// what the defs say of the unit and its guns has been read: a visit then only reads those tables
bool DefsRead(const CUnit* u, const std::vector<Gun>& list) {
	const int ud = u->unitDef->id;
	if (ud >= (int)bodyDefs.size() || !bodyDefs[ud].read || ud >= (int)lofRise.size() || lofRise[ud] < 0.0f)
		return false;
	for (const Gun& g: list) {
		if (g.n < 0 || g.n >= (int)u->weapons.size())
			continue;
		const int wd = u->weapons[g.n]->weaponDef->id;
		if (wd >= (int)gunDefs.size() || !gunDefs[wd].read)
			return false;
	}
	return true;
}
void ReadDefs(const CUnit* u, const std::vector<Gun>& list) {
	BodyDefOf(u->unitDef);
	LofRise(u->unitDef);
	for (const Gun& g: list)
		if (g.n >= 0 && g.n < (int)u->weapons.size())
			DefOf(u->weapons[g.n]);
}

// carries out, or for a visit decided early writes down, what a gun's visit tells its weapon
void Tell(CUnit* u, std::vector<Gun>& list, const WeaponCall& c, AheadVisit* ahead) {
	if (ahead != nullptr) {
		ahead->calls.push_back(c);
		return;
	}
	Gun& g = list[c.slot];
	CWeapon* wp = u->weapons[g.n];
	switch (c.kind) {
		case WeaponCall::Kind::Drop: wp->DropCurrentTarget(); break;
		case WeaponCall::Kind::Ground: FireIntoGround(wp, g, c.on); break;
		case WeaponCall::Kind::Attack: {
			const SWeaponTarget& cur = wp->GetCurrentTarget();
			const int curId = (cur.type == Target_Unit && cur.unit != nullptr)? cur.unit->id: -1;
			if (curId != c.target) {
				if (const CUnit* tu = U(c.target))
					wp->Attack(SWeaponTarget(tu, false));
			}
		} break;
	}
}

// One visit of the guns in `list`. ahead: decided early, on any thread; it may then only read, but for `list` (a copy) and `ahead`, and
// false says that this visit has to be made at its turn. The weapons' own state is read before the calls of this same visit in that case, and
// after those of the guns before it in the other: a call changes only the gun it is for, and that gun reads nothing after it
bool VisitGuns(int uid, int f, CUnit* u, std::vector<Gun>& list, AheadVisit* ahead, int& scans, int& holds) {
	bool haveOver = false, uOver = false, uAttack = false, hold = false, orderGround = false;
	int orderUnit = -1;
	int fo = focus[uid];
	const CUnit* fu = U(fo);
	if (fu == nullptr)
		fo = -1;
	const bool apply = (mode == 1);
	bool sniping = false;
	const BodyDef body = BodyDefOf(u->unitDef);
	const bool dropBehind = body.dropBehind;
	if (ahead != nullptr && body.sniperSlow)   // changes the unit's speed
		return false;
	for (Gun& g: list) {
		if (g.n < 0 || g.n >= (int)u->weapons.size())
			continue;
		CWeapon* wp = u->weapons[g.n];
		sniping = sniping || wp->kt1SlowUntil > f;   // V19 PARITY:lua XSL0305_script.lua: the slow of a sniper shot outlasts a mode change
		// port 13-027: the on/off state picks the mode (on: the sniper gun); the other mode's gun holds no target and does not fire
		const int sm = ScanFast()? DefOf(wp).sniper: SniperMode(wp);
		const int slot = int(&g - list.data());
		if (sm >= 0) {
			if (ahead != nullptr)
				return false;
			if ((sm == 1) != KT1::Toggles::AlternateMode(uid, u->activated)) {
				g.target = -1;
				g.misses = 0;
				Tell(u, list, {WeaponCall::Kind::Drop, slot}, ahead);
				// The mode gate blocks inactive slots. A synthetic reload here also
				// slowed the unit before its first action after switching modes.
				g.nextScan = std::min(g.nextScan > f ? g.nextScan : f + MODE_RECHECK, f + MODE_RECHECK);
				continue;
			}
		}
		const WDef& w = wdefs[g.wd];
		int seen = g.target;   // port 06-066
		if (g.target < 0) g.since = -1;
		else if (g.since < 0) g.since = f;
		if (!g.black.empty())   // pr-combat-03
			KT1::Core::Targeting::BlacklistLift(g.black, u->speed.SqLength() <= STILL_SQ);
		bool failed;
		// attack-move focus: a weapon that can take it and reaches it holds it
		if (fo >= 0 && g.target != fo && (f + uid) % LOOK_EVERY == 0 && Rank(g, fu) != 0 && Acceptable(u, w, fo, false, failed)
				&& HDist(u, fu) <= (double)wp->range)
			g.target = fo;
		// port 06-062: a weapon that prefers the primary's target takes it when it may and reaches it
		if (g.n > 0 && (f + uid) % LOOK_EVERY == 0 && GunFlag(wp, &GunDef::prefersPrimary, "prefers_primary")) {
			for (const Gun& p0: list) {
				if (p0.n != 0 || p0.target < 0 || p0.target == g.target)
					continue;
				const CUnit* pu = U(p0.target);
				if (pu != nullptr && Rank(g, pu) != 0 && Acceptable(u, w, p0.target, false, failed) && HDist(u, pu) <= (double)wp->range)
					g.target = p0.target;
			}
		}
		// port 06-109: a unit with spc_drop_behind drops, while moving, any target behind its heading so it
		// keeps advancing and re-picks ahead (the original giant walker)
		if (g.target >= 0 && dropBehind && u->speed.w > 0.1f) {
			if (const CUnit* tu = U(g.target)) {
				const float3 to = tu->pos - u->pos;
				if (to.x * u->frontdir.x + to.z * u->frontdir.z < 0.0f) {
					g.target = -1;
					g.nextScan = f;
				}
			}
		}
		// port 06-060: a carried unit's weapon takes the carrier's chosen target when it may and reaches it (the original's
		// attached-parent desired target, tried before its own scan)
		if (const CUnit* tp = u->GetTransporter(); tp != nullptr && tp->curTarget.type == Target_Unit && tp->curTarget.unit != nullptr) {
			const CUnit* pu = tp->curTarget.unit;
			if (pu->id != g.target && pu->allyteam != u->allyteam && Rank(g, pu) != 0 && Acceptable(u, w, pu->id, false, failed)
					&& HDist(u, pu) <= (double)wp->range && HDist(u, pu) >= (double)w.rangeMin)
				g.target = pu->id;
		}
		AgeOnNewTarget(g, seen);
		const bool dead = (g.target >= 0 && g.target < (int)deadFlag.size() && deadFlag[g.target]);
		if (!((g.target >= 0 && ((f + uid) % HOLD_CHECK == 0 || dead)) || (g.target < 0 && f >= g.nextScan)))
			continue;
		if (!haveOver) {
			Overridden(u, uOver, uAttack, hold, orderUnit, orderGround);
			haveOver = true;
			if (ahead != nullptr && uOver && !hold)   // an order's reach asks the weapon itself
				return false;
		}
		// port 06-054: only a weapon that can hit the ordered target follows the order; the others keep their own targets
		bool canTake = false;
		if (orderGround)
			canTake = KT1::Core::Targeting::CanTakeGroundOrder(w.surface, w.noGround);
		else if (const CUnit* ou = U(orderUnit))
			canTake = Rank(g, ou) != 0 && LayerOK(w, ou) && ShooterTakes(u, ou) && ReachesOrder(u, *wp, w, ou);
		const KT1::Core::Targeting::OrderRole role = KT1::Core::Targeting::WeaponOrderRole(hold, uOver && !hold, canTake);
		const bool over = role != KT1::Core::Targeting::OrderRole::Free;
		const bool attack = uAttack && role == KT1::Core::Targeting::OrderRole::Follow;
		if (g.target >= 0)
			holds++;
		const double range = wp->range;
		if (g.target >= 0) {
			const bool ok = Acceptable(u, w, g.target, (f + uid) % RECHECK_EVERY != 0 || !w.direct, failed, KT1::Core::Targeting::KeepsLost(w.retarget, f, g.nextBetter));   // KT1 hook: HIT-LOF, a held target keeps the direct-only recheck
			if (!ok || HDist(u, U(g.target)) > range * w.track) {   // R3, R5
				if (failed) {   // skip memory
					const int untilF = f + skipFrames;
					bool found = false;
					for (auto& s: g.skip) {
						if (s.first == g.target) { s.second = untilF; found = true; }
					}
					if (!found)
						g.skip.emplace_back(g.target, untilF);
					g.skipEnd = g.hasSkip? std::max(g.skipEnd, untilF): std::max(0, untilF);
					g.hasSkip = true;
				}
				KT1::Core::Targeting::LoseTarget(g, f, w.scan);   // PARITY E4: waits for its interval
			}
		}
		// CO18: what an order, an attack-move or an aircraft's own attack holds is given back by the original's next look, so it is left alone here
		const bool ownPick = g.target >= 0 && !over && g.target != fo && !GunFlag(wp, &GunDef::autoInit, "auto_initiate");
		if (ownPick && f >= g.nextScan && KT1::Core::Targeting::HeldOutOfReach(HDist(u, U(g.target)), range, w.rangeMin)) {
			const int c = Scan(u, g, w, range, f, -1, scans);
			if (c >= 0)
				g.target = c;
			g.nextScan = f + w.scan;
			if (c < 0 && HDist(u, U(g.target)) <= w.rangeMin)   // the original's search does not take it back, unless the hull can turn to it
				if (!Mobile(u) || !WFlag(wp, "slaved_to_body"))
					g.target = -1;
		}
		if (ownPick && g.target >= 0 && ReadyTooLong(wp, g, f)) {
			KT1::Core::Targeting::LoseTarget(g, f, w.scan);
			if (apply) Tell(u, list, {WeaponCall::Kind::Drop, slot}, ahead);
		}
		// overkill: at each scan a gun whose target is already doomed takes another one if there is one
		// port 06-015: a weapon flagged disable_while_reloading keeps its target until its reload ends
		const bool locked = g.target >= 0 && wp->reloadStatus > f && GunFlag(wp, &GunDef::lockReload, "disable_while_reloading");
		if (!locked && g.target >= 0 && !over && f >= g.nextScan && Doomed(g.target)) {
			const int c = Scan(u, g, w, range, f, g.target, scans);
			if (c >= 0)
				g.target = c;
			g.nextScan = f + w.scan;
		}
		// CMB-004 v3 R5b
		if (!locked && w.retarget && g.target >= 0 && !over && g.target != fo && f >= g.nextBetter) {
			g.nextBetter = f + w.scan;
			const CUnit* cur = U(g.target);
			const int r0 = (cur != nullptr)? KT1::Core::Targeting::PickRank(Rank(g, cur), SeenEver(u, cur)): 0;
			if (cur != nullptr && KnownFalse(u, cur)) {   // KT1 hook: IN2, it is off the list, so the look ends the hold
				g.target = Scan(u, g, w, range, f, -1, scans);
				if (g.target < 0)
					KT1::Core::Targeting::LoseTarget(g, f, w.scan);
			} else if (r0 > 1) {
				const int cand = Scan(u, g, w, range, f, -1, scans);
				const CUnit* cu = U(cand);
				const int rc = (cand != g.target && cu != nullptr)? KT1::Core::Targeting::PickRank(Rank(g, cu), SeenEver(u, cu)): 0;
				if (rc != 0 && rc < r0)
					g.target = cand;
			}
		}
		if (over) {
			g.target = -1;
			g.noticing = false;
			if (hold && f >= g.nextScan)
				g.nextScan = f + HOLD_REST;
		} else if (g.target < 0 && f >= g.nextScan) {
			const int c = Scan(u, g, w, range, f, -1, scans);
			// R1; PARITY: an idle AutoInitiate weapon rechecks every 2 ticks
			const int every = (c < 0 && GunFlag(wp, &GunDef::autoInit, "auto_initiate"))? KT1::Core::Targeting::AUTO_INITIATE_IDLE_TICKS * STEPS_PER_TICK: w.scan;
			KT1::Core::Targeting::TakeScan(g, c, f, w.notice, every);
		}
		AgeOnNewTarget(g, seen);
		// CMB-016 R2, RR-14: before Attack below, which asks TryTarget
		if (const bool on = KT1::Core::Targeting::ShotIgnoresGround(attack, g.target); apply && on != g.groundOff)
			Tell(u, list, {WeaponCall::Kind::Ground, slot, -1, on}, ahead);
		if (apply && g.target >= 0) {
			const SWeaponTarget& cur = wp->GetCurrentTarget();
			// (with calls written down the weapon's target is not the one it will have: the call looks again)
			if ((ahead != nullptr && !ahead->calls.empty()) || cur.type != Target_Unit || cur.unit == nullptr || cur.unit->id != g.target)
				Tell(u, list, {WeaponCall::Kind::Attack, slot, g.target}, ahead);
		}
	}
	// port 13-027: while the sniper gun reloads after a shot the unit moves slower (unit customParam spc_sniper_slow)
	if (body.sniperSlow) {
		const auto& cp = u->unitDef->customParams;
		const auto it = cp.find("spc_sniper_slow");
		if (it != cp.end()) {
			const float full = u->unitDef->speed / GAME_SPEED;
			const float slow = full * std::strtof(it->second.c_str(), nullptr);
			const float now = u->moveType->GetMaxSpeed();
			if (sniping && std::fabs(now - full) < 1e-4f) u->moveType->SetMaxSpeed(slow);
			else if (!sniping && std::fabs(now - slow) < 1e-4f) u->moveType->SetMaxSpeed(full);
		}
	}
	return true;
}

// the next visit, and the shooters index for the death wake
void EndVisit(int uid, int next) {
	for (Gun& g: guns[uid])
		SetReg(uid, g);
	if (next >= 0)
		Wake(uid, next);
}

void Visit(int uid, int f) {
	auto& list = guns[uid];
	CUnit* u = unitHandler.GetUnit(uid);
	if (list.empty() || u == nullptr)
		return;
	VisitGuns(uid, f, u, list, nullptr, stScans, stHolds);
	EndVisit(uid, KT1::Core::Targeting::NextVisitOf(list, uid, f, HOLD_CHECK));
}

// kt1listenahead 256: the visits of a step are decided on all threads before the serial pass (Core/Targeting/VisitsAhead.h)
std::vector<KT1::Core::Targeting::VisitGroup> visitGroups;
std::vector<AheadVisit> aheadVisits;   // by group; kept for their memory
int stAheadUnits = 0, stAheadTaken = 0, stAheadWrong = 0;   // counted while the visits are checked, for the log

void DecideAhead(const KT1::Core::Targeting::VisitGroup& group, int f, AheadVisit& a) {
	CUnit* u = unitHandler.GetUnit(group.unit);
	a.Begin(guns[group.unit]);
	if (a.guns.empty() || u == nullptr || !DefsRead(u, a.guns))
		return;
	while (a.done < std::min(group.visits, AheadVisit::MOST)) {
		if (a.done > 0 && !KT1::Core::Targeting::SecondAhead(a))
			return;
		if (!VisitGuns(group.unit, f, u, a.guns, &a, a.scans, a.holds)) {
			a.Begin(guns[group.unit]);   // the serial pass makes them all
			return;
		}
		a.next[a.done++] = KT1::Core::Targeting::NextVisitOf(a.guns, group.unit, f, HOLD_CHECK);
	}
}

// a test's: decided again at its turn, after everything the units before it changed
void CheckAhead(const KT1::Core::Targeting::VisitGroup& group, int f, const AheadVisit& a) {
	static AheadVisit now;
	stAheadUnits++;
	stAheadTaken += (a.done > 0);
	if (a.done == 0)
		return;
	DecideAhead(group, f, now);
	if (!(now == a) && stAheadWrong++ < 50)
		LOG_L(L_ERROR, "[KT1Crowd] MISMATCH targeting ahead f=%d unit=%d visits=%d/%d calls=%d/%d", f, group.unit, a.done, now.done, int(a.calls.size()), int(now.calls.size()));
}

void VisitAll(int f) {
	namespace MV = KT1::Core::Move;
	KT1::Core::Targeting::GroupVisits(todo, visitGroups);
	if (!MV::ListensAhead(MV::LISTEN_TARGETS, visitGroups.size()) || !ScanFast() || ScanCheck()) {
		for (const int uid: todo)
			Visit(uid, f);
		return;
	}
	if (const CUnit* any = U(visitGroups[0].unit); any != nullptr) KT1::Fakes::Is(any);   // its first question reads the defs: not on several threads
	if (aheadVisits.size() < visitGroups.size())
		aheadVisits.resize(visitGroups.size());
	for_mt_chunk(0, int(visitGroups.size()), [f](const int i) { DecideAhead(visitGroups[i], f, aheadVisits[i]); }, MV::LISTEN_CHUNK);

	for (size_t i = 0; i < visitGroups.size(); i++) {
		const auto& group = visitGroups[i];
		AheadVisit& a = aheadVisits[i];
		CUnit* u = unitHandler.GetUnit(group.unit);
		if (MV::ListenChecks())
			CheckAhead(group, f, a);
		if (a.done > 0) {
			guns[group.unit].swap(a.guns);
			for (const WeaponCall& c: a.calls)
				Tell(u, guns[group.unit], c, nullptr);
			for (int k = 0; k < a.done; k++)
				EndVisit(group.unit, a.next[k]);
			stScans += a.scans;
			stHolds += a.holds;
		} else if (u != nullptr) {
			ReadDefs(u, guns[group.unit]);
		}
		for (int k = a.done; k < group.visits; k++)
			Visit(group.unit, f);
	}
	constexpr int REPORT_EVERY = 10 * GAME_SPEED;   // DESIGN: a test's line
	if (MV::ListenChecks() && f % REPORT_EVERY == 0)
		LOG("[TgtAhead] f=%d %s: %d of %d units' visits differ, %d units left to their turn", f, (stAheadWrong == 0)? "all the same": "DIFFERENT", stAheadWrong,
			stAheadTaken, stAheadUnits - stAheadTaken);
}

void Reset() {
	guns.clear(); snipeRank.clear(); classMask.clear(); nextVisit.clear(); due.clear(); shooters.clear(); focus.clear(); focusUnits.Clear(); inflight.clear();
	deadNow.clear(); deadFlag.clear(); todo.clear();
	gunDefs.clear(); bodyDefs.clear();
	visitGroups.clear(); aheadVisits.clear();
	stAheadUnits = stAheadTaken = stAheadWrong = 0;
	stChecked = stDiffer = 0;
	stScans = stCand = stHolds = 0;
	Grow(0);
}

bool GetBoolField(lua_State* L, int idx, const char* k) {
	lua_getfield(L, idx, k);
	const bool b = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return b;
}

double GetNumField(lua_State* L, int idx, const char* k, double def) {
	lua_getfield(L, idx, k);
	const double v = lua_isnumber(L, -1)? lua_tonumber(L, -1): def;
	lua_pop(L, 1);
	return v;
}

void ReadRules(lua_State* L, int a) {
	inset = luaL_checknumber(L, a);
	skipFrames = luaL_checkint(L, a + 1);
	overkill = lua_toboolean(L, a + 2);
}

// Spring.SupComTgtRules(insetElmos, skipFrames, overkill)
int Rules(lua_State* L) { ReadRules(L, 1); return 0; }

// Spring.SupComTgtInit(mode, insetElmos, skipFrames, overkill, defs { [wdID] = {...} }, ranks { [wdID] = { [udID] = rank } })
void InitImpl(int m, double ins, int skip, bool over) {
	inset = ins; skipFrames = skip; overkill = over;
	Reset();
	wdefs.assign(weaponDefHandler->NumWeaponDefs() + 1, WDef());
	lofRise.clear();   // KT1 hook: HIT-LOF
	ranks.assign(wdefs.size(), {});
	mode = m;
}

void SetRankImpl(int wd, int ud, int rk) {
	if (wd < 0 || wd >= (int)ranks.size() || ud < 0 || ud > 65535)
		return;
	auto& r = ranks[wd];
	if ((int)r.size() <= ud)
		r.resize(ud + 1, 0);
	r[ud] = (unsigned char)std::clamp(rk, 0, 255);
}

void AddImpl(int u, int n, int wd, int firstScan) {
	if (u < 0 || wd < 0 || wd >= (int)wdefs.size() || !wdefs[wd].used)
		return;
	Grow(u);
	Gun g;
	g.n = n;
	g.wd = wd;
	g.nextScan = firstScan;
	auto& list = guns[u];
	list.push_back(g);
	std::stable_sort(list.begin(), list.end(), [](const Gun& a, const Gun& b) { return a.n < b.n; });
}

void DestroyedImpl(int u, int nf) {
	if (u < 0)
		return;
	Grow(u);
	if (!deadFlag[u]) {
		deadFlag[u] = 1;
		deadNow.push_back(u);
	}
	const std::vector<int> sh = shooters[u];
	shooters[u].clear();
	for (int s: sh) {
		if (s < 0 || s >= static_cast<int>(guns.size())) continue;
		KT1::Core::Targeting::ForgetRegistration(guns[s], u, nf, [&](const Gun& g) {   // PARITY E4: no early rescan after a kill
			return KT1::Core::Targeting::NextScheduledScan(nf, g.nextScan, wdefs[g.wd].scan);
		});
		Wake(s, nf);
	}
	for (Gun& g: guns[u]) {
		if (g.reg >= 0 && g.reg < (int)shooters.size()) {
			auto& v = shooters[g.reg];
			v.erase(std::remove(v.begin(), v.end(), u), v.end());
		}
	}
	nextVisit[u] = -1;
	guns[u].clear();
	focus[u] = -1;
	focusUnits.Erase(u);
	// Match the native focus column: an old focus cannot follow a new
	// entity with the same ID, or keep scheduling its owner every frame.
	focusUnits.EraseIf([u](int id) {
		if (focus[id] != u) return false;
		focus[id] = -1;
		return true;
	});
	inflight[u] = 0.0;
}

void FireStateImpl(int u, int f) {
	if (u < 0 || u >= (int)guns.size() || guns[u].empty())
		return;
	for (Gun& g: guns[u]) {
		if (g.nextScan > f)
			g.nextScan = f;
	}
	Wake(u, f + 1);
}

void FocusImpl(int u, int t) {
	const CUnit* owner = U(u);
	if (!owner || owner->isDead) {
		if (u < 0 || u >= static_cast<int>(focus.size())) return;
		t = -1;
	}
	const CUnit* target = U(t);
	if (!target || target->isDead) t = -1;
	Grow(u);
	focus[u] = t;
	if (t >= 0) focusUnits.Insert(u); else focusUnits.Erase(u);
}

void InflightImpl(int t, double d) {
	if (t < 0)
		return;
	Grow(t);
	inflight[t] = d;
}

const Gun* GunOf(int u, int n) {
	if (u < 0 || u >= (int)guns.size())
		return nullptr;
	for (const Gun& g: guns[u]) {
		if (g.n == n)
			return &g;
	}
	return nullptr;
}

int InitL(lua_State* L) {
	const int m = luaL_checkint(L, 1);
	ReadRules(L, 2);
	luaL_checktype(L, 5, LUA_TTABLE);
	luaL_checktype(L, 6, LUA_TTABLE);
	InitImpl(0, inset, skipFrames, overkill);
	for (lua_pushnil(L); lua_next(L, 5) != 0; lua_pop(L, 1)) {
		const int id = lua_tointeger(L, -2);
		if (id < 0 || id >= (int)wdefs.size() || !lua_istable(L, -1))
			continue;
		const int t = lua_gettop(L);
		WDef& w = wdefs[id];
		w.used = true;
		w.scan = std::max(1, (int)GetNumField(L, t, "scan", 1));
		w.notice = std::max(0, (int)GetNumField(L, t, "notice", 0));
		w.track = GetNumField(L, t, "track", 1.0);
		w.rangeMin = GetNumField(L, t, "range_min", 0.0);
		w.retarget = GetBoolField(L, t, "retarget");
		w.direct = GetBoolField(L, t, "direct");
		w.arc = (int)GetNumField(L, t, "arc", 0);   // KT1 hook: HIT-LOF
		w.air = GetBoolField(L, t, "air");
		w.surface = GetBoolField(L, t, "surface");
		w.under = GetBoolField(L, t, "under");
		w.seafloor = GetBoolField(L, t, "seafloor");
		w.above = GetBoolField(L, t, "above");
		w.below = GetBoolField(L, t, "below");
		w.noGround = GetBoolField(L, t, "noGround");
	}
	for (lua_pushnil(L); lua_next(L, 6) != 0; lua_pop(L, 1)) {
		const int id = lua_tointeger(L, -2);
		if (id < 0 || id >= (int)ranks.size() || !lua_istable(L, -1))
			continue;
		for (lua_pushnil(L); lua_next(L, -2) != 0; lua_pop(L, 1))
			SetRankImpl(id, lua_tointeger(L, -2), lua_tointeger(L, -1));
	}
	mode = m;
	return 0;
}

// Spring.SupComTgtAdd(unitID, weaponNum (1-based), weaponDefID, firstScanFrame)
int Add(lua_State* L) {
	AddImpl(luaL_checkint(L, 1), luaL_checkint(L, 2) - 1, luaL_checkint(L, 3), luaL_checkint(L, 4));
	return 0;
}

// port 06-069 (PARITY:faf-re UnitWeapon SetTargetingPriorities): Spring.SupComTgtSetGunRanks(unitID, weaponNum (1-based),
// {[unitDefID] = rank, ...} or nil, frame). A table replaces that gun's ranks (1 the first; 0 or missing: not a target);
// nil puts the weapon def's ranks back. The old target is dropped and the gun scans again at the frame.
int SetGunRanks(lua_State* L) {
	const int uid = luaL_checkint(L, 1), n = luaL_checkint(L, 2) - 1, f = luaL_checkint(L, 4);
	const CUnit* u = U(uid);
	if (u == nullptr || n < 0 || n >= (int)u->weapons.size() || GunOf(uid, n) == nullptr) return 0;
	if (!lua_istable(L, 3) && !lua_isnil(L, 3)) return 0;
	for (Gun& g: guns[uid]) {
		if (g.n != n) continue;
		g.own.clear();
		if (lua_istable(L, 3)) {
			g.own.assign(ranks[g.wd].size(), 0);
			for (lua_pushnil(L); lua_next(L, 3) != 0; lua_pop(L, 1)) {
				const int ud = lua_tointeger(L, -2);
				if (ud < 0 || ud > 65535) continue;
				if ((int)g.own.size() <= ud) g.own.resize(ud + 1, 0);
				g.own[ud] = (unsigned char)std::clamp((int)lua_tointeger(L, -1), 0, 255);
			}
			if (g.own.empty()) g.own.push_back(0);   // an empty table: nothing is a target (keeps it apart from "def ranks")
		}
		g.target = -1;
		g.misses = 0;
		g.noticing = false;
		g.nextScan = f;
		if (g.n >= 0 && g.n < (int)u->weapons.size()) u->weapons[g.n]->DropCurrentTarget();
	}
	// the unit's own internal attack order (the idle search's) would hand the old target back at the weapon's next slow update
	// (CWeapon::SlowUpdate: the owner's target has priority): end it. A player's order stays.
	if (CUnit* mu = unitHandler.GetUnit(uid); mu != nullptr && mu->commandAI != nullptr && mu->curTarget.type == Target_Unit && !mu->curTarget.isUserTarget) {   // KT1 lint: allow direct-write the unit's internal order is ours to end
		const CCommandQueue& q = mu->commandAI->commandQue;
		if (!q.empty() && q.front().GetID() == CMD_ATTACK && q.front().IsInternalOrder())
			mu->commandAI->FinishCommand();
		mu->DropCurrentAttackTarget();
	}
	Wake(uid, f);
	return 0;
}

// Spring.SupComTgtWake(unitID, frame)
int WakeL(lua_State* L) { Wake(luaL_checkint(L, 1), luaL_checkint(L, 2)); return 0; }

// Spring.SupComTgtDestroyed(unitID, nextFrame)
int Destroyed(lua_State* L) {
	DestroyedImpl(luaL_checkint(L, 1), luaL_checkint(L, 2));
	return 0;
}

// Spring.SupComTgtFireState(unitID, frame): a fire-state order makes the unit's guns look at once
int FireState(lua_State* L) {
	FireStateImpl(luaL_checkint(L, 1), luaL_checkint(L, 2));
	return 0;
}

// Spring.SupComTgtFocus(unitID, targetID | nil)
int Focus(lua_State* L) {
	FocusImpl(luaL_checkint(L, 1), lua_isnumber(L, 2)? lua_tointeger(L, 2): -1);
	return 0;
}

// Spring.SupComTgtInflight(targetID, damage | nil)
int Inflight(lua_State* L) {
	InflightImpl(luaL_checkint(L, 1), lua_isnumber(L, 2)? lua_tonumber(L, 2): 0.0);
	return 0;
}

// Spring.SupComTgtGet(unitID, weaponNum (1-based)) -> targetID | nil
int Get(lua_State* L) {
	const int u = luaL_checkint(L, 1);
	const int n = luaL_checkint(L, 2) - 1;
	if (u < 0 || u >= (int)guns.size())
		return 0;
	for (const Gun& g: guns[u]) {
		if (g.n == n && g.target >= 0) {
			lua_pushnumber(L, g.target);
			return 1;
		}
	}
	return 0;
}

// Spring.SupComTgtStats() -> scans, candidates, holds since the last call
int StatsL(lua_State* L) {
	lua_pushnumber(L, stScans);
	lua_pushnumber(L, stCand);
	lua_pushnumber(L, stHolds);
	stScans = stCand = stHolds = 0;
	return 3;
}

} // namespace

// The native API (LUA-FREE S19): the same operations as the Spring.SupComTgt* calls, for the KT1 Targeting rule. A value
// the Lua passed as a Lua number (float) must be passed as that float here, or the step differs from the Lua-fed one.
void SupComTargeting::Init(int m, double insetElmos, int skipSteps, bool over) { InitImpl(m, insetElmos, skipSteps, over); }
void SupComTargeting::SetRules(double insetElmos, int skipSteps, bool over) { inset = insetElmos; skipFrames = skipSteps; overkill = over; }
void SupComTargeting::SetWeapon(int wd, const WeaponRules& r) {
	if (wd < 0 || wd >= (int)wdefs.size())
		return;
	WDef& w = wdefs[wd];
	w.used = true;
	w.scan = std::max(1, r.scan);
	w.notice = std::max(0, r.notice);
	w.track = r.track; w.rangeMin = r.rangeMin;
	w.retarget = r.retarget; w.direct = r.direct;
	w.arc = r.arc;   // KT1 hook: HIT-LOF
	w.air = r.air; w.surface = r.surface; w.under = r.under; w.seafloor = r.seafloor;
	w.above = r.above; w.below = r.below; w.noGround = r.noGround;
}
void SupComTargeting::SetRank(int wd, int ud, int rank) { SetRankImpl(wd, ud, rank); }
void SupComTargeting::AddGun(int u, int n0, int wd, int firstScan) { AddImpl(u, n0, wd, firstScan); }
void SupComTargeting::WakeUnit(int u, int frame) { Wake(u, frame); }
void SupComTargeting::UnitGone(int u, int nextFrame) { DestroyedImpl(u, nextFrame); }
void SupComTargeting::FireStateChanged(int u, int frame) { FireStateImpl(u, frame); }
void SupComTargeting::SetFocus(int u, int t) { FocusImpl(u, t); }
void SupComTargeting::SetInflight(int t, double damage) { InflightImpl(t, damage); }
void SupComTargeting::SetSnipeRank(int ud, int rk) {
	if (ud < 0 || ud > 65535) return;
	if ((int)snipeRank.size() <= ud) snipeRank.resize(ud + 1, 0);
	snipeRank[ud] = (unsigned char)std::clamp(rk, 0, 255);
}
void SupComTargeting::SetPriorities(int uid, int mode, int f) {
	const CUnit* u = U(uid);
	if (u == nullptr || uid < 0 || uid >= (int)guns.size()) return;
	bool sniper = false;   // the original's SNIPEMODE units keep COMMAND on the list
	for (const CWeapon* w: u->weapons) sniper = sniper || SniperMode(w) >= 0;
	const int s = (mode == 0) ? 0 : (sniper ? 2 : 1);
	for (Gun& g: guns[uid]) {
		if (g.snipe == s) continue;
		g.snipe = s;
		g.misses = 0;
		g.target = -1;   // the original's ResetTarget
		g.noticing = false;
		g.nextScan = f;
		if (g.n >= 0 && g.n < (int)u->weapons.size()) u->weapons[g.n]->DropCurrentTarget();
	}
	Wake(uid, f);
}
void SupComTargeting::SetClassMask(int ud, unsigned mask) {
	if (ud < 0 || ud > 65535) return;
	if ((int)classMask.size() <= ud) classMask.resize(ud + 1, 0);
	classMask[ud] = (unsigned short)mask;
}
bool SupComTargeting::IsWall(const CUnit* t) { return !KT1::Core::Targeting::WallOpen(ClassMaskOf(t->unitDef->id), 0); }
unsigned SupComTargeting::ClassMaskOf(int ud) { return (ud >= 0 && ud < (int)classMask.size()) ? classMask[ud] : 0u; }
void SupComTargeting::SetPreferred(int uid, int cls, int f) {
	const CUnit* u = U(uid);
	if (u == nullptr || uid < 0 || uid >= (int)guns.size()) return;
	if (cls < 0 || cls >= (int)KT1::Core::Targeting::PREFERRED_CLASS_COUNT) cls = 0;
	for (Gun& g: guns[uid]) {
		if (g.pref == cls) continue;
		g.pref = cls;
		g.misses = 0;
		g.target = -1;   // as SetPriorities: the old target is dropped, the next scan picks by the new order
		g.noticing = false;
		g.nextScan = f;
		if (g.n >= 0 && g.n < (int)u->weapons.size()) u->weapons[g.n]->DropCurrentTarget();
	}
	Wake(uid, f);
}
int SupComTargeting::PreferredOf(int uid) {
	if (uid < 0 || uid >= (int)guns.size() || guns[uid].empty()) return 0;
	return guns[uid].front().pref;
}
int SupComTargeting::PrioritiesOf(int uid) {
	if (uid < 0 || uid >= (int)guns.size() || guns[uid].empty()) return -1;
	return guns[uid].front().snipe > 0 ? 1 : 0;
}
void SupComTargeting::ShotLanded(int owner, int n0, int hit, int f) {
	// port 06-063 counts the misses; port 06-066: past the limit the target is blacklisted for the gun and dropped
	Gun* g = const_cast<Gun*>(GunOf(owner, n0));
	const CUnit* u = U(owner);
	if (g == nullptr || u == nullptr) return;
	// a dome's stop comes as SHOT_STOPPED (ShieldsWorld.cpp DeleteShot). A personal shield has no collision of its own (lua/shield.lua): a
	// shot on another unit that wears one is a miss like any other. PARITY:faf-re projectile/Projectile.cpp:1131-1147
	CWeapon* wp = (n0 >= 0 && n0 < (int)u->weapons.size())? u->weapons[n0]: nullptr;
	// an ordered target in reach is not g->target (Visit, `over`): the weapon has it from the unit
	const SWeaponTarget& byUnit = u->curTarget;
	const bool ordered = g->target < 0 && wp != nullptr && byUnit.type == Target_Unit && byUnit.unit != nullptr && byUnit.isUserTarget
		&& wp->GetCurrentTarget().type == Target_Unit && wp->GetCurrentTarget().unit == byUnit.unit;
	const int target = ordered? byUnit.unit->id: g->target;
	if (target != g->counted) { g->misses = 0; g->counted = target; }
	if (KT1::Core::Targeting::ClearsMisses(hit, target)) { g->misses = 0; return; }
	const CUnit* t = U(target);
	if (t == nullptr || Body(t)->unitDef->canfly || u->speed.SqLength() > STILL_SQ || Body(t)->speed.SqLength() > STILL_SQ) return;
	if (ordered && !KT1::Core::Targeting::DropsOrdered(n0, u->moveDef != nullptr || u->unitDef->canfly)) return;
	if (!KT1::Core::Targeting::CountMiss(g->misses)) {
		// PARITY:faf-re CAcquireTargetTask.cpp:777-802: up to the limit a miss only moves its aim to another spot of the target
		if (wp != nullptr && wp->GetCurrentTarget().type == Target_Unit && wp->GetCurrentTarget().unit == t) wp->KT1PickAimSpot();
		return;
	}
	KT1::Core::Targeting::BlacklistAdd(g->black, target);
	if (ordered) {   // off it until the gun's next look: the weapon keeps the target, for the unit hands it back at once, and holds its fire
		wp->reloadStatus = std::max(wp->reloadStatus, KT1::Core::Targeting::NextLook(f, owner, wdefs[g->wd].scan));
		return;
	}
	g->target = -1;
	g->nextScan = f;
	if (wp != nullptr) wp->DropCurrentTarget();
}
bool SupComTargeting::TargetExempt(int unitID, int targetID) {
	const CUnit* u = U(unitID);
	const CUnit* t = U(targetID);
	return u == nullptr || t == nullptr || t->IsNeutral() || Exempt(u, t);   // a false contact is neutral here: no attack-move stops for one (IN2)
}

bool SupComTargeting::OpenToPick(int unitID, int targetID) {
	const CUnit* u = U(unitID);
	const CUnit* t = U(targetID);
	return u != nullptr && t != nullptr && Open(t) && !IsWall(t) && KT1::MatchStartApi::NoRushOf(u->team).Contains(t->pos.x, t->pos.z);
}

int SupComTargeting::TargetOf(int u, int n0) { const Gun* g = GunOf(u, n0); return (g != nullptr)? g->target: -1; }
int SupComTargeting::NextScanOf(int u, int n0) { const Gun* g = GunOf(u, n0); return (g != nullptr)? g->nextScan: -1; }
void SupComTargeting::Stats(int& scans, int& candidates, int& holds) {
	scans = stScans; candidates = stCand; holds = stHolds;
	stScans = stCand = stHolds = 0;
}

void SupComTargeting::Update(int f)
{
	SCOPED_SPECIAL_TIMER("Sim::SupComTargeting");
	if (mode == 0)
		return;
	todo.clear();
	KT1::Core::Targeting::TakeDue(f, due, nextVisit, todo);
	// as the Lua: focus units are added unless their next visit is this frame (the due list cleared those it took, so a unit in
	// both is visited twice, as in cmb_targeting.lua)
	for (int u: focusUnits) {
		if (nextVisit[u] != f && !guns[u].empty())
			todo.push_back(u);
	}
	std::stable_sort(todo.begin(), todo.end());
	VisitAll(f);
	for (int u: deadNow)
		deadFlag[u] = 0;
	deadNow.clear();
	constexpr int REPORT_EVERY = 10 * GAME_SPEED;   // DESIGN: a test's line
	if (ScanCheck() && f % REPORT_EVERY == 0)
		LOG("[TgtScan] f=%d %s: %d of %d scans differ", f, (stDiffer == 0)? "all the same": "DIFFERENT", stDiffer, stChecked);
}

bool SupComTargeting::OwnsAutoTarget(const CWeapon* w)
{
	if (mode != 1 || w == nullptr || w->owner == nullptr)
		return false;
	const int u = w->owner->id;
	if (u < 0 || u >= (int)guns.size())
		return false;
	for (const Gun& g: guns[u]) {
		if (g.n == w->weaponNum)
			return true;
	}
	return false;
}

bool SupComTargeting::GunIdle(const CWeapon* w)
{
	if (mode != 1 || w == nullptr || w->owner == nullptr)
		return false;
	const int u = w->owner->id;
	if (u < 0 || u >= (int)guns.size())
		return false;
	for (const Gun& g: guns[u]) {
		if (g.n == w->weaponNum)
			return (g.target < 0);
	}
	return false;
}

bool SupComTargeting::LossUnseen(const CWeapon* w, bool muzzleCharge)
{
	if (mode != 1 || w == nullptr || w->owner == nullptr)
		return false;
	const Gun* g = GunOf(w->owner->id, w->weaponNum);
	return g != nullptr && KT1::Core::Targeting::LossUnseen(*g, gs->frameNum, muzzleCharge);
}

int SupComTargeting::GunTarget(const CWeapon* w)
{
	if (mode != 1 || w == nullptr || w->owner == nullptr)
		return -2;
	const int u = w->owner->id;
	if (u < 0 || u >= (int)guns.size())
		return -2;
	for (const Gun& g: guns[u]) {
		if (g.n == w->weaponNum)
			return g.target;
	}
	return -2;
}

// Spring.SupComTgtProf(begin): the A/B section timer for the Lua side (synced Lua has no clock): true starts, false adds the
// elapsed time to the "Lua::SupComTargeting" profiler timer. Timing only, never read by the sim.
static spring_time profStart;
static int Prof(lua_State* L)
{
	static TimerNameRegistrar tnr("Lua::SupComTargeting");
	if (lua_toboolean(L, 1)) {
		profStart = spring_gettime();
	} else {
		const spring_time now = spring_gettime();
		CTimeProfiler::GetInstance().AddTime(hashString("Lua::SupComTargeting"), profStart, now - profStart, false, true);
	}
	return 0;
}

void SupComTargeting::PushSyncedCtrl(lua_State* L)
{
	LuaPushRawNamedCFunc(L, "SupComTgtInit", InitL);
	LuaPushRawNamedCFunc(L, "SupComTgtRules", Rules);
	LuaPushRawNamedCFunc(L, "SupComTgtAdd", Add);
	LuaPushRawNamedCFunc(L, "SupComTgtWake", WakeL);
	LuaPushRawNamedCFunc(L, "SupComTgtDestroyed", Destroyed);
	LuaPushRawNamedCFunc(L, "SupComTgtFireState", FireState);
	LuaPushRawNamedCFunc(L, "SupComTgtSetGunRanks", SetGunRanks);
	LuaPushRawNamedCFunc(L, "SupComTgtFocus", Focus);
	LuaPushRawNamedCFunc(L, "SupComTgtInflight", Inflight);
	LuaPushRawNamedCFunc(L, "SupComTgtGet", Get);
	LuaPushRawNamedCFunc(L, "SupComTgtStats", StatsL);
	LuaPushRawNamedCFunc(L, "SupComTgtProf", Prof);
}

namespace {
namespace SIO = HAPFS::StateIO;   // qualified: the file's own Lua Get(lua_State*) would win an unqualified lookup
constexpr std::uint32_t TARGETING_STATE_VERSION = 10;   // 10: Gun.since, CO18; 9: Gun.counted, pr-combat-03; 8: WDef.arc, HIT-LOF; 7: Gun.black, 06-066
constexpr std::uint32_t TARGETING_STATE_VERSION_MIN = 8;   // DESIGN: the oldest read: a save of batch 1235, without Gun.counted

void PutGun(std::ostream& os, const Gun& g) {
	SIO::Put(os, g.n); SIO::Put(os, g.wd); SIO::Put(os, g.target); SIO::Put(os, g.nextScan); SIO::Put(os, g.nextBetter); SIO::Put(os, g.reg);
	SIO::Put(os, g.groundOff); SIO::Put(os, g.avoid0); SIO::PutVec(os, g.skip); SIO::Put(os, g.hasSkip); SIO::Put(os, g.skipEnd); SIO::Put(os, g.noticing); SIO::Put(os, g.misses); SIO::Put(os, g.counted); SIO::Put(os, g.since); SIO::Put(os, g.snipe); SIO::Put(os, g.pref); SIO::PutVec(os, g.own); SIO::PutVec(os, g.black);
}
void GetGun(std::istream& is, Gun& g, std::uint32_t version) {
	SIO::Get(is, g.n); SIO::Get(is, g.wd); SIO::Get(is, g.target); SIO::Get(is, g.nextScan); SIO::Get(is, g.nextBetter); SIO::Get(is, g.reg);
	SIO::Get(is, g.groundOff); SIO::Get(is, g.avoid0); SIO::GetVec(is, g.skip); SIO::Get(is, g.hasSkip); SIO::Get(is, g.skipEnd); SIO::Get(is, g.noticing); SIO::Get(is, g.misses); if (version >= 9) SIO::Get(is, g.counted); if (version >= 10) SIO::Get(is, g.since); SIO::Get(is, g.snipe); SIO::Get(is, g.pref); SIO::GetVec(is, g.own); SIO::GetVec(is, g.black);
}
void PutWDef(std::ostream& os, const WDef& w) {
	SIO::Put(os, w.used); SIO::Put(os, w.scan); SIO::Put(os, w.notice); SIO::Put(os, w.track); SIO::Put(os, w.retarget); SIO::Put(os, w.direct); SIO::Put(os, w.rangeMin); SIO::Put(os, w.arc);
	SIO::Put(os, w.air); SIO::Put(os, w.surface); SIO::Put(os, w.under); SIO::Put(os, w.seafloor); SIO::Put(os, w.above); SIO::Put(os, w.below); SIO::Put(os, w.noGround);
}
void GetWDef(std::istream& is, WDef& w) {
	SIO::Get(is, w.used); SIO::Get(is, w.scan); SIO::Get(is, w.notice); SIO::Get(is, w.track); SIO::Get(is, w.retarget); SIO::Get(is, w.direct); SIO::Get(is, w.rangeMin); SIO::Get(is, w.arc);
	SIO::Get(is, w.air); SIO::Get(is, w.surface); SIO::Get(is, w.under); SIO::Get(is, w.seafloor); SIO::Get(is, w.above); SIO::Get(is, w.below); SIO::Get(is, w.noGround);
}
// a count read from a save: refused above the limit (a corrupt save stops with a content error, not an allocation failure)
std::uint64_t Count(std::istream& is, std::uint64_t limit) {
	std::uint64_t n = 0;
	HAPFS::StateIO::Get(is, n);
	if (n > limit)
		throw content_error("[SupComTargeting] save game targeting state count out of range");
	return n;
}
} // namespace

void SupComTargeting::SaveState(std::ostream& os)
{
	SIO::Put(os, TARGETING_STATE_VERSION);
	SIO::Put(os, mode); SIO::Put(os, inset); SIO::Put(os, skipFrames); SIO::Put(os, overkill);
	SIO::Put(os, std::uint64_t(wdefs.size()));
	for (const WDef& w: wdefs) PutWDef(os, w);   // field by field: no padding bytes in the save
	SIO::Put(os, std::uint64_t(ranks.size()));
	for (const auto& r: ranks) SIO::PutVec(os, r);
	SIO::PutVec(os, snipeRank);
	SIO::PutVec(os, classMask);
	SIO::Put(os, std::uint64_t(guns.size()));
	for (const auto& list: guns) {
		SIO::Put(os, std::uint64_t(list.size()));
		for (const Gun& g: list) PutGun(os, g);
	}
	SIO::PutVec(os, nextVisit);
	SIO::Put(os, std::uint64_t(due.size()));
	for (const auto& d: due) { SIO::Put(os, d.first); SIO::PutVec(os, d.second); }
	SIO::Put(os, std::uint64_t(shooters.size()));
	for (const auto& s: shooters) SIO::PutVec(os, s);
	SIO::PutVec(os, focus);
	const std::vector<int> fu(focusUnits.begin(), focusUnits.end());
	SIO::PutVec(os, fu);
	SIO::PutVec(os, inflight);
	SIO::PutVec(os, deadNow);
	SIO::PutVec(os, deadFlag);
}

void SupComTargeting::LoadState(std::istream& is)
{
	std::uint32_t version = 0;
	SIO::Get(is, version);
	if (version < TARGETING_STATE_VERSION_MIN || version > TARGETING_STATE_VERSION)
		throw content_error("[SupComTargeting] save game has targeting state version " + std::to_string(version));
	Reset();
	SIO::Get(is, mode); SIO::Get(is, inset); SIO::Get(is, skipFrames); SIO::Get(is, overkill);
	const std::uint64_t maxDefs = std::uint64_t(weaponDefHandler->NumWeaponDefs()) + 1;
	const std::uint64_t maxUnits = std::max<std::uint64_t>(1, unitHandler.MaxUnits());
	std::uint64_t n = Count(is, maxDefs);
	wdefs.assign(n, WDef());
	for (WDef& w: wdefs) GetWDef(is, w);
	n = Count(is, maxDefs);
	ranks.assign(n, {});
	for (auto& r: ranks) SIO::GetVec(is, r);
	SIO::GetVec(is, snipeRank);
	SIO::GetVec(is, classMask);
	n = Count(is, maxUnits);
	guns.assign(n, {});
	for (auto& list: guns) {
		list.resize(Count(is, MAX_WEAPONS_PER_UNIT));
		for (Gun& g: list) {
			GetGun(is, g, version);
			if (g.wd < 0 || g.wd >= (int)wdefs.size())
				throw content_error("[SupComTargeting] save game gun with an unknown weapon def");
		}
	}
	SIO::GetVec(is, nextVisit);
	n = Count(is, maxUnits * 64);   // DESIGN: frames in the due wheel; far above any real count
	due.clear();
	for (std::uint64_t i = 0; i < n; i++) {
		int f = 0;
		SIO::Get(is, f);
		SIO::GetVec(is, due[f]);
	}
	n = Count(is, maxUnits);
	shooters.assign(n, {});
	for (auto& s: shooters) SIO::GetVec(is, s);
	SIO::GetVec(is, focus);
	std::vector<int> fu;
	SIO::GetVec(is, fu);
	focusUnits.Clear();
	for (const int id: fu) focusUnits.Insert(id);
	SIO::GetVec(is, inflight);
	SIO::GetVec(is, deadNow);
	SIO::GetVec(is, deadFlag);
	if (nextVisit.size() != guns.size() || shooters.size() != guns.size() || focus.size() != guns.size()
		|| inflight.size() != guns.size() || deadFlag.size() != guns.size() || ranks.size() != wdefs.size())
		throw content_error("[SupComTargeting] save game targeting state sizes disagree");
	const auto invalid = [](int id) { return id < 0 || static_cast<size_t>(id) >= guns.size(); };
	if (std::any_of(focusUnits.begin(), focusUnits.end(), invalid) || std::any_of(deadNow.begin(), deadNow.end(), invalid))
		throw content_error("[SupComTargeting] save game unit reference out of range");
}
