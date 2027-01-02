/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Commander: the rule class, shared by its files (KT1Commander.cpp says what it does).

#ifndef KT1_RULES_COMMANDER_RULE_H
#define KT1_RULES_COMMANDER_RULE_H

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/Commander/Carrier.h"
#include "Game/KT1/Core/Commander/CommanderState.h"
#include "Game/KT1/Core/Commander/Flight.h"
#include "Game/KT1/Host/Snapshot.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

class Commander : public Rule {
public:
	Commander();
	void LoadConfig(const LuaTable& t) override;
	void Start() override;
	// the places of unit_cmd_core, unit_cmd_death, unit_cmd_move and unit_cmd_shot among the gadgets
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	bool PassShot(const std::string& name, bool made, int projectile, int owner, int weapon) override;
	bool PassBlow(const std::string& name, Blow& blow) override;
	bool PassBlast(const std::string& name, int weapon, const float (&at)[3], int owner, int projectile) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	bool PlayerMessage(const std::string& msg, int player) override;
	void PushLua(lua_State* L) override;
	uint32_t MinLoadVersion() const override { return Core::Commander::SAVE_VERSION; }   // the state alone
	uint32_t SaveVersion() const override { return Core::Commander::RULE_SAVE_VERSION; }   // the state, controlFrame, the shooters, the drains
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Commander* Find();   // the running rule, else nullptr

	// the core (unit_cmd_core)
	void Created(int32_t unit);
	void Destroyed(int32_t unit);
	bool Allow(int32_t unit, int32_t cmd, bool player);                        // false: refused while hidden
	void BaseStores(int32_t team);
	void Frame(int32_t f, float incomeTick, float extraMass, float extraEnergy);   // incomeTick: energy a booked settle gives a command unit
	// short moves (unit_cmd_move)
	bool MoveAllow(int32_t unit, int32_t cmd, const std::vector<float>& params, bool shift);
	void MoveFrame(int32_t f);
	// the special shot (unit_cmd_shot)
	bool ShotAllow(int32_t unit, int32_t team);
	bool ShotShort(const CUnit& u, int32_t weapon) const;   // the special shot's weapon, with too little energy stored
	void ShotCreated(int32_t projectile, int32_t owner);
	void ShotGone(int32_t projectile);
	void Impact(int32_t projectile, const float (&p)[3], int32_t attacker, int32_t weapon = Doors::NO_UNIT);   // weapon: a deputy's own shot
	// the shot of a unit: its own overcharge weapon (customParams cmd_shot = 1; a deputy's, the Hadean Commander's), else the Commander's shared one; nullptr: none
	const Core::Commander::Shot* ShotOfDef(int32_t def) const;
	bool ShotOpen(const CUnit& u) const;        // a Commander's always; a deputy's while the upgrade that brings the weapon is fitted
	bool IsShotWeapon(int32_t weapon) const { return weapon == static_cast<int32_t>(state.values.shot.weapon) || shots.count(weapon) != 0; }
	void ShotFrame(int32_t f);
	void ShotForget(int32_t unit);
	void ShooterGone(int32_t unit);             // removed without dying: it stops counting as a shooter at once
	static constexpr int32_t SHOT_AUTO = 39100;   // DESIGN (unit_cmd_shot.lua): the toggle's command
	void SetAuto(int32_t unit, bool on);
	// the death blast (unit_cmd_death)
	void Died(int32_t unit);

	void GameFrame(int frame) override;   // test only: port leaf 13-092 (mod option kt1_portleavestest)
	bool portLeavesDone = false;

	Core::Commander::State state;
	Core::Commander::Shooters shooters;   // who fired the special shots in the air
	Core::Commander::Drains drains;       // landed shells whose energy is not yet paid
	uint32_t consumer = 0;                // of the economy, for them
	void PayDrains();                     // each step: asks what is owed
	void Paid(const Core::Commander::Drain& d);
	static void Granted(void* self, const SimContext&, int unit, uint32_t tag, float share);
	// Match clock epoch (plan item 5): the frame every start commander became controllable; NONE while one still arrives.
	// Published as game param mch_control_frame (-1 while pending); the HUD clock counts from it.
	int32_t controlFrame = Core::Commander::NONE;
	bool takes = false;               // a development gadget takes the notes
	bool playerOrder = false;         // an order from a player's message
	std::vector<Doors::Note> notes;   // for a development gadget: "impact" frame, E, split, wanted, damage, cost, ground; "death" unit, def, team, ally, x, y, z, hits

