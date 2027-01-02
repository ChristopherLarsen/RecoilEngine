/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, step S05 on mode: the engine as the busy-unit turn's actions ask it (Core/Orders/TurnRun.h ActPort), and
// the group guard's ring places the game hands over. Private to the turn adapter.
//
// One port serves on mode and check mode. `write` false (check): nothing is given or started; the port keeps the orders
// it would have given and shows the unit its own removals and inserts when its queue is read again.

#ifndef KT1_RULES_ORDERS_ACT_H
#define KT1_RULES_ORDERS_ACT_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Orders/OrdersSave.h"
#include "Game/KT1/Core/Orders/TurnRun.h"

struct lua_State;

namespace KT1 {

struct SimContext;

namespace Orders {

class EngineActPort final : public Core::Orders::ActPort {
public:
	void SetUp(bool write) { this->write = write; }
	// the unit whose turn runs; `context` is for the attack-move start (on mode)
	void Begin(const SimContext* context, Core::Orders::UnitId unit);

	// check mode: the orders of this turn, in order, and the attack-move it would have started (-1: none)
	std::vector<Core::Orders::OrderIssue> orders;
	float amoveTag = -1;

	bool Unit(Core::Orders::UnitId unit, Core::Orders::UnitView& out) override;
	void InCylinder(float x, float z, float radius, std::vector<Core::Orders::UnitId>& out) override;
	void GuardTargets(Core::Orders::UnitId guard, const Core::Orders::UnitView& me, float reach, float jammerReach,
		std::vector<Core::Orders::UnitId>& out) override;
	bool Seen(int32_t ally, Core::Orders::UnitId enemy) override;
	bool Blip(int32_t ally, Core::Orders::UnitId enemy) override;
	int32_t TargetLane(Core::Orders::UnitId unit, Core::Orders::UnitId enemy) override;
	Core::Orders::UnitId Building(Core::Orders::UnitId builder) override;
	bool Reclaiming(Core::Orders::UnitId builder, int32_t target, bool feature) override;
	bool Capturing(Core::Orders::UnitId builder, Core::Orders::UnitId target) override;
	Core::Orders::WayIn WayTo(Core::Orders::UnitId unit, float x, float z, float reach) override;
	void Queue(Core::Orders::UnitId unit, int32_t max, std::vector<Core::Orders::OrderView>& out) override;
	bool Feature(int32_t feature, float& x, float& z, float& radius) override;
	float GroundHeight(float x, float z) override;
	bool CanStand(int32_t defId, float x, float y, float z) override;
	bool ShieldHasRoom(Core::Orders::UnitId unit) override;
	bool SiteOrUpgrade(Core::Orders::UnitId unit) override;
	bool WorksOnItself(Core::Orders::UnitId unit) override;
	bool BuildsStructure(Core::Orders::UnitId unit, int32_t buildId) override;
	float MassShare(Core::Orders::UnitId unit) override;
	float EnergyShare(Core::Orders::UnitId unit) override;
	Core::Orders::PatrolArea WorkArea(Core::Orders::UnitId unit) override;
	bool BeingReclaimed(Core::Orders::UnitId unit) override;
	void FeatureYield(int32_t feature, float& mass, float& energy) override;
	bool EnergyEmpty(Core::Orders::UnitId unit) override;
	void Reclaimable(float x, float z, float radius, std::vector<int32_t>& out) override;
	bool Ring(Core::Orders::UnitId unit, Core::Orders::RingView& out) override;
	void SetRingSettled(Core::Orders::UnitId unit, bool settled) override;

	void StartAMove(Core::Orders::UnitId unit, uint32_t tag, float x, float y, float z) override;
	void Remove(Core::Orders::UnitId unit, std::span<const uint32_t> tags) override;
	void Hold(Core::Orders::UnitId unit) override;
	bool Insert(Core::Orders::UnitId unit, const Core::Orders::StepOrderSpec& order, uint32_t& tag) override;
	void ReaimBegins(Core::Orders::UnitId unit) override;
	void ReaimEnds() override;

private:
	void Order(Core::Orders::UnitId unit, int commandID, std::span<const float> params, std::uint8_t options);

	bool write = false;
	int longLook = -1;   // the step of the last long look for a way (WayTo); not saved: it only spaces looks within one step
	const SimContext* context = nullptr;
	Core::Orders::UnitId current = Core::Orders::NO_UNIT;
	std::vector<Core::Orders::OrderView> inserted;   // check: the turn's inserts, front first
	std::vector<uint32_t> removed;                   // check: the tags the turn removed
	std::vector<Core::Orders::OrderView> read;
};

// ---- GG.FrmGuard.place, handed over by LuaRules/Gadgets/ord_orders_handover.lua --------------------------------------

void ForgetRings();
// Spring.KT1.Orders.RingPlace(unitID, guardedID|nil, dx, dz, settled)
int LRingPlace(lua_State* L);
bool RingSettled(Core::Orders::UnitId unit, bool& settled);   // false: no place
// a saved game (KT1OrdersSave.cpp): the places by unit, ascending; Load replaces them all
void SaveRings(std::vector<Core::Orders::RingEntry>& out);
void LoadRings(const std::vector<Core::Orders::RingEntry>& in);

} // namespace Orders
} // namespace KT1

#endif
