/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "PassHost.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Fakes.h"
#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Lua/LuaContextData.h"
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1::PassHost {
namespace {

constexpr const char* REQUIRED = "data/kt1/required.json";
constexpr int STACK = 24;                        // DESIGN: room for a call-in's arguments and answers

bool Exists(const char* file) { return CFileHandler::FileExists(file, SPRING_VFS_MOD); }
bool Option(const char* name) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(name);
	return it != options.end() && it->second == "1";
}

// The arguments of a call-in travel on this state: no chunk is ever loaded into it.
struct Stack {
	Stack() : data(false, true) {
		data.synced = true;
		data.fullRead = true;
		data.readTeam = data.readAllyTeam = CEventClient::AllAccessTeam;
		L = LUA_OPEN(&data);
		lua_checkstack(L, STACK);
	}
	~Stack() { LUA_CLOSE(&L); }
	luaContextData data;
	lua_State* L = nullptr;
};

struct Asked {
	Rule* rule;
	const Core::Registry::LayerPass* pass;
	const char* callin;
	int results;
};
int Run(lua_State* L) {                          // the question, then the arguments
	auto& q = *static_cast<Asked*>(lua_touserdata(L, 1));
	q.results = q.rule->PassCallIn(q.pass->name, q.callin, L, 2);   // DESIGN: the first argument's place
	return lua_gettop(L) >= q.results ? q.results : 0;
}

class Host final : public CEventClient {
public:
	Host() : CEventClient("[KT1Passes]", LUA_HANDLE_ORDER_RULES, true) { Check(); }

	bool WantsEvent(const std::string& name) override {
		if (name == "GameFrame") return true;
		const auto& all = Registry::Get().Passes().All();
		return std::any_of(all.begin(), all.end(), [&](const auto& p) { return Has(p, name); });
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }

	void GameFrame(int frame) override {
		if (!missing.empty()) return Refuse();
		for (const auto& p : Registry::Get().Passes().All()) {
			Rule* rule = p.callins.empty() || Has(p, "GameFrame") ? Of(p) : nullptr;
			if (rule == nullptr) continue;
			ScopedTimer t(hashString(rule->TimerName().c_str()));
			rule->RunPass(p.name, frame);
		}
	}
	void UnitCreated(const CUnit* u, const CUnit* builder) override {
		Tell("UnitCreated", u, [&](lua_State* L) {
			Unit(L, *u);
			if (builder != nullptr) lua_pushnumber(L, builder->id);
		});
	}
	void UnitFinished(const CUnit* u) override {
		Tell("UnitFinished", u, [&](lua_State* L) { Unit(L, *u); });
	}
	void UnitFromFactory(const CUnit* u, const CUnit* factory, bool userOrders) override {
		Tell("UnitFromFactory", u, [&](lua_State* L) {
			Unit(L, *u);
			lua_pushnumber(L, factory->id);
			lua_pushnumber(L, factory->unitDef->id);
			lua_pushboolean(L, userOrders);
		});
	}
	void UnitDestroyed(const CUnit* u, const CUnit* attacker, int weapon) override {
		Tell("UnitDestroyed", u, [&](lua_State* L) {
			Unit(L, *u);
			LuaUtils::PushAttackerInfo(L, attacker);
			lua_pushnumber(L, weapon);
		});
	}
	void UnitTaken(const CUnit* u, int oldTeam, int newTeam) override { Moved("UnitTaken", u, oldTeam, newTeam); }
	void UnitGiven(const CUnit* u, int oldTeam, int newTeam) override { Moved("UnitGiven", u, newTeam, oldTeam); }
	void FeatureCreated(const CFeature* f) override { Feature("FeatureCreated", *f); }
	void FeatureDestroyed(const CFeature* f) override { Feature("FeatureDestroyed", *f); }

	bool AllowCommand(const CUnit* u, const Command& c, int player, bool fromSynced, bool fromLua) override {
		return Ask("AllowCommand", [&](lua_State* L) {
			LuaUtils::PushUnitAndCommand(L, u, c);
			lua_pushnumber(L, player);
			lua_pushboolean(L, fromSynced);
			lua_pushboolean(L, fromLua);
		}).first;
	}
	std::pair<bool, bool> AllowUnitCreation(const UnitDef* def, const CUnit* builder, const BuildInfo* site) override {
		return Ask("AllowUnitCreation", [&](lua_State* L) {
			lua_pushnumber(L, def->id);
			lua_pushnumber(L, builder->id);
			lua_pushnumber(L, builder->team);
			if (site == nullptr) return;
			for (const float v : {site->pos.x, site->pos.y, site->pos.z}) lua_pushnumber(L, v);
			lua_pushnumber(L, site->buildFacing);
		});
	}
	bool AllowUnitBuildStep(const CUnit* b, const CUnit* u, float part) override { return Step("AllowUnitBuildStep", *b, u->id, u->unitDef->id, part); }
	bool AllowUnitCaptureStep(const CUnit* b, const CUnit* u, float part) override { return Step("AllowUnitCaptureStep", *b, u->id, u->unitDef->id, part); }
	bool AllowFeatureBuildStep(const CUnit* b, const CFeature* f, float part) override { return Step("AllowFeatureBuildStep", *b, f->id, f->def->id, part); }

private:
	static bool Has(const Core::Registry::LayerPass& p, std::string_view callin) {
		return std::find(p.callins.begin(), p.callins.end(), callin) != p.callins.end();
	}
	static Rule* Of(const Core::Registry::LayerPass& p) {
		const auto& rules = Registry::Get().All();
		if (p.id < 0 || static_cast<size_t>(p.id) >= rules.size()) return nullptr;
		Rule* r = rules[static_cast<size_t>(p.id)].get();
		return r->Enabled() ? r : nullptr;
	}
	static void Unit(lua_State* L, const CUnit& u) {
		lua_pushnumber(L, u.id);
		lua_pushnumber(L, u.unitDef->id);
		lua_pushnumber(L, u.team);
	}
	void Moved(const char* callin, const CUnit* u, int team, int other) {
		Tell(callin, u, [&](lua_State* L) {
			lua_pushnumber(L, u->id);
			lua_pushnumber(L, u->unitDef->id);
			lua_pushnumber(L, team);
			lua_pushnumber(L, other);
		});
	}
	void Feature(const char* callin, const CFeature& f) {
		Ask(callin, [&](lua_State* L) {
			lua_pushnumber(L, f.id);
			lua_pushnumber(L, f.allyteam);
		}, false);
	}
	bool Step(const char* callin, const CUnit& builder, int id, int def, float part) {
		return Ask(callin, [&](lua_State* L) {
			lua_pushnumber(L, builder.id);
			lua_pushnumber(L, builder.team);
			lua_pushnumber(L, id);
			lua_pushnumber(L, def);
			lua_pushnumber(L, part);
		}).first;
	}
	// a unit call-in about a fake reaches no pass (gamedata/fake_units.lua)
	template<class Args> void Tell(const char* callin, const CUnit* u, Args args) {
		if (!Fakes::Is(u)) Ask(callin, args, false);
	}
	// every pass with the call-in in order; allow: the first no ends it. No answer is a yes. -> allow, drop
	template<class Args> std::pair<bool, bool> Ask(const char* callin, Args args, bool allow = true) {
		lua_State* L = stack.L;
		const int top = lua_gettop(L);
		for (const auto& p : Registry::Get().Passes().All()) {
			Rule* rule = Has(p, callin) ? Of(p) : nullptr;
			if (rule == nullptr) continue;
			ScopedTimer t(hashString(rule->TimerName().c_str()));
			Asked q{rule, &p, callin, 0};
			lua_checkstack(L, STACK);
			lua_pushcfunction(L, Run);
			lua_pushlightuserdata(L, &q);
			args(L);
			if (lua_pcall(L, lua_gettop(L) - top - 1, LUA_MULTRET, 0) != 0) {
				LOG_L(L_ERROR, "[KT1] pass %s, %s: %s", p.name.c_str(), callin, lua_isstring(L, -1) ? lua_tostring(L, -1) : "error");
				lua_settop(L, top);
				continue;
			}
			const bool answered = lua_gettop(L) > top && !lua_isnil(L, top + 1);
			const bool yes = !answered || lua_toboolean(L, top + 1) != 0;
			const bool drop = lua_gettop(L) < top + 2 || lua_toboolean(L, top + 2) != 0;   // DESIGN: the second answer; none is yes
			lua_settop(L, top);
			if (allow && !yes) return {false, drop};
		}
		return {true, true};
	}

	void Check() {
		CFileHandler file(REQUIRED, SPRING_VFS_ZIP);
		std::string text, error;
		if (!file.LoadStringData(text)) return;
		Data::Node root;
		const Data::Node* list = Data::ReadObject(text, root, error) ? root.Find("systems") : nullptr;
		if (list == nullptr) {
			missing = REQUIRED;
			return;
		}
		for (const auto& name : list->items) {
			const Rule* r = Registry::Get().Find(name.text.c_str());
			if (r == nullptr || !r->Enabled() || r->SwitchMode() != Rule::Mode::On) missing += (missing.empty() ? "" : ", ") + name.text;
		}
	}
	void Refuse() {
		if (told) return;
		told = true;
		LOG_L(L_ERROR, "[KT1] this game requires native %s in mode on: use the team engine, or an older game build", missing.c_str());
		if (game != nullptr) game->GameEnd({});
	}

	Stack stack;
	std::string missing;
	bool told = false;
};

// not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit
std::unique_ptr<Host> host;

} // namespace

void Start() {
	Reset();
	// the menu shell has no match; the effects sandbox runs without the rules' passes (development)
	if (Option("frontend") && Option("setup_menu")) return;
	if (Option("fx_sandbox") || Exists("LuaRules/kt1_passes.lua")) return;
	host = std::make_unique<Host>();
	eventHandler.AddClient(host.get());
	LOG("[KT1] passes: %d, run by the engine", static_cast<int>(Registry::Get().Passes().All().size()));
}
void Reset() {
	if (host == nullptr) return;
	eventHandler.RemoveClient(host.get());
	host.reset();
}

const char* SyncedFile() { return !Exists("LuaRules/main.lua") && Exists("LuaRules/dev_main.lua") ? "LuaRules/dev_main.lua" : "LuaRules/main.lua"; }
const char* UnsyncedFile() { return !Exists("LuaRules/draw.lua") && Exists("LuaRules/dev_draw.lua") ? "LuaRules/dev_draw.lua" : "LuaRules/draw.lua"; }

} // namespace KT1::PassHost
