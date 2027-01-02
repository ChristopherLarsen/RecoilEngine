/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MatchOptions (version 2). The match option set and the setup's game options (LUA-FREE S27 M1; game-build
// docs/engine/families/MATCH.md section 11, docs/engine/rules/matchoptions.md).
//
// Replaces:   LuaRules/Gadgets/mch_options.lua, the synced half of game_options.lua (restrictions, upgrade targets, opening
//             truce) and game_mapopts.lua (props density). Two H07 passes keep the gadgets' places (OptionsPasses.h); the
//             unsynced halves are the system MatchGuard
// Switch:     kt1_matchoptions = "" (family kt1_fam_match) / 0 / 1 / check
// Config:     data/kt1/matchoptions.json (baked from gamedata/kt1/matchoptions.lua: the registry, legacy keys, presets)
// Setup:      Start: resolves the mod options once (Core::MatchOptions::Resolve) and the setup from the unit defs
// Phases:     none. Events: none. Unit data: customParams tier, eco_tier, command_unit, eco_code, eco_mode,
//             eco_upgrade_to (read in Start, as game_options and unit_categories read them)
// State:      the H06 chunk keeps changes to the resolved config and the first-frame freeze. Setup is rebuilt.
// Writes:     game rules params mch_<id> and mch_set_<id>, share levels, upgrade buttons, the end of an invalid match (OptionsPasses.cpp)
// Allow:      answered at the passes' places, never AllowChain
// Check:      the gadgets run their Lua and answer each value; the bridge's per-call functions give Check::Native for
//             the same keys ("allow_create" def, "allow_command" def cmd, "truce" attacker team, "props" x z), and
//             return the native value; the gadget keeps its own. The config is compared by mch_options (Check.Report)
// Lua (synced handles only), Spring.KT1.MatchOptions:
//   RequiredArchiveVersion() -> supported required-archive version
//   Dropped()               -> invalid development submissions, formatted as id=value
//   Valid()                 -> ok, option, reason, depends
//   Get(id)                 -> the value, or nil       Submitted(id) -> the submitted value (as given, coerced not), or nil
//   Rated()  DevRun()  Lenient()  SimText()
//   Request(id, value)      -> true, or false and "unknown option" | "outside the domain" | "frozen"
//   CheckClient(config)     -> true, or false and the first differing option id
//   Test(id, value)         a test's value, past the freeze
//   AllowUnitCreation(defID) -> bool      AllowCommand(defID, cmdID) -> bool      Truce(attackerTeam, team) -> bool
//   Restrict()              -> RESTRICT is set (a preset, categories or names)
//   Restricted()            -> { [defID] = true }        StartExtra() -> mass, energy (or nothing)    TruceUntil() -> frames
//   PropsKeep(choice)       -> the fraction kept        PropRemoved(x, z, keep) -> bool
// Determinism: sorted maps throughout; the props test in lua_Number (float) as the Lua.

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsSave.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"
#include "Game/KT1/Data/MatchOptionsData.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/MatchOptions/OptionsPasses.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaHandleSynced.h"
#include "Lua/LuaUtils.h"
#include "lib/lua/include/LuaUser.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

#include "System/Exceptions.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"

#include <cmath>
#include <string>
#include <vector>

