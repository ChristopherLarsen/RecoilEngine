/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Carry: the rule class, shared by its files (KT1Carry.cpp says what it does).

#ifndef KT1_RULES_CARRY_RULE_H
#define KT1_RULES_CARRY_RULE_H

#include "System/float3.h"
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Carry/Attachment.h"
#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"

class CUnit;
struct UnitDef;

namespace KT1 {

class Carry : public Rule {
public:
	using State = Core::Carry::State;
	using Def = Core::Carry::Def;
	struct OrderIn { int32_t unit, def, team, id; std::vector<float> params; bool shift; bool player = false; };
	enum class Allow { Yes, No, Refuse };   // Refuse: with the order's reason

	Carry();
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
	void Start() override;
	// spc_staging.lua's and spc_cargo.lua's places among the gadgets
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	bool PassBlow(const std::string& name, Blow& blow) override;
	bool PassHit(const std::string& name, const Blow& hit) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	bool PassHears(const std::string& name, const OrderAsk& order) override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Carry::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::Carry::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static const char* MoveKey(size_t k);   // the move type value's name
	static Carry* Find();   // the running rule, else nullptr
	int32_t SizeClass(int32_t unitDefId) const { return state.Of(unitDefId).size; }   // 0 small, 1 medium, 2 large, -1 none
	// A13 13-069: where a boarding cargo stands this frame, between its boarding spot and `attach`; false when it is not gliding
	bool GlideAt(int32_t c, float3& attach) const;
	bool LiftActive(int32_t c, int32_t hostDef) const {
		if (!boarding.contains(c)) return false;
		const auto& d = state.Of(hostDef);
		return d.hasSlots && !d.storage.has_value() && !d.padSlots.has_value();
	}

	// CarryCargo.cpp: spc_cargo.lua
	Core::Cargo::Transport View(const CUnit& t) const;
	bool FitsCargo(const CUnit& t, const CUnit& c) const;
	bool CommandBarred(const CUnit& t, const CUnit& c) const;   // port 13-091
	static bool CommandBarred(const UnitDef& t, const UnitDef& c);   // port 13-091, by def
	void GameFrame(int frame) override;   // test only: port leaf 13-091 (mod option kt1_portleavestest)
	bool portLeavesDone = false;
	void SelectLoad(int32_t t, const std::vector<int32_t>& cands, std::vector<int32_t>& taken, std::vector<int32_t>& left) const;
	bool Full(const CUnit& t) const;
	void NoteRefused(int32_t t, int32_t n, bool add);
	void Loaded(int32_t c, int32_t cDef, int32_t t);
	void Unloaded(int32_t c, int32_t t);
	void Store(int32_t c, int32_t a);
	int32_t Release(int32_t c);
	void Pend(int32_t c, int32_t a, bool dock = false);
	void CancelLandings(int32_t c);
	bool IsCarrier(int32_t c) const;
	static bool DeckShut(const CUnit& platform);
	void RaiseDeck(int32_t carrier);   // a launch or load order brings a dived carrier up
	float FreePlaces(int32_t c) const;
	float LandingRoom(int32_t c, bool countPending) const;   // unfinished builds reserve slots from their first frame
	bool AllowCargoOrder(const OrderIn& o);
	bool AllowLoad(int32_t t, int32_t c);
	// DS-000257: the unit kinds a transport, carrier or pad takes, and the cargo's own load order onto it
	Core::Carry::ClassFacts ClassOf(int32_t tDef, int32_t cDef) const;
	bool TakesClass(int32_t tDef, int32_t cDef) const { return Core::Carry::TakesClass(ClassOf(tDef, cDef)); }
	void Recall(int32_t carrier, const CUnit& a, bool shift);   // a plain load: it flies in and stays aboard
	std::vector<int32_t> Boarding(int32_t t, int32_t c) const;  // the units ordered onto t before c, by either side's order
	bool LoadRoom(const OrderIn& o);
	bool Reserve(int32_t t, const std::vector<int32_t>& pending, int32_t c);   // port 13-077: c still fits beside pending   // port 13-077: false: the queued loads already fill the transport
	bool PreDamaged(int32_t u, float damage);   // true: the unit is aboard and this hit does not reach it
	void CargoFrame(int32_t f);
	void CargoDestroyed(int32_t u);
	void CarrierGone(int32_t unit);

	// CarryPads.cpp: spc_staging.lua's pads and orders
	float Size(int32_t a) const;
	float Size(int32_t pad, int32_t a) const;   // on this pad (PadCost)
	bool IsPad(int32_t p) const;
	bool ActiveDock(int32_t pad, int32_t aircraft) const;
	void FinishDock(int32_t pad, int32_t aircraft);
	void PlatformChanged(int32_t unit);
	float Capacity(int32_t pad) const;
	float FreeSlots(int32_t pad) const;
	bool Fits(int32_t pad, int32_t a) const;
	int32_t PickWaiting(int32_t pad) const;      // -1: none
	int32_t FindPad(int32_t a, Core::Carry::PadSearch search) const;   // -1: none
	bool Needs(int32_t a) const;
	void AnswerDock(int32_t a) const;
	void Leave(int32_t a);
	bool LetGo(int32_t a);                          // killed on a pad or on its way down: it leaves, in the air
	void Attach(int32_t pad, int32_t a);
	void Land(int32_t pad, int32_t a);              // KT1 airpad: fly down to the slot, then Attach
	void LandingFrame();
	void DeckFrame(int32_t carrier, int32_t aircraft);   // DS-000158: down to a carrier's deck, stored there
	float3 SlotPos(const CUnit& p, int32_t k) const;
	void LowDueFrame(int32_t f);
	void Fallback(const OrderIn& o, bool& remove);
	Allow AllowOrder(const OrderIn& o);
	void PadsDestroyed(int32_t u);

