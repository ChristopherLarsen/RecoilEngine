/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Veterancy (version 1). Experience from kills, levels and shared kills (REQ VET-001 v3, VET-002 v3,
// VET-003 v2, ORD-014 v3 R5), the rules of unit_veterancy.lua.
// KT1 lint: allow-file file-size the carrier and stored hook glue moves out with the COMBAT delete (S26)
//
// Replaces:   unit_veterancy (it stands down when this is on: Spring.KT1.Mode("Veterancy") == "on")
// Switch:     mod option kt1_veterancy = 0 / 1 / check; unset: the family's kt1_fam_combat. Mod option veterancy "0":
//             no experience at all, the rule registers nothing (as the gadget returns at load).
// Config:     gamedata/kt1/veterancy.lua (it reads gamedata/vet_values.lua and spc_core.lua), or data/kt1/veterancy.json
// Hooks:      SimHooks UnitDamaged, UnitDestroyed and UnitGiven, inside the call as the gadget's (a dying unit's
//             health and cargo are read there); AllowChain UnitTransfer (always yes: it records a capture).
//             UnitDamaged and UnitGiven are LuaSession2's listeners (asked 2026-11-28): until the host has them the
//             rule logs that it cannot run and registers nothing.
// Phase:      FrameStart: RunRegen (the gadget's GameFrame)
// Check:      compute only; writes ask Check::MayWrite. Keys, what the rule feeds the engine:
//               maxhp (unit, n, step), hp (unit, n, step)    SetUnitMaxHealth, SetUnitHealth
//               vet (unit, n, step), level (unit, n, step)   vet_xp and vet_level as Publish writes them
//             n counts the unit's answers of that key in the step (a kill can pay one unit twice)
//             The Lua hands the rule what other gadgets call (Credit, CreditCargo, Set, SetBase, SetCost).
// Lua (synced handles only): Spring.KT1.Veterancy.Level, Xp, Bounds, Credit, CreditCargo, Set, SetBase,
//   Hooks({ carrier = fn(unitID) -> transportID | nil, stored = fn(transportID) -> { unitID, ... } }),
//   Debug.UseFixture, Debug.SetCost, Debug.Rebuild, Debug.ClassFactor (VetBridge.h)
// Save:       Persist::Saved (Core/Veterancy/VetSave.h): the units' records, kill credit, cargo shares and regeneration;
//             whether it runs; what the Lua handed once (Drive, the Hooks refs, the fixture). Not saved: config, defs.
// Doc:        game-build docs/engine/rules/veterancy.md

#include "VetLuaRef.h"

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Veterancy/VetConfig.h"
#include "Game/KT1/Core/Veterancy/VetSave.h"
#include "Game/KT1/Core/Veterancy/VetState.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace KT1 {
namespace {

using namespace Core::Veterancy;
using Core::SimHost::Phase;

constexpr const char* NAME = "Veterancy";
constexpr const char* OFF_OPTION = "veterancy";   // unit_veterancy: mod option veterancy "0" keeps it off

// the host's listeners, if it has them (SFINAE: a host without them compiles, and the rule then cannot run)
template <class H, class F>
auto AddDamaged(int, F&& f) -> decltype(H::AddUnitDamaged(NAME, 0, std::forward<F>(f)), bool()) {
	H::AddUnitDamaged(NAME, 0, std::forward<F>(f));
	return true;
}
template <class H, class F> bool AddDamaged(long, F&&) { return false; }
template <class H, class F>
auto AddGiven(int, F&& f) -> decltype(H::AddUnitGiven(NAME, 0, std::forward<F>(f)), bool()) {
	H::AddUnitGiven(NAME, 0, std::forward<F>(f));
	return true;
}
template <class H, class F> bool AddGiven(long, F&&) { return false; }
template <class H> constexpr auto HasDamaged(int) -> decltype(&H::AddUnitDamaged, bool()) { return true; }
template <class H> constexpr bool HasDamaged(long) { return false; }
template <class H> constexpr auto HasGiven(int) -> decltype(&H::AddUnitGiven, bool()) { return true; }
template <class H> constexpr bool HasGiven(long) { return false; }

const std::string* Param(const spring::unordered_map<std::string, std::string>& cp, const char* key) {
	const auto it = cp.find(key);
	return it == cp.end() ? nullptr : &it->second;
}
bool Is(const spring::unordered_map<std::string, std::string>& cp, const char* key, const char* value) {
	const std::string* p = Param(cp, key);
	return p != nullptr && *p == value;
}
// Lua tonumber: false when absent or not a number
bool Number(const std::string* s, float& out) {
	if (s == nullptr) return false;
	char* end = nullptr;
	const float v = std::strtof(s->c_str(), &end);
	while (end != s->c_str() && std::isspace(static_cast<unsigned char>(*end))) ++end;
	if (end == s->c_str() || *end != '\0') return false;                // tonumber: the whole string, else nil
	out = v;
	return true;
}

class EngineWorld final : public VetWorld {
public:
	bool check = false;
	// check keys' second id: the answer's number for this unit, key and step (unit_veterancy.lua counts the same)
	int Seq(int key, int32_t u) {
		if (seqStep != gs->frameNum) { seqStep = gs->frameNum; seq.clear(); }
		return seq[{key, u}]++;
	}
	std::map<std::pair<int, int32_t>, int> seq;
	int seqStep = -1;
	lua_State* L = nullptr;
	uint8_t handle = 0;                     // which Lua L is (LuaHandleOf), for a save
	int carrier = LUA_NOREF, stored = LUA_NOREF;

	static CUnit* U(int32_t id) { return id >= 0 ? unitHandler.GetUnit(id) : nullptr; }

	bool ValidUnit(int32_t u) override { return U(u) != nullptr; }
	bool DeadUnit(int32_t u) override { const CUnit* x = U(u); return x != nullptr && x->isDead; }
	int32_t UnitDef(int32_t u) override { const CUnit* x = U(u); return (x != nullptr && x->unitDef != nullptr) ? x->unitDef->id : NONE; }
	int32_t UnitTeam(int32_t u) override { const CUnit* x = U(u); return x != nullptr ? x->team : NONE; }
	bool Allied(int32_t a, int32_t b) override { return teamHandler.AlliedTeams(a, b); }
	bool Health(int32_t u, float& h, float& m) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		h = x->health; m = x->maxHealth;
		return true;
	}
	bool BeingBuilt(int32_t u, float& progress) override {
		const CUnit* x = U(u);
		if (x == nullptr || !x->beingBuilt) return false;
		progress = x->buildProgress;
		return true;
	}
	// Spring.GetUnitTransporter, else GG.CargoDeath.Carrier (hook)
	int32_t Carrier(int32_t u) override {
		const CUnit* x = U(u);
		if (x != nullptr && x->GetTransporter() != nullptr) return x->GetTransporter()->id;
		if (L == nullptr || carrier == LUA_NOREF) return NONE;
		lua_rawgeti(L, LUA_REGISTRYINDEX, carrier);
		lua_pushnumber(L, u);
		int32_t t = NONE;
		// braces needed: LOG_L expands to a bare if, so an else after it binds to the macro's if, not this one (S26)
		if (lua_pcall(L, 1, 1, 0) != 0) {
			LOG_L(L_ERROR, "[KT1] Veterancy: carrier hook failed: %s", lua_tostring(L, -1));
		} else if (lua_isnumber(L, -1)) {
			t = lua_toint(L, -1);
		}
		lua_pop(L, 1);
		return t;
	}
	// Spring.GetUnitIsTransporting, then GG.SpcCargo.stored[t] (hook)
	void Cargo(int32_t t, std::vector<int32_t>& out) override {
		const CUnit* x = U(t);
		if (x != nullptr && x->unitDef != nullptr && x->unitDef->IsTransportUnit())
			for (const CUnit::TransportedUnit& tu : x->transportedUnits) if (tu.unit != nullptr) out.push_back(tu.unit->id);
		if (L == nullptr || stored == LUA_NOREF) return;
		lua_rawgeti(L, LUA_REGISTRYINDEX, stored);
		lua_pushnumber(L, t);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			LOG_L(L_ERROR, "[KT1] Veterancy: stored hook failed: %s", lua_tostring(L, -1));
		} else if (lua_istable(L, -1)) {
			for (int i = 1;; ++i) {
				lua_rawgeti(L, -1, i);
				const bool more = lua_isnumber(L, -1);
				if (more) out.push_back(lua_toint(L, -1));
				lua_pop(L, 1);
				if (!more) break;
			}
		}
		lua_pop(L, 1);
	}
	void SetMaxHealth(int32_t u, float m) override {
		if (check) Check::Native(NAME, "maxhp", u, Seq(0, u), gs->frameNum, m);
		if (!Check::MayWrite()) return;
		CUnit* x = U(u);
		if (x == nullptr) return;
		x->maxHealth = std::max(0.1f, m);                    // KT1 lint: allow direct-write,number-label as Spring.SetUnitMaxHealth (its floor 0.1), gated above
		x->health = std::min(x->maxHealth, x->health);      // KT1 lint: allow direct-write as Spring.SetUnitMaxHealth, gated above
	}
	void SetHealth(int32_t u, float h) override {
		if (check) Check::Native(NAME, "hp", u, Seq(1, u), gs->frameNum, h);
		if (!Check::MayWrite()) return;
		CUnit* x = U(u);
		if (x != nullptr) x->health = std::min(x->maxHealth, h);   // KT1 lint: allow direct-write as Spring.SetUnitHealth, gated above
	}
	// the five rules params, { inlos = true }
	void WriteParams(int32_t u, const VetMark& m) override {
		if (check) {
			const int n = Seq(2, u);   // KT1 lint: allow number-label the vet key's counter
			Check::Native(NAME, "vet", u, n, gs->frameNum, m.xp);
			Check::Native(NAME, "level", u, n, gs->frameNum, static_cast<float>(m.level));
		}
		if (!Check::MayWrite()) return;
		CUnit* x = U(u);
		if (x == nullptr) return;
		const std::pair<const char*, float> values[] = {{"vet_level", static_cast<float>(m.level)}, {"vet_xp", m.xp},
			{"vet_prev", m.prev}, {"vet_next", m.next}, {"vet_regen", m.regen}};
		for (const auto& [name, value] : values) {
			LuaRulesParams::Param& p = x->modParams[name];
			p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_INLOS;   // { inlos = true } as Spring.SetUnitRulesParam stores it
			p.value.emplace<float>(value);
		}
	}
	void Show(const VetLevelUp& e) override { DisplayEvents::Send(e); }
};