namespace KT1 {
namespace {

namespace MO = Core::MatchOptions;
using N = Core::DetMath::LuaNumber;

constexpr const char* NAME = "MatchOptions";
constexpr int VERSION = 2;             // DESIGN: v2 runs the gadgets' call-ins itself

std::string CustomParam(const UnitDef& ud, const char* key) {
	const auto it = ud.customParams.find(key);
	return it == ud.customParams.end() ? std::string() : it->second;
}
bool HasParam(const UnitDef& ud, const char* key) { return ud.customParams.find(key) != ud.customParams.end(); }

class MatchOptions : public Rule {
public:
	// The selected primary may opt in. H06 saves mutable config and the freeze after Start rebuilds the setup.
	MatchOptions() : Rule({NAME, VERSION, true, "LuaRules/Gadgets/mch_options.lua, game_options.lua", false, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		Data::Report report;
		report.strictness = strictness;
		MO::DataReader reader;
		MO::Registry r;
		MO::SetupValues v;
		if (!reader.Read(text, r, v)) {
			report.Error("", reader.error);
			return report;
		}
		r.formatNumber = spring_lua_number_text;
		registry = std::move(r);
		values = std::move(v);
		report.accepted = true;
		return report;
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("options", static_cast<float>(registry.options.size()));
		v.Add("legacy", static_cast<float>(registry.legacy.size()));
	}

	void Start() override {
		if (registry.options.empty())
			throw content_error("MatchOptions has no usable option registry in data/kt1/matchoptions.json");
		MO::ModOptions opts;
		for (const auto& [k, val] : CGameSetup::GetModOptions()) opts[k] = val;
		resolved = MO::Resolve(registry, opts);
		std::vector<MO::DefFacts> defs;
		for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
			if (ud.id <= 0) continue;   // slot 0 is no def
			MO::DefFacts d;
			d.id = ud.id;
			d.name = ud.name;
			// cp.tier or cp.eco_tier or "1": an empty string is a value in Lua
			d.tierText = HasParam(ud, "tier") ? CustomParam(ud, "tier") : HasParam(ud, "eco_tier") ? CustomParam(ud, "eco_tier") : "1";
			d.commandUnit = CustomParam(ud, "command_unit") == "1";
			d.ecoCode = CustomParam(ud, "eco_code");
			d.is = ud.ident;
			d.ecoMode = CustomParam(ud, "eco_mode");
			d.canMove = ud.canmove;
			d.canFly = ud.canfly;
			d.isFactory = ud.IsFactoryUnit();
			d.upgradeTo = CustomParam(ud, "eco_upgrade_to");
			defs.push_back(std::move(d));
		}
		setup = MO::MakeSetup(values, opts, defs, GAME_SPEED, registry.formatNumber);
		started = false;
		hide.clear();
	}

