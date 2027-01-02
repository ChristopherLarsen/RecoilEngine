/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule CargoDeath: the rule class, shared by its files (KT1CargoDeath.cpp says what it does).

#ifndef KT1_RULES_CARGODEATH_RULE_H
#define KT1_RULES_CARGODEATH_RULE_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/CargoDeath/CargoDeathState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

namespace KT1 {

class CargoDeath : public Rule {
public:
	using Fate = Core::CargoDeath::Fate;
	CargoDeath();
	void LoadConfig(const LuaTable& t) override;
	void Start() override;
	// ord_cargo_death.lua's place among the gadgets
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassHit(const std::string& name, const Blow& hit) override;
	void Struck(int32_t unit, bool paralyzer, int32_t attackerTeam);   // a hit on it; NO_UNIT: of no team
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::CargoDeath::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	bool Inside(int32_t transport) const;   // it carries its cargo in storage, not in the open
	static CargoDeath* Find();   // the running rule, else nullptr

	bool NoBlast(int32_t unit, int32_t weaponDef);               // it blasts not (R2, R4, D1)
	void FallStarted(int32_t transport, int32_t team, int32_t attacker, int32_t attackerTeam);
	void Flush();                                                // releases the wrecks; the log waits for a development gadget
	bool takes = false;
	int32_t Transporter(int32_t unit) const;                     // NO_UNIT: none
	const Fate* FateOf(int32_t unit, int32_t weaponDef);         // nullptr: not this requirement's
	bool FallBegins(int32_t transport);                          // its first call, with anything aboard
	void Fall(int32_t transport);
	bool Lethal(int32_t unit) const;                             // at 0 health with cargo, not handled
	void GroundKill(int32_t transport);
	int32_t RemoveStored(int32_t carrier);
	void Contact(int32_t transport, int32_t f, float x, float y, float z, bool recorded);
	void Destroyed(int32_t unit);
	void Created(int32_t unit);
	void Frame(int32_t f);

	Core::CargoDeath::State state;
	std::vector<Doors::Note> notes;                              // "log" and "release"

private:
	std::vector<std::string> insideCodes, outsideCodes;          // the carry list, by unit code
	void BuildDefs();
	std::vector<int32_t> Aboard(int32_t transport) const;
	std::vector<int32_t> Stored(int32_t carrier) const;
	std::vector<Core::CargoDeath::Place> Offsets(int32_t transport, const std::vector<int32_t>& list) const;
	Fate Decide(int32_t cargo, int32_t transport);
	void RemoveTree(int32_t unit, int32_t transport);
	void Note(int32_t cargo, int32_t transport, const char* kind, float x = 0, float z = 0);
	static const char* Name(int32_t kind);
};

} // namespace KT1

#endif