class VeterancyRule : public Rule {
public:
	// the last three: on by default (yes, the flip: proven 2026-11-28), honours the check-mode contract (yes), sees intel's fakes (no)
	VeterancyRule() : Rule({NAME, 1, true, "unit_veterancy", true, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void LoadConfig(const LuaTable& t) override {
		VetConfig& c = config;
		c.max_level = t.GetInt("max_level", c.max_level);
		c.health_step = t.GetFloat("health_step", c.health_step);
		c.heal_factor = t.GetFloat("heal_factor", c.heal_factor);
		c.heal_on_level_up = t.GetBool("heal_on_level_up", c.heal_on_level_up);
		c.factor_default = t.GetFloat("factor_default", c.factor_default);
		if (t.KeyExists("factor_tier")) {
			const LuaTable ft = t.SubTable("factor_tier");
			for (int i = 0; i < TIERS; ++i) c.factor_tier[i] = ft.GetFloat(i + 1, -1.0f);
		}
		if (t.KeyExists("factor_class")) c.factor_class = Factors(t.SubTable("factor_class"));
		if (t.KeyExists("factor_of")) {
			c.factor_of.clear();
			const LuaTable l = t.SubTable("factor_of");
			for (int i = 1; i <= l.GetLength(); ++i) c.factor_of.push_back({l.SubTable(i).GetString("code", ""), l.SubTable(i).GetFloat("factor", 0.0f)});
		}
		if (t.KeyExists("regen_rows")) c.regen_rows = Lists(t.SubTable("regen_rows"));
		if (t.KeyExists("command_vet_mass")) c.command_vet_mass = Lists(t.SubTable("command_vet_mass"));
		if (t.KeyExists("command_heal")) c.command_heal = Lists(t.SubTable("command_heal"));
		c.lost_share = t.GetString("lost_share", c.lost_share);
		if (t.KeyExists("fixtures")) {
			c.fixtures.clear();
			const LuaTable l = t.SubTable("fixtures");
			for (int i = 1; i <= l.GetLength(); ++i) {
				const LuaTable f = l.SubTable(i);
				VetFixture x;
				x.name = f.GetString("name", "");
				x.factor = f.GetFloat("factor", -1.0f);
				x.own_mass = f.GetFloat("own_mass", -1.0f);
				x.max_level = f.GetFloat("max_level", -1.0f);
				x.health_step = f.GetFloat("health_step", -1.0f);
				x.heal_factor = f.GetFloat("heal_factor", -1.0f);
				x.victim_cost = f.GetFloat("victim_cost", -1.0f);
				x.victim_health = f.GetFloat("victim_health", -1.0f);
				x.factor_class = Factors(f.SubTable("factor_class"));
				x.command_vet_mass = Values(f.SubTable("command_vet_mass"));
				x.regen_row = Values(f.SubTable("regen_row"));
				c.fixtures.push_back(x);
			}
		}
	}

	void Start() override {
		const auto& opts = CGameSetup::GetModOptions();
		const auto off = opts.find(OFF_OPTION);
		if (off != opts.end() && off->second == "0") {
			LOG("[KT1] %s: mod option veterancy=0: nothing to do", NAME);
			return;
		}
		if (!HasDamaged<SimHooks>(0) || !HasGiven<SimHooks>(0)) {
			LOG_L(L_ERROR, "[KT1] %s cannot run: the host has no SimHooks UnitDamaged or UnitGiven (LuaSession2's head)", NAME);
			return;
		}
		check = SwitchMode() == Mode::Check;
		world.check = check;
		BuildDefs();
		state.Init(MAX_UNITS);
		Register();
		running = true;
		LOG("[KT1] %s: %d unit defs, %d command; mode=%s", NAME, static_cast<int>(defs.units.size()), commandDefs, ModeName(SwitchMode()));
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Level", LLevel);
		LuaPushRawNamedCFunc(L, "Drive", LDrive);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "Xp", LXp);
		LuaPushRawNamedCFunc(L, "Bounds", LBounds);
		LuaPushRawNamedCFunc(L, "Credit", LCredit);
		LuaPushRawNamedCFunc(L, "CreditCargo", LCreditCargo);
		LuaPushRawNamedCFunc(L, "Set", LSet);
		LuaPushRawNamedCFunc(L, "SetBase", LSetBase);
		LuaPushRawNamedCFunc(L, "Hooks", LHooks);
		lua_pushstring(L, "Debug");
		lua_newtable(L);
		LuaPushRawNamedCFunc(L, "UseFixture", LUseFixture);
		LuaPushRawNamedCFunc(L, "SetCost", LSetCost);
		LuaPushRawNamedCFunc(L, "Rebuild", LRebuild);
		LuaPushRawNamedCFunc(L, "ClassFactor", LClassFactor);
		lua_rawset(L, -3);
	}

	// LUA-FREE H06 part 2 (Core/Veterancy/VetSave.h). Load runs after Start: the config and defs are this run's, made from
	// the same game files.
	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		VetRuleSave k;
		k.running = running;
		k.driven = driven;
		k.handle = world.handle;
		k.carrier = world.carrier;
		k.stored = world.stored;
		k.hasFixture = fixture != nullptr;
		if (fixture != nullptr) k.fixture = fixture->name;
		SaveRule(k, out);
		if (running) Core::Veterancy::Save(state, out);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		// nothing from before the load stays: a Drive, Hooks or UseFixture made since Start belongs to the Lua state the
		// load replaced
		driven = false;
		fixture = nullptr;
		world.L = nullptr;
		world.handle = 0;
		world.carrier = world.stored = LUA_NOREF;
		world.seq.clear();
		world.seqStep = -1;
		if (version != SAVE_VERSION) return false;
		VetRuleSave k;
		if (!LoadRule(k, in) || k.running != running) return false;   // another mod option veterancy, or host
		lua_State* L = nullptr;
		if (k.handle != 0 && (L = KT1::Veterancy::SyncedLua(k.handle)) == nullptr) return false;   // the Lua that made the refs is gone
		const VetFixture* fx = nullptr;
		if (k.hasFixture) {
			for (const VetFixture& f : config.fixtures) if (f.name == k.fixture) fx = &f;   // the last of the name, as LUseFixture
			if (fx == nullptr) return false;
		}
		if (running && !Core::Veterancy::Load(state, in)) return false;
		driven = k.driven;
		fixture = fx;
		world.L = L;
		world.handle = k.handle;
		world.carrier = k.carrier;
		world.stored = k.stored;
		return true;
	}

private:
	static std::vector<ClassFactorConfig> Factors(const LuaTable& l) {
		std::vector<ClassFactorConfig> out;
		for (int i = 1; i <= l.GetLength(); ++i) out.push_back({l.SubTable(i).GetString("name", ""), l.SubTable(i).GetFloat("factor", 0.0f)});
		return out;
	}
	static std::vector<LevelValue> Values(const LuaTable& l) {
		std::vector<LevelValue> out;
		for (int i = 1; i <= l.GetLength(); ++i) out.push_back({l.GetFloat(i, 0.0f)});
		return out;
	}
	static std::vector<LevelList> Lists(const LuaTable& l) {
		std::vector<LevelList> out;
		for (int i = 1; i <= l.GetLength(); ++i) out.push_back({l.SubTable(i).GetString("name", ""), Values(l.SubTable(i).SubTable("levels"))});
		return out;
	}