	// H07: the gadgets' own places
	void LuaPasses(std::vector<LuaPass>& out) const override {
		if (SwitchMode() == Mode::On) OptionsPasses::List(out);
	}
	void RunPass(const std::string& pass, int f) override {
		OptionsPasses::Book b = Passes();
		OptionsPasses::Frame(b, pass, f);
	}
	OrderAnswer PassAllow(const std::string&, const OrderAsk& ask) override {
		return MO::AllowCommand(Passes().setup, ask.def, ask.Id()) ? OrderAnswer::Nothing : OrderAnswer::No;
	}
	bool PassBlow(const std::string&, Blow& blow) override {
		const bool truce = OptionsPasses::Truce(Passes().setup, blow.attacker != NONE_THERE ? blow.attackerTeam : NONE_THERE, blow.team);
		if (truce) blow.damage = 0;
		blow.push = truce ? 0 : 1;
		return true;
	}
	int PassCallIn(const std::string& pass, const std::string& callin, lua_State* L, int first) override {
		OptionsPasses::Book b = Passes();
		return OptionsPasses::CallIn(b, pass, callin, L, first);
	}
	static MatchOptions* Live() {
		MatchOptions* r = static_cast<MatchOptions*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->SwitchMode() == Mode::On) ? r : nullptr;
	}
	const MO::Resolved& Options() const { return resolved; }
	const MO::Setup& SetupOf() const { return setup; }
	const char* Request(const std::string& id, const MO::Value& raw) {   // nullptr: done
		const MO::Option* opt = registry.Find(id);
		if (opt == nullptr) return "unknown option";
		const MO::Value v = MO::Coerce(*opt, raw);
		if (v.IsNil() || !(MO::InDomain(*opt, v) || resolved.lenient)) return "outside the domain";
		if (started && !opt->runtime) return "frozen";
		if (InCheck()) return "check";   // check mode: the Lua's config decides, the rule's stays
		resolved.result.config[id] = v;
		return nullptr;
	}
	bool Change(const std::string& id, const MO::Value& raw) {   // the change of a player or a rule, published
		const char* why = Request(id, raw);
		if (why == nullptr) OptionsPasses::Publish(id, resolved.result.config[id]);
		else if (std::string(why) == "frozen") LOG("[MCH] change of %s ignored: the configuration is frozen", id.c_str());
		return why == nullptr;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "RequiredArchiveVersion", LRequiredArchiveVersion);
		LuaPushRawNamedCFunc(L, "Dropped", LDropped);
		LuaPushRawNamedCFunc(L, "Valid", LValid);
		LuaPushRawNamedCFunc(L, "Get", LGet);
		LuaPushRawNamedCFunc(L, "Submitted", LSubmitted);
		LuaPushRawNamedCFunc(L, "Rated", LRated);
		LuaPushRawNamedCFunc(L, "DevRun", LDevRun);
		LuaPushRawNamedCFunc(L, "Lenient", LLenient);
		LuaPushRawNamedCFunc(L, "SimText", LSimText);
		LuaPushRawNamedCFunc(L, "Request", LRequest);
		LuaPushRawNamedCFunc(L, "CheckClient", LCheckClient);
		LuaPushRawNamedCFunc(L, "Test", LTest);
		LuaPushRawNamedCFunc(L, "AllowUnitCreation", LAllowUnitCreation);
		LuaPushRawNamedCFunc(L, "AllowCommand", LAllowCommand);
		LuaPushRawNamedCFunc(L, "Truce", LTruce);
		LuaPushRawNamedCFunc(L, "Restrict", LRestrict);
		LuaPushRawNamedCFunc(L, "Restricted", LRestricted);
		LuaPushRawNamedCFunc(L, "StartExtra", LStartExtra);
		LuaPushRawNamedCFunc(L, "TruceUntil", LTruceUntil);
		LuaPushRawNamedCFunc(L, "PropsKeep", LPropsKeep);
		LuaPushRawNamedCFunc(L, "PropRemoved", LPropRemoved);
	}

	uint32_t SaveVersion() const override { return MO::SAVE_VERSION; }

	void Save(Core::Registry::Writer& out) const override {
		MO::Save(out, resolved.result.config, started, hide);
	}

	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != MO::SAVE_VERSION) return false;
		// Shadow owns neither the Lua config nor freeze. Menu and sandbox have no match-options facade.
		MO::Config expected;
		const bool liveFacade = !InCheck() && HasMatchOptionsFacade();
		if (liveFacade) {
			if (!ReadPublishedConfig(expected)) return false;
		} else {
			expected = resolved.result.config;
		}
		const bool expectedStarted = liveFacade && gs->GetLuaSimFrame() >= 1; // MCH-001 R5
		if (!MO::LoadChecked(in, resolved.result.config, started, hide, expected, expectedStarted)) return false;
		LOG("[KT1] MatchOptions restored state source=chunk started=%d", int(started));
		return true;
	}

	bool LoadWithoutChunk() override {
		const auto* setup = gameSetup;
		auto* vfs = CVFSHandler::GetGlobalInstance();
		if (setup != nullptr && vfs != nullptr &&
			vfs->FileExistsInArchive(Core::Registry::MATCH_OPTIONS_H06_ARCHIVE, setup->modName, CVFSHandler::Section::Mod))
			return false; // New archives require the actual saved chunk.
		// CREG restores the published game params and sim frame before the KT1 block.
		// The old check owner never used the native config for gameplay.
		if (InCheck() || !HasMatchOptionsFacade()) return true;
		MO::Config saved;
		if (!ReadPublishedConfig(saved)) return false;
		resolved.result.config = std::move(saved);
		started = gs->GetLuaSimFrame() >= 1; // MCH-001 R5: match options freeze on its first sim frame.
		LOG("[KT1] MatchOptions restored state source=legacy-params started=%d", int(started));
		return true;
	}

