/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule PlantFall: the rule class, shared by its files (KT1PlantFall.cpp says what it does).

#ifndef KT1_RULES_PLANTFALL_RULE_H
#define KT1_RULES_PLANTFALL_RULE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/PlantFall/PlantFallState.h"
#include "Game/KT1/Core/PlantFall/RootDust.h"
#include "Game/KT1/Host/Snapshot.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1 {

class PlantFall : public Rule {
public:
	PlantFall();
	void LoadConfig(const LuaTable& t) override;
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override;   // recheck 02-057: the json keys
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::PlantFall::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static PlantFall* Find();   // the running rule, else nullptr

	bool mapSeen = false;   // the features of the map are registered (02-049); not saved: Created only sets bits
	void Contact(float x, float z, int32_t feature, int32_t f, float overlap);   // overlap: how deep the body reaches over the plant, elmos
	void Created(int32_t feature);                                    // R7: movers pass every plant; shots and rays too unless blockShots is set
	bool PassPropBlow(const std::string& name, Blow& blow) override;
	bool Hit(int32_t feature, int32_t def);                           // R3: true: a plant, it takes no damage (a cluster breaks)
	void Fall(int32_t feature, float ux, float uz, int32_t f, bool felling = false, float kick = 0);   // felling: by felling damage (R3b), it can no longer burn
	bool Damaged(int32_t feature, int32_t weaponDef, int32_t f);    // R5a: the ignition rolls; true: it caught fire
	bool Burning(int32_t feature) const { return state.burning.count(feature) != 0; }
	std::vector<int32_t> Break(int32_t feature);                      // a cluster into single plants: their ids
	void Frame(int32_t f, const std::vector<int32_t>& contacts);      // contacts: unit, feature, ...
	bool CanIgnite(int32_t feature) const;
	void Impact(float x, float z, float radius, int32_t weaponDef, bool death, int32_t f);   // R3b: an explosion; death: a unit's death weapon
	void Push(float x, float z, float reach, int32_t f);              // R3b: force without a weapon, map units

	Core::PlantFall::State state;

private:
	// Transient display samples only. Never walked with the saved plant state.
	Snapshot<Core::PlantFall::RootDust> roots;
	Core::PlantFall::RootQuota rootQuota;
	void ResetRoots();
	void BuildDefs();                 // the plants, from the feature defs
	void Topple(int32_t f);           // 16-053: the swing, a tick at a time
	void SwayStep(int32_t f);         // 20-002: the sway, a tick at a time until settled upright
	void Sink(int32_t f);
	void Burn(int32_t f);             // R5b: a fire that ends fells a standing plant
	bool Roll(float chance) const;
	bool Ignite(int32_t feature, int32_t f);   // R5a: a roll that passed: the cap, then alight
	void FellIgnite(int32_t feature, Core::PlantFall::DamageKind kind, int32_t f);   // R5a: the shot's own and the felling damage on a standing plant it fells
	void FellWithin(float x, float z, float reach, Core::PlantFall::DamageKind kind, int32_t f);
	Core::PlantFall::DamageKind KindOf(int32_t weaponDef) const;
	std::map<std::string, Core::PlantFall::DamageKind> kinds;   // damage_type -> kind (config; not saved: the config gives it again)
};

} // namespace KT1

#endif