	// unit_veterancy Class
	static VetClass ClassOf(const spring::unordered_map<std::string, std::string>& cp) {
		if (Is(cp, "command_unit", "1") || Is(cp, "icon_cmd", "cmd")) return VetClass::Command;
		if (Is(cp, "icon_cmd", "support")) return VetClass::SupportCommand;
		const std::string* code = Param(cp, "eco_code");
		if (code == nullptr) code = Param(cp, "parity_code");
		float t = -1;
		if (code != nullptr && code->size() >= 2 && (*code)[0] == 'T' && (*code)[1] >= '0' && (*code)[1] <= '9') t = static_cast<float>((*code)[1] - '0');   // KT1 lint: allow number-label unit_veterancy: the code's "^T(%d)"
		else if (!Number(Param(cp, "eco_tier") != nullptr ? Param(cp, "eco_tier") : Param(cp, "tier"), t)) t = -1;
		if (t == 4 || Is(cp, "icon_tier", "X")) return VetClass::Experimental;   // KT1 lint: allow number-label unit_veterancy: tier 4
		if (t == 1) return VetClass::T1;
		if (t == 2) return VetClass::T2;    // KT1 lint: allow number-label unit_veterancy: tier 2
		if (t == 3) return VetClass::T3;    // KT1 lint: allow number-label unit_veterancy: tier 3
		return VetClass::Other;
	}