private:
	OptionsPasses::Book Passes() { return {registry, resolved, setup, started, hide}; }
	static bool HasMatchOptionsFacade() {
		const auto& opts = CGameSetup::GetModOptions();
		const auto enabled = [&opts](const char* name) {
			const auto it = opts.find(name);
			return it != opts.end() && it->second == "1";
		};
		return !enabled("setup_menu") && !enabled("fx_sandbox");
	}

	bool ReadPublishedConfig(MO::Config& saved) const {
		const auto& params = CSplitLuaHandle::GetGameParams();
		for (const auto& [id, baseline] : resolved.result.config) {
			const auto it = params.find("mch_" + id);
			if (it == params.end()) return false;
			const auto& param = it->second.value;
			const float* number = std::get_if<float>(&param);
			switch (baseline.kind) {
				case MO::Value::Kind::Bool:
					if (number == nullptr || (*number != 0.0f && *number != 1.0f)) return false;
					saved.emplace(id, MO::Value::Bool(*number != 0.0f));
					break;
				case MO::Value::Kind::Number:
					if (number == nullptr) return false;
					saved.emplace(id, MO::Value::Number(*number));
					break;
				case MO::Value::Kind::String: {
					const std::string* value = std::get_if<std::string>(&param);
					if (value == nullptr) return false;
					saved.emplace(id, MO::Value::String(*value));
					break;
				}
				case MO::Value::Kind::Nil: return false;
			}
		}
		return true;
	}

	static MatchOptions* Self(lua_State* L) {
		MatchOptions* r = static_cast<MatchOptions*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	bool InCheck() const { return SwitchMode() == Mode::Check; }

	static void Push(lua_State* L, const MO::Value& v) {
		switch (v.kind) {
			case MO::Value::Kind::Nil: lua_pushnil(L); break;
			case MO::Value::Kind::Bool: lua_pushboolean(L, v.b); break;
			case MO::Value::Kind::Number: lua_pushnumber(L, v.n); break;
			case MO::Value::Kind::String: lua_pushsstring(L, v.s); break;
		}
	}
	static MO::Value Read(lua_State* L, int i) {
		switch (lua_type(L, i)) {
			case LUA_TBOOLEAN: return MO::Value::Bool(lua_toboolean(L, i) != 0);
			case LUA_TNUMBER: return MO::Value::Number(lua_tonumber(L, i));
			case LUA_TSTRING: return MO::Value::String(lua_tostring(L, i));
			default: return MO::Value::Nil();
		}
	}
	static void PushFound(lua_State* L, const std::map<std::string, MO::Value>& m, const std::string& id) {
		const auto it = m.find(id);
		if (it == m.end()) lua_pushnil(L); else Push(L, it->second);
	}

	static int LRequiredArchiveVersion(lua_State* L) {
		lua_pushnumber(L, Core::Registry::MATCH_OPTIONS_REQUIRED_ARCHIVE_VERSION);
		return 1;
	}

	static int LDropped(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const auto& dropped = r->resolved.dropped;
		lua_createtable(L, static_cast<int>(dropped.size()), 0);
		int index = 1;
		for (const std::string& option : dropped) {
			lua_pushsstring(L, option);
			lua_rawseti(L, -2, index++);
		}
		return 1;
	}

	static int LValid(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const MO::Error& e = r->resolved.result.err;
		lua_pushboolean(L, r->resolved.result.ok);
		lua_pushsstring(L, e.option);
		lua_pushsstring(L, e.reason);
		lua_pushsstring(L, e.depends);
		return 4;
	}
	static int LGet(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		PushFound(L, r->resolved.result.config, luaL_checkstring(L, 1));
		return 1;
	}
	static int LSubmitted(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		PushFound(L, r->resolved.submitted, luaL_checkstring(L, 1));
		return 1;
	}
	static int LRated(lua_State* L) { MatchOptions* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, r->resolved.result.rated); return 1; }
	static int LDevRun(lua_State* L) { MatchOptions* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, r->resolved.devRun); return 1; }
	static int LLenient(lua_State* L) { MatchOptions* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, r->resolved.lenient); return 1; }
	static int LSimText(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		lua_pushsstring(L, MO::SimText(r->registry, r->resolved.result.config));
		return 1;
	}

	// mch_options O.Request (R3, R5); a second true publishes it
	static int LRequest(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const std::string id = luaL_checkstring(L, 1);
		const char* why = r->Request(id, Read(L, 2));   // DESIGN: the value's place
		if (why == nullptr && !r->InCheck()) OptionsPasses::Publish(id, r->resolved.result.config[id]);
		lua_pushboolean(L, why == nullptr);
		if (why != nullptr) lua_pushstring(L, why);
		return why == nullptr ? 1 : 2;                  // DESIGN: the values pushed
	}
	static int LTest(lua_State* L) {   // a test's value, past the freeze; not published
		MatchOptions* r = Self(L);
		if (r != nullptr) r->resolved.result.config[luaL_checkstring(L, 1)] = Read(L, 2);   // DESIGN: the value's place
		return 0;
	}
	// mch_options O.CheckClient (R6): a table id -> value
	static int LCheckClient(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		MO::Config client;
		for (const MO::Option& o : r->registry.options) {
			lua_getfield(L, 1, o.id.c_str());
			client[o.id] = Read(L, -1);
			lua_pop(L, 1);
		}
		const std::string id = MO::CompareClients(r->registry, r->resolved.result.config, client);
		lua_pushboolean(L, id.empty());
		if (id.empty()) return 1;
		lua_pushsstring(L, id);
		return 2;
	}

	static void Native(MatchOptions* r, const char* what, int a, int b, int c, bool v) {
		if (r->InCheck()) Check::Native(NAME, what, a, b, c, v ? 1.0f : 0.0f);
	}

	static int LAllowUnitCreation(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const int def = luaL_checkint(L, 1);
		const bool v = MO::AllowUnitCreation(r->setup, def);
		Native(r, "allow_create", def, 0, 0, v);
		lua_pushboolean(L, v);
		return 1;
	}
	static int LAllowCommand(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const int def = luaL_checkint(L, 1);
		const int cmd = luaL_checkint(L, 2);
		const bool v = MO::AllowCommand(r->setup, def, cmd);
		Native(r, "allow_command", def, cmd, 0, v);
		lua_pushboolean(L, v);
		return 1;
	}
	// GG.Options.Truce(attackerTeam, team): either may be nil
	static int LTruce(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const bool both = lua_isnumber(L, 1) && lua_isnumber(L, 2);
		const int a = lua_isnumber(L, 1) ? lua_toint(L, 1) : -1;   // keyed per id as the Lua's answer (attacker or -1, team or -1)
		const int t = lua_isnumber(L, 2) ? lua_toint(L, 2) : -1;
		const bool allied = both && teamHandler.IsValidTeam(a) && teamHandler.IsValidTeam(t) &&
			MO::TruceAllied(a, t, [](int from, int to) { return teamHandler.AlliedTeams(from, to); });
		const bool v = MO::Truce(r->setup, both, allied, gs->GetLuaSimFrame());
		Native(r, "truce", a, t, 0, v);
		if (!both) return 0; // GG.Options.Truce could return nil when either team was absent.
		lua_pushboolean(L, v);
		return 1;
	}
	static int LRestrict(lua_State* L) { MatchOptions* r = Self(L); if (r == nullptr) return 0; lua_pushboolean(L, r->setup.restrict); return 1; }
	static int LRestricted(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		if (r->InCheck()) {
			Check::Native(NAME, "restrict", 0, 0, 0, r->setup.restrict ? 1.0f : 0.0f);
			for (const int32_t id : r->setup.restricted) Check::Native(NAME, "restricted", id, 0, 0, 1.0f);
		}
		lua_createtable(L, 0, static_cast<int>(r->setup.restricted.size()));
		for (const int32_t id : r->setup.restricted) {
			lua_pushnumber(L, id);
			lua_pushboolean(L, true);
			lua_rawset(L, -3);
		}
		return 1;
	}
	static int LStartExtra(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		if (r->InCheck()) {
			Check::Native(NAME, "start_mass", 0, 0, 0, r->setup.hasStartExtra ? r->setup.startExtra.first : -1.0f);
			Check::Native(NAME, "start_energy", 0, 0, 0, r->setup.hasStartExtra ? r->setup.startExtra.second : -1.0f);
		}
		if (!r->setup.hasStartExtra) return 0;
		lua_pushnumber(L, r->setup.startExtra.first);
		lua_pushnumber(L, r->setup.startExtra.second);
		return 2;
	}
	static int LTruceUntil(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		if (r->InCheck()) Check::Native(NAME, "truce_until", 0, 0, 0, r->setup.truceUntil);
		lua_pushnumber(L, r->setup.truceUntil);
		return 1;
	}
	static int LPropsKeep(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const N keep = MO::PropsKeep(luaL_checkstring(L, 1));
		if (r->InCheck()) Check::Native(NAME, "props_keep", 0, 0, 0, keep);
		lua_pushnumber(L, keep);
		return 1;
	}
	static int LPropRemoved(lua_State* L) {
		MatchOptions* r = Self(L);
		if (r == nullptr) return 0;
		const N x = luaL_checknumber(L, 1);
		const N z = luaL_checknumber(L, 2);
		const bool v = MO::PropRemoved(x, z, luaL_checknumber(L, 3));
		Native(r, "props", static_cast<int>(std::floor(x)), static_cast<int>(std::floor(z)), 0, v);
		lua_pushboolean(L, v);
		return 1;
	}

	MO::Registry registry;
	MO::SetupValues values;
	MO::Resolved resolved;
	MO::Setup setup;
	bool started = false;
	std::vector<int32_t> hide;   // OptionsPasses.h
};

} // namespace