	// CarryAir.cpp: fuel, repair, the empty tank, idle landing
	float CarrierRefuel(int32_t c) const;
	float CarrierRepairRate(int32_t c) const;
	void PadsFrame(int32_t f);
	void LandedFrame();   // MOV-015 v5: landed collision shape and descent edges (CarryAir.cpp)
	void Created(int32_t u, int32_t def);
	void Damaged(int32_t u, float damage);
	void Ordered(int32_t u, int32_t cmd);

	State state;
	float MU = 0;                                // elmos per map unit
	int32_t FPS = 1;                             // steps per second

private:
	struct Config {   // gamedata/kt1/carry.lua; codes and kinds in lower case
		std::vector<float> need, use;
		float lowFuel = 0, repairSteps = 1, slotBig = 1;
		// cargo slowing, map units a second (the original's grid units; DefOf scales them to elmos a second by elmos_per_mu):
		// the cap on the summed reduction, then a default per carried kind (commander covers support commanders too;
		// other covers land experimentals, naval units and structures)
		float cargoCap = 0.68f, cargoT1 = 0.16f, cargoT2 = 0.32f, cargoT3 = 0.62f, cargoCommander = 1.05f, cargoOther = 1.05f;
		float patrolDockHealth = 0, patrolDockRadius = 0;   // ORD-004 v5 R9; 0 health: off
		Core::Carry::Empty empty;
		std::map<int32_t, int32_t> sizeOfClass;
		std::map<std::string, float> slotSize;
		std::set<std::string> noPadUse;
		std::map<std::string, float> padEach;   // pad code: the slots every aircraft takes on it (pad_size_each)
		std::map<std::string, std::vector<float>> spacing, loadTime;
	};
	Config config;
	void BuildDefs();
	Def DefOf(const UnitDef& ud) const;
	void Buttons(CUnit& u);
	int StagingCallIn(const std::string& callin, lua_State* L, int first);
	int CargoCallIn(const std::string& callin, lua_State* L, int first);
	void Publish(const CUnit& t);
	void Launches(int32_t f);
	void CarrierUndocks();   // 11-046: a marked stored aircraft leaves once fuelled and whole (CarryCargo.cpp)
	void PaceUnloads(int32_t f);
	void Ride();
	void DropRefused();
	void Loads(int32_t f);
	bool LoadOne(int32_t f, int32_t c, CUnit& carrier, std::vector<int32_t>& list);
	float Interval(const Def& d) const;
	void Orbit(int32_t a, float r);

	bool IdleLand(int32_t a, float seconds);
	void HoverHold(int32_t t);   // MOV-015 v5: push the transport hover height the move type holds in the idle lowering (0: land)
	void HoverRefresh();         // MOV-015 v5: re-run HoverHold for every transport whose height may be held (once a cargo frame)
	void ApplyCargoSpeed(int32_t t);   // recompute a transport's speeds from its cargo (CarryCargo.cpp)
	float CargoFactorOf(int32_t a) const;   // the cargo multiplier in force, 1: none (CarryCargo.cpp)
	std::array<float, 2> SpeedBase(const CUnit& u);   // the unaided max/wanted speeds, captured once (CarryAir.cpp)
	void Penalise(int32_t a);
	void Restore(int32_t a);
	void LowDock(int32_t a, int32_t pad = -1);
	bool MayBreakOff(const CUnit& u) const;   // 11-079: its front lets it break off to a pad
	void DamagedDock();
	void FuelStep();
	void FuelEvents();
	void ServeQueues();
	void RepairStored();
	void RepairDocked();
	void Repair(int32_t a, int32_t team, float rate, float energy, float health, float maxHealth);
	void Apply(const Core::Carry::Ask& ask, float share);
	static void Granted(void* self, const SimContext& context, int unit, uint32_t tag, float share);
	Allow Call(const OrderIn& o);
	Economy::ConsumerId consumer = 0;
	std::set<int32_t> hoverHeld;   // MOV-015 v5: transports whose hover height the move type holds (refreshed each cargo frame)
	void Board(int32_t f);   // A13 13-069: starts and ends each cargo's glide; the engine's transportee update reads GlideAt
	struct BoardGlide { int32_t start = -1; float3 from; };
	int32_t boardFrame = 0;   // the cargo frame Board last ran
	std::map<int32_t, BoardGlide> boarding;
	bool hoverRebuild = false;     // the next refresh finds them among the units again (after a load)
};

// engine doors shared by the files
namespace CarryWorld {
CUnit* Unit(int32_t id);
void Order(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options = 0);
bool SetMove(int32_t u, const char* key, float value);   // Spring.MoveCtrl.SetGunshipMoveTypeData
void Param(CUnit& u, const char* name, float value, bool allied);
void SetHealth(CUnit& u, float value);
int32_t FrontId(const CUnit& u, size_t i = 0);            // the command at place i, 0: none
} // namespace CarryWorld

} // namespace KT1

#endif