	struct Track { std::string piece; int axis = 0; bool turn = true; std::vector<Core::Commander::Key> keys; };
	struct Clip { float seconds = 0; std::vector<Track> tracks; };
	struct Ship {                     // a dropship def's customParams and its clips: rebuilt at load, not saved
		float descend = 0, height = 0, open = 0, hold = 0, climb = 0, gone = 0, seconds = 0;
		float footX = 0, footZ = 0, away = 0;   // the open ramp's foot (model elmos, +x left, +z forward); the walk on from it
		float inside = 0;                 // how far behind the ramp's hinge the commander stands, so that the shut doors clear it
		std::string race;                 // the last letter of its name: its engines' sounds
		std::string bayPiece;             // the piece whose bind position is the top of the ramp (the bay)
		float doorLead = 0, doorRest = 0;  // of cargo: when its first piece begins to open, and when the last one is open, seconds
		Clip landing, cargo, takeoff;     // Landing over the descent, CargoBay from touchdown, Takeoff from liftoff
	};
	std::map<int32_t, Ship> ships;
	std::map<int32_t, Core::Commander::Shot> shots;   // [weapon def] the deputies' overcharges: rebuilt at load, not saved
	std::map<int32_t, int32_t> shotDefs;              // [unit def] its weapon def in shots
	bool IsShip(int32_t def) const { return ships.count(def) != 0; }
	bool Untouchable(int32_t def) const { return def == static_cast<int32_t>(state.values.arrival.podDef) || IsShip(def); }   // the pod and the dropships never take damage

private:
	void BuildDefs();
	void LoadShip(int32_t def);
	void HideArriving(CUnit& u, bool hidden) const;
	bool StartShip(int32_t unit, Core::Commander::Unit& c);
	void StepShip(int32_t unit, Core::Commander::Unit& c, int32_t age);
	void StepLong(int32_t unit, Core::Commander::Unit& c, int32_t age);                     // the long arrival's ship
	float FlyIn(CUnit& ship, const Core::Commander::Unit& c, const Ship& s, int32_t age, float height);
	void Ride(int32_t unit, const Core::Commander::Unit& c, int32_t age, float up);         // in the open bay until touchdown; up: elmos over the landing place
	static Core::Commander::Ramp RampOf(const CUnit& ship, const Ship& s);
	std::map<int32_t, Core::Commander::Flight> flights;   // by ship: made when asked, not saved
	void WalkOut(int32_t unit, Core::Commander::Unit& c, int32_t age, int32_t out, int32_t release, float top, float inside);   // top: the bay floor, elmos up (0: on the ground), level for `inside` elmos
	void ReadLong();                  // the long arrival, when the match asks for it
	bool LongArrival() const { return longPlan.has_value(); }
	void ShowCarrier(const CUnit& ship, const Core::Commander::Unit& c, const Ship& s, int32_t age, float height);   // for the renderer, and its sounds
	Snapshot<Core::Commander::Carrier> carriers;   // by team, or any free place; display only
	int32_t carrierCount = 0;
	Core::Commander::ShipPlan PlanOf(const Ship& s) const;
	void PublishControl() const;
	void UpdateControl(int32_t f);
	std::vector<float> list;          // the values, in their structs' order
	std::vector<float> beats;         // config arrival_full: the long arrival's beats, seconds
	std::optional<Core::Commander::LongPlan> longPlan;   // from the beats and the mod option arrival_full at load, not saved; none: the short arrival
	std::map<std::string, float> deathScale;
	float regen = 0, incomeTick = 0;
	bool FillsStores(int32_t unit, int32_t team) const;   // false: another start commander of a common army fills it
	void Step(int32_t unit, Core::Commander::Unit& c, int32_t f, float incomeTick, float extraMass, float extraEnergy);
	void StartPod(int32_t unit, Core::Commander::Unit& c);
	void EndArrival(int32_t unit, Core::Commander::Unit& c, int32_t f);
	int32_t NearestInReach(const CUnit& u, int32_t team, float range) const;
	void Log(const char* format, ...) __attribute__((format(printf, 2, 3)));   // DESIGN: the arguments' places
	bool passing = false;             // inside a stop of its own; not kept between calls
};

} // namespace KT1

#endif
