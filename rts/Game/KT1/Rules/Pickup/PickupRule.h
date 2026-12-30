/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Pickup: the rule class, shared by its files (KT1Pickup.cpp says what it does).

#ifndef KT1_RULES_PICKUP_RULE_H
#define KT1_RULES_PICKUP_RULE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Orders/OrdersState.h"
#include "Game/KT1/Core/Pickup/PickupState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

class Pickup : public Rule {
public:
	Pickup();
	void LoadConfig(const LuaTable& t) override;
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Pickup::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static Pickup* Find();   // the running rule, else nullptr

	// false: taken as a pickup. ferry: the transport runs one (GG.Ord.ferries)
	bool Allow(int32_t unit, int32_t team, int32_t cmd, const std::vector<float>& params, bool shift, bool internal, bool ferry);
	void Take(int32_t transport, int32_t cargo, bool shift, bool keepOrders = false);   // keepOrders: the cargo's own orders run first
	void HeldLoads(int32_t transport, const std::vector<Core::Orders::FerryHeld>& held, bool run);   // PickupApi.h
	bool Loading(int32_t transport, int32_t cargo);   // its pickup order still runs
	bool Loaded(int32_t cargo, int32_t transport);    // false: not one of a load
	void Destroyed(int32_t unit, bool given = false);
	void Frame(int32_t f);
	void Assist();
	void FactoryFerries();   // Q-PORT11D-A: transports guarding a factory ferry its output
	void FromFactory(int32_t unit, int32_t factory);   // port 11-101: the moves since the last frame; transports carry the land units of the same order

	bool Ferried(int32_t factory, const CUnit& cargo) const;
	bool WaitForFerry(int32_t unit, int32_t factory, const std::vector<Core::Rally::KeptOrder>& rally);
	bool HoldAdded(int32_t unit, const ::Command& c, const std::vector<float>& params);   // true: kept behind the unit's wait for the ferry
	void FerryRidersStep();   // the riders whose wait or ride is over get the rest of their orders

	Core::Pickup::State state;
	std::map<int32_t, float> attachDist;   // ORD-013 C: cargo -> the distance at its hand-over step (elmos); read by tests, not saved

	const Core::Pickup::Kind* KindOf(const CUnit* t) const;   // its def's pickup values, or null

private:
	const CUnit* WaitingFerry(int32_t marker, const CUnit& rider) const;   // UI-GAP-024 v6 R7: waiting with room
	void Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options = 0);
	void Forget(int32_t transport, int32_t cargo, bool stop);
	void EndIfEmpty(int32_t transport);
	void Drop(int32_t transport, int32_t cargo, const char* why, bool stop);
	void Strand(int32_t transport, int32_t cargo);
	void Replan(int32_t transport);
	void Send(CUnit& c, Core::Pickup::Member& m, int32_t transport, float x, float z);   // our move to its place
	void EndWalk(CUnit& c, const Core::Pickup::Member& m);                                // and its end
	bool Queue(CUnit& t, const CUnit& rider);           // MO10: a queued load order; false: the unit cannot go aboard
	bool StartQueued(int32_t transport, int32_t cargo);   // MO10: true: the queued load of the front pickup's cargo sets out
	void Attach(const CUnit& t, const Core::Pickup::Kind& kind, Core::Pickup::Job& job) const;   // MO10: each member's attach point
	bool TakePlace(const CUnit& t, const CUnit& rider, bool fresh);   // MO10: false: no room for it; fresh: beside those aboard only
	std::vector<int32_t>& Joined(int32_t transport);   // MO10: the riders the command being given has sent aboard so far
	void Step(int32_t transport, int32_t f);
	bool Goal(CUnit& t, Core::Pickup::Job& job, float reach, int32_t f);
	void Walk(CUnit& t, int32_t cargo, bool there, float d, float reach, int32_t f, bool& ended);
	std::map<std::string, Core::Pickup::Kind> configKinds;   // by transport code or def name
	struct AssistOrder { int32_t unit = 0, team = 0; float x = 0, y = 0, z = 0; bool shift = false, transport = false; };
	// port 11-101: the moves seen since the last frame. DESIGN: not saved, it empties every frame (no save change)
	std::vector<AssistOrder> assistOrders;
	Core::Pickup::Batch batch;   // DESIGN: not saved, a save falls between commands
	bool giving = false;                              // inside an order of its own; not kept between calls
};

} // namespace KT1

#endif
