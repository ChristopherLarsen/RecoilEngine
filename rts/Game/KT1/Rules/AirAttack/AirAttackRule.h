/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AirAttack: the rule class, shared by its files (KT1AirAttack.cpp says what it does).

#ifndef KT1_RULES_AIRATTACK_RULE_H
#define KT1_RULES_AIRATTACK_RULE_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/AirAttack/AirAttackState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

class AirAttack : public Rule {
public:
	AirAttack();
	void Start() override;
	void PushLua(lua_State* L) override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	bool PassHears(const std::string& name, const OrderAsk& order) override;
	uint32_t SaveVersion() const override { return Core::AirAttack::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return 2; }   // LoadV2 / LoadV3 / LoadV4
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static AirAttack* Find();   // the running rule, else nullptr

	void CircleCreated(int32_t unit);
	void CircleDestroyed(int32_t unit);
	void CircleFrame(int32_t f);
	void PassCreated(int32_t unit);
	void PassOrdered(int32_t unit);   // a player's order: it ends a break-off
	void PassFrame(int32_t f);
	static bool Grounded(const CUnit& u);   // not an aircraft in flight

	Core::AirAttack::State state;

private:
	void BuildDefs();                 // the gunships and winged attackers, from the unit defs
	void TakeNext(CUnit& g, Core::AirAttack::Circle& s, int32_t f);
	void Turn(CUnit& u, Core::AirAttack::Circle& s, const Core::AirAttack::CircleDef& d, CUnit& centre, Core::AirAttack::CircleMode mode, int32_t f);
	// RECHECK 03-005: circle a point; id is the centre unit, or FOCUS for a builder's work that is not a unit
	void TurnAt(CUnit& u, Core::AirAttack::Circle& s, const Core::AirAttack::CircleDef& d, int32_t id, float tx, float tz, bool air,
		Core::AirAttack::CircleMode mode, int32_t f);
	// N47: straight at the target until the attack task hands it over; true: handed over, so it circles
	bool Approach(CUnit& u, Core::AirAttack::Circle& s, const Core::AirAttack::CircleDef& d, int32_t id, float tx, float tz, int32_t f);
	void StopTurn(CUnit& u, Core::AirAttack::Circle& s, const Core::AirAttack::CircleDef& d, int32_t f);
	void PassStep(CUnit& u, Core::AirAttack::Pass& t, const Core::AirAttack::PassDef& d, int32_t f);
	void Resume(CUnit& u, Core::AirAttack::Pass& t, int32_t f);
	void BreakOff(CUnit& u, Core::AirAttack::Pass& t, const Core::AirAttack::PassDef& d, float tx, float tz, int32_t orderTarget);
	void Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options = 0);
	bool giving = false;              // inside an order of its own; not kept between calls
};

} // namespace KT1

#endif