namespace MatchOptionsApi {

MO::Value Get(const std::string& id) {
	const MatchOptions* r = MatchOptions::Live();
	if (r == nullptr) return MO::Value::Nil();
	const auto it = r->Options().result.config.find(id);
	return it != r->Options().result.config.end() ? it->second : MO::Value::Nil();
}
bool Given(const std::string& id) {
	const MatchOptions* r = MatchOptions::Live();
	return r != nullptr && r->Options().submitted.count(id) != 0;
}
bool Yes(const std::string& id) { return Get(id) == MO::Value::Bool(true); }
float Number(const std::string& id, float none) {
	const MO::Value v = Get(id);
	return v.kind == MO::Value::Kind::Number ? v.n : none;
}
std::string Text(const std::string& id, const char* none) {
	const MO::Value v = Get(id);
	return v.kind == MO::Value::Kind::String ? v.s : none;
}
bool Request(const std::string& id, const MO::Value& v) {
	MatchOptions* r = MatchOptions::Live();
	return r != nullptr && r->Change(id, v);
}
bool Truce(int32_t attackerTeam, int32_t team) {
	const MatchOptions* r = MatchOptions::Live();
	return r != nullptr && OptionsPasses::Truce(r->SetupOf(), attackerTeam, team);
}
bool Restricted(int32_t def) { return Restricted().count(def) != 0; }
const std::set<int32_t>& Restricted() {
	static const std::set<int32_t> none;
	const MatchOptions* r = MatchOptions::Live();
	return r != nullptr ? r->SetupOf().restricted : none;
}
std::pair<float, float> StartExtra() {
	const MatchOptions* r = MatchOptions::Live();
	return r != nullptr && r->SetupOf().hasStartExtra ? r->SetupOf().startExtra : std::pair<float, float>(0.0f, 0.0f);
}

} // namespace MatchOptionsApi

KT1_REGISTER_SYSTEM(MatchOptions, 3100, MatchOptions)

} // namespace KT1