	void BuildDefs() {
		const auto& uds = unitDefHandler->GetUnitDefsVec();
		defs.units.assign(uds.size(), VetDef{});
		commandDefs = 0;
		std::vector<std::string> naval;
		{
			size_t at = 0;
			const std::string& s = config.naval_outlines;
			while (at <= s.size()) {
				const size_t c = s.find(',', at);
				naval.push_back(s.substr(at, c == std::string::npos ? std::string::npos : c - at));
				if (c == std::string::npos) break;
				at = c + 1;
			}
		}
		for (size_t id = 1; id < uds.size(); ++id) {
			const UnitDef& ud = uds[id];
			const auto& cp = ud.customParams;
			VetDef& d = defs.units[id];
			const std::string* eco = Param(cp, "eco_code");
			const std::string* parity = Param(cp, "parity_code");
			d.code = eco != nullptr ? *eco : (parity != nullptr ? *parity : std::string());
			d.cls = ClassOf(cp);
			float tier = 0;
			d.tier = (Number(Param(cp, "eco_tier"), tier) && tier == std::floor(tier)) ? static_cast<int32_t>(tier) : 0;   // a fraction indexes no row
			float own = -1;
			d.ownFactor = Number(Param(cp, "vet_mass_factor"), own) ? own : -1.0f;
			d.command = Is(cp, "command_unit", "1");
			const std::string* outline = Param(cp, "icon_outline");
			d.naval = outline != nullptr && std::find(naval.begin(), naval.end(), *outline) != naval.end();
			int weapons = 0;
			for (const auto& w : ud.weapons) weapons += w.def != nullptr ? 1 : 0;
			d.canGain = !Is(cp, "vet_enabled", "0") && weapons > 0;
			d.mass = ud.cost.metal;
			d.health = ud.health;
			if (d.command) {
				commandDefs += 1;
				if (eco != nullptr && parity != nullptr && *eco != *parity)          // C-VET-2
					LOG_L(L_WARNING, "[KT1] %s: command unit def %s has eco_code %s and parity_code %s: heal shares read the first (C-VET-2)",
					      NAME, ud.name.c_str(), eco->c_str(), parity->c_str());
			}
		}
	}

