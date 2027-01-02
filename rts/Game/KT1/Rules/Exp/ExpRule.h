/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Exp: the rule class, shared by its files (KT1Exp.cpp says what it does).

#ifndef KT1_RULES_EXP_RULE_H
#define KT1_RULES_EXP_RULE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Exp/ExpState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

class CUnit;

namespace KT1 {

class Exp : public Rule {
public:
	Exp();
	void Start() override;
	// spc_exp.lua's place among the gadgets
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	bool PassBlow(const std::string& name, Blow& blow) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Exp::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::Exp::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
	static Exp* Find();   // the running rule, else nullptr

	bool Allow(int32_t u, int32_t def, int32_t cmd, const std::vector<float>& params, bool shift);
	void Created(int32_t u, int32_t def, int32_t builder);
	void Finished(int32_t u, int32_t def, int32_t team);
	void RallyEmptied(int32_t maker);
	void Destroyed(int32_t u, int32_t def, int32_t team, bool removed, bool reclaimed);
	void Frame(int32_t f);
	void GameFrame(int frame) override;   // test only: port leaf 13-093 (mod option kt1_portleavestest)
	bool portLeavesDone = false;

	Core::Exp::State state;
	std::vector<Doors::Note> notes;

private:
	std::map<std::string, Core::Exp::Remnant> remnants;   // by unit code, in lower case
	void BuildDefs();
	void Flush();
	void InBays();                                // builds that stand in their carrier's bay
	void Inside(int32_t id);                     // a unit in the making stops nobody
	void LeaveBays(int32_t id);                  // `id`, or what it was building, is seen again
	Core::Exp::Spot FactoryAt(const CUnit& maker) const;   // where its attached factory hangs
	void SetHome(int32_t id, int32_t def);
	void ToRally(CUnit& u, int32_t carrier, bool queued);   // a finished unit's way to its factory's rally
	void RollOff(int32_t id, int32_t carrier);   // a finished non-flying build leaves beside its carrier
	void Make(const Core::Exp::Due& d);
	void Orders();
	void Beam(int32_t f, Core::Exp::Live& r, const CUnit& u);
	void GroundBeam(Core::Exp::Live& r, const CUnit& u);
	void Glow(int32_t f) const;   // the live remnants' look: body and beat
	bool IsLand(const UnitDef& ud) const;   // the energy being may aim at it
	float MU = 0;
	int32_t FPS = 1;
	std::vector<std::pair<int32_t, float>> sinkers;
	std::vector<int32_t> oneShots;                    // port 13-099: defs with spc_one_shot   // port 13-026: (def, sea floor sink rate, elmos/s), from the defs
};

} // namespace KT1

#endif