	VetContext Cx() const { return {config, fixture, defs, GAME_SPEED}; }

	void Register() {
		AddDamaged<SimHooks>(0, [this](const CUnit* u, const CUnit* a, float damage, int, int, bool paralyzer) {
			VetDamage e;
			e.unit = u->id; e.team = u->team; e.damage = damage; e.paralyzer = paralyzer;
			e.attacker = a != nullptr ? a->id : NONE;
			e.attackerTeam = a != nullptr ? a->team : NONE;
			VetUnitDamaged(state, e, world);
			if (!paralyzer && u->health <= 0) VetNoteLethal(state, u->id, gs->frameNum, world);   // S26: enter cargo at the lethal hit (root cause of the lost slot open)
		});
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit* a, int) {
			VetDeath e;
			e.unit = u->id; e.unitDef = u->unitDef != nullptr ? u->unitDef->id : NONE; e.team = u->team;
			e.attacker = a != nullptr ? a->id : NONE;
			e.attackerTeam = a != nullptr ? a->team : NONE;
			VetUnitDestroyed(state, Cx(), e, gs->frameNum, world);
		});
		AddGiven<SimHooks>(0, [this](const CUnit* u, int, int) { VetUnitGiven(state, Cx(), u->id, world); });
		AllowChain::AddUnitTransfer(NAME, 0, [this](const CUnit* u, int, bool capture, Faked) {
			VetAllowTransfer(state, u->id, capture);
			return true;
		});
		Phases::Add(NAME, Phase::FrameStart, 0, 0, [this](const SimContext&) {
			if (!driven) RunRegen(state, Cx(), world);                                 // driven: unit_veterancy calls Run("regen")
		});
	}

	static VeterancyRule* Self(lua_State* L) {
		VeterancyRule* r = static_cast<VeterancyRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && r->running && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	// Run order (docs/engine/LUA-FREE-RUN-ORDER.md): Drive() hands the regen to unit_veterancy's GameFrame (layer 0)
	static int LDrive(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r != nullptr) r->driven = true;
		return 0;
	}
	static int LRun(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr || !r->driven) return 0;
		const Check::Running run(NAME, r->check);
		const std::string pass = luaL_checkstring(L, 1);
		if (pass == "regen") RunRegen(r->state, r->Cx(), r->world);
		else luaL_error(L, "Spring.KT1.Veterancy.Run: no pass %s", pass.c_str());
		return 0;
	}
	static int LLevel(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const Core::DenseIndex::Slot s = r->state.units.index.SlotOf(luaL_checkint(L, 1));
		lua_pushnumber(L, s != Core::DenseIndex::NONE ? r->state.level[s] : 0);
		return 1;
	}
	static int LXp(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const Core::DenseIndex::Slot s = r->state.units.index.SlotOf(luaL_checkint(L, 1));
		if (s == Core::DenseIndex::NONE || r->state.hasXp[s] == 0) return 0;
		lua_pushnumber(L, r->state.xp[s]);
		return 1;
	}
	static int LBounds(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const int u = luaL_checkint(L, 1);
		const int32_t d = r->world.UnitDef(u);
		if (d == NONE) return 0;
		const VetMark m = Mark(r->state, r->Cx(), u, d);
		lua_pushnumber(L, m.prev);
		lua_pushnumber(L, m.next);
		return 2;   // KT1 lint: allow number-label the values pushed
	}
	static int LCredit(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		Credit(r->state, r->Cx(), luaL_checkint(L, 1), luaL_checkfloat(L, 2), r->world);
		return 0;
	}
	static int LCreditCargo(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		const int attacker = lua_isnumber(L, 3) ? lua_toint(L, 3) : NONE;           // KT1 lint: allow number-label Lua argument position
		const int attackerTeam = lua_isnumber(L, 4) ? lua_toint(L, 4) : NONE;       // KT1 lint: allow number-label Lua argument position
		CreditCargo(r->state, r->Cx(), luaL_checkint(L, 1), luaL_checkint(L, 2), attacker, attackerTeam, gs->frameNum, r->world);
		return 0;
	}
	// game_eco's capture: GG.Vet.xp[new], GG.Vet.level[new] = ...
	static int LSet(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const bool hasXp = lua_isnumber(L, 2);
		Carry(r->state, luaL_checkint(L, 1), hasXp, hasXp ? lua_tofloat(L, 2) : 0.0f, luaL_optint(L, 3, 0));   // KT1 lint: allow number-label Lua argument position
		return 0;
	}
	static int LSetBase(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		SetBase(r->state, r->Cx(), luaL_checkint(L, 1), luaL_checkfloat(L, 2), r->world);
		return 0;
	}
	static int LHooks(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr || !lua_istable(L, 1)) return 0;
		EngineWorld& w = r->world;
		for (int* ref : {&w.carrier, &w.stored}) {
			*ref = LUA_NOREF;
		}
		w.L = L;
		w.handle = KT1::Veterancy::LuaHandleOf(L);
		const std::pair<const char*, int*> keys[] = {{"carrier", &w.carrier}, {"stored", &w.stored}};
		for (const auto& [key, ref] : keys) {
			lua_getfield(L, 1, key);
			if (lua_isfunction(L, -1)) *ref = luaL_ref(L, LUA_REGISTRYINDEX);
			else lua_pop(L, 1);
		}
		return 0;
	}
	static int LUseFixture(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		r->fixture = nullptr;
		if (lua_isstring(L, 1)) {
			const std::string name = lua_tostring(L, 1);
			for (const VetFixture& f : r->config.fixtures) if (f.name == name) r->fixture = &f;
		}
		return 0;
	}
	static int LSetCost(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r != nullptr) SetCost(r->state, luaL_checkint(L, 1), luaL_checkfloat(L, 2));
		return 0;
	}
	static int LRebuild(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		Rebuild(r->state, r->Cx(), luaL_checkint(L, 1), r->world);
		return 0;
	}
	static int LClassFactor(lua_State* L) {
		VeterancyRule* r = Self(L);
		if (r == nullptr) return 0;
		const std::string c = luaL_checkstring(L, 1);
		const std::pair<const char*, VetClass> names[] = {{"t1", VetClass::T1}, {"t2", VetClass::T2}, {"t3", VetClass::T3},
			{"command", VetClass::Command}, {"support_command", VetClass::SupportCommand}, {"experimental", VetClass::Experimental},
			{"other", VetClass::Other}};
		for (const auto& [n, cls] : names) {
			if (c != n) continue;
			const VetContext base{r->config, nullptr, r->defs, GAME_SPEED};   // GG.Vet.ClassFactor: VV.factor_class, no fixture
			const float f = ClassFactor(base, cls);
			if (f == 0) return 0;
			lua_pushnumber(L, f);
			return 1;
		}
		return 0;
	}

	VetConfig config;
	VetDefs defs;
	VetState state;
	EngineWorld world;
	const VetFixture* fixture = nullptr;
	bool check = false, running = false;
	bool driven = false;                       // unit_veterancy calls Run("regen") at its place (Drive)
	int commandDefs = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(Veterancy, 4300, VeterancyRule)

} // namespace KT1
