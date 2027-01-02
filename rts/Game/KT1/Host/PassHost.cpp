/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "PassHost.h"
#include "OrderAsk.h"
#include "PassWatch.h"
#include "StepCosts.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Fakes.h"
#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Data/Required.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Lua/LuaContextData.h"
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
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

constexpr const char* SEES_FAKES = "Intel coverage";   // the pass that makes the fakes: it alone hears of them
constexpr const char* DENIED[] = {"AllowCommand", "AllowUnitCreation", "AllowUnitTransfer", "AllowUnitBuildStep"};   // in a match that is refused
constexpr const char* SANDBOX[] = {"M0 spawn", "Game options", "Missile defence"};   // the passes the effects sandbox keeps (development): the show films defences
// what a pass may list: the call-ins this host hands on
constexpr const char* HANDED[] = {"Initialize", "GameStart", "GameFrame", "RecvLuaMsg", "PlayerAdded", "PlayerRemoved", "TeamDied",
	"UnitCreated", "UnitFinished", "UnitFromFactory", "UnitDestroyed", "UnitTaken", "UnitGiven", "UnitIdle", "UnitDamaged", "UnitPreDamaged",
	"UnitCommand", "UnitLoaded", "UnitUnloaded", "FeatureCreated", "FeatureDestroyed", "FeaturePreDamaged", "ProjectileCreated",
	"ProjectileDestroyed", "Explosion", "CommandFallback", "AllowCommand", "AllowUnitCreation", "AllowUnitTransfer", "AllowUnitTransport",
	"AllowUnitTransportLoad", "AllowUnitTransportUnload", "AllowUnitBuildStep", "AllowUnitCaptureStep", "AllowFeatureBuildStep"};
constexpr int ORDER_CHECK = 2;                   // DESIGN: kt1orderask: on and checked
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

struct Question {
	Rule* rule;
	const Core::Registry::LayerPass* pass;
	const std::string* callin;
	int results;
};
int Run(lua_State* L) {                          // the question, then the arguments
	auto& q = *static_cast<Question*>(lua_touserdata(L, 1));
	q.results = q.rule->PassCallIn(q.pass->name, *q.callin, L, 2);   // DESIGN: the first argument's place
	return lua_gettop(L) >= q.results ? q.results : 0;
}

class Host final : public CEventClient {
public:
	Host() : CEventClient("[KT1Passes]", LUA_HANDLE_ORDER_RULES, true), sandbox(Option("fx_sandbox")) {
		lua_pushcfunction(stack.L, Run);
		runRef = luaL_ref(stack.L, LUA_REGISTRYINDEX);
		Check();
		for (const auto& p : Registry::Get().Passes().All())
			for (const std::string& c : p.callins)
				if (std::none_of(std::begin(HANDED), std::end(HANDED), [&](const char* h) { return c == h; }))
					LOG_L(L_ERROR, "[KT1] pass %s: the engine does not hand on %s", p.name.c_str(), c.c_str());
	}
	// the weapons any pass watches; asked at the first event, when the passes are known
	bool Watched(const std::vector<int32_t> Core::Registry::LayerPass::* list, std::vector<char>& seen, int def) {
		if (seen.empty()) {
			seen.resize(1, 0);
			for (const auto& p : Registry::Get().Passes().All())
				for (const int32_t id : p.*list) {
					if (id < 0) continue;
					if (seen.size() <= static_cast<size_t>(id)) seen.resize(static_cast<size_t>(id) + 1, 0);
					seen[static_cast<size_t>(id)] = 1;
				}
		}
		return def >= 0 && static_cast<size_t>(def) < seen.size() && seen[static_cast<size_t>(def)] != 0;
	}

	bool WantsEvent(const std::string& name) override {
		if (name == "GameFrame") return true;
		if (!missing.empty() && (name == "GameStart" || std::any_of(std::begin(DENIED), std::end(DENIED), [&](const char* d) { return name == d; }))) return true;
		const auto& all = Registry::Get().Passes().All();
		return std::any_of(all.begin(), all.end(), [&](const auto& p) { return Has(p, name); });
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }

	void GameFrame(int frame) override {
		if (!missing.empty()) return Refuse();
		const KT1::StepCosts::Slice timer(KT1::StepCosts::Passes);
		// Profile native GameFrame callbacks separately. Timing never crosses
		// the bridge to the synced Lua state, and this list is diagnostic only.
		std::string measured;
		if (KT1::StepCosts::trace) measured.reserve(1024);
		for (const Listed& l : PassesOf("GameFrame").list) {
			const auto& p = *l.pass;
			Rule* rule = Of(p);
			if (rule == nullptr) continue;
			ScopedTimer t(l.timer);
			const auto start = KT1::StepCosts::trace ? KT1::StepCosts::Clock::now() : KT1::StepCosts::Clock::time_point{};
			rule->RunPass(p.name, frame);
			if (KT1::StepCosts::trace) {
				const int us = KT1::StepCosts::Us(KT1::StepCosts::Clock::now() - start);
				measured += p.name;
				measured += '=';
				measured += std::to_string(us);
				measured += ';';
			}
			if (PassWatch::Watched(p.name, "GameFrame")) {
				lua_pushnumber(stack.L, frame);
				Watcher(false, p, "GameFrame", lua_gettop(stack.L), 0);
				lua_pop(stack.L, 1);
			}
		}
		if (KT1::StepCosts::trace)
			LOG("[KT1Native] f=%d us=%s", frame, measured.c_str());
	}
	// the handler's gadgets get Initialize as they load, in their order
	void Begin() {
		if (missing.empty()) Ask("Initialize", [](lua_State*) {}, false);
	}
	bool Message(const std::string& msg, int player) {   // the first pass that takes it ends it
		bool taken = false;
		if (!missing.empty()) return false;
		Each("RecvLuaMsg", [&](lua_State* L) {
			lua_pushlstring(L, msg.data(), msg.size());
			lua_pushnumber(L, player);
		}, [&](lua_State* L, int first) { return taken = lua_toboolean(L, first) != 0; });
		return taken;
	}
	void GameStart() override {
		if (!missing.empty()) return Refuse();
		Ask("GameStart", [](lua_State*) {}, false);
	}
	void PlayerAdded(int player) override {
		Ask("PlayerAdded", [&](lua_State* L) { lua_pushnumber(L, player); }, false);
	}
	void PlayerRemoved(int player, int reason) override {
		Ask("PlayerRemoved", [&](lua_State* L) {
			lua_pushnumber(L, player);
			lua_pushnumber(L, reason);
		}, false);
	}
	void TeamDied(int team) override {
		Ask("TeamDied", [&](lua_State* L) { lua_pushnumber(L, team); }, false);
	}
	void UnitIdle(const CUnit* u) override {
		Tell("UnitIdle", u, [&](lua_State* L) { Unit(L, *u); });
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
		const auto args = [&](lua_State* L) {
			Unit(L, *u);
			LuaUtils::PushAttackerInfo(L, attacker);
			lua_pushnumber(L, weapon);
		};
		if ((Core::Move::matchSpeed.ruleDirect & Core::Move::RULE_DEATHS) == 0) return Tell("UnitDestroyed", u, args);
		const Only only(*this, Fakes::Is(u));        // as Tell
		const Rule::UnitGone gone{u->id, u->unitDef->id, u->team, weapon};
		Direct("UnitDestroyed", [&](Rule* rule, const std::string& name) { return rule->PassGone(name, gone); }, args);
	}
	void UnitTaken(const CUnit* u, int oldTeam, int newTeam) override { Moved("UnitTaken", u, oldTeam, newTeam); }
	void UnitGiven(const CUnit* u, int oldTeam, int newTeam) override { Moved("UnitGiven", u, newTeam, oldTeam); }
	void UnitDamaged(const CUnit* u, const CUnit* attacker, float damage, int weapon, int projectile, bool paralyzer) override {
		const auto args = [&](lua_State* L) { Damage(L, *u, attacker, damage, weapon, projectile, paralyzer); };
		if (!HitsDirect()) return Tell("UnitDamaged", u, args);
		const Only only(*this, Fakes::Is(u));        // as Tell
		const Rule::Blow hit = BlowOn(*u, attacker, damage, weapon, projectile, paralyzer);
		Direct("UnitDamaged", [&](Rule* rule, const std::string& name) { return rule->PassHit(name, hit); }, args);
	}
	bool UnitPreDamaged(const CUnit* u, const CUnit* attacker, float damage, int weapon, int projectile, bool paralyzer, float* newDamage, float* impulse) override {
		const Only only(*this, Fakes::Is(u));
		const auto args = [&](lua_State* L, float d) { Damage(L, *u, attacker, d, weapon, projectile, paralyzer); };
		if (!HitsDirect()) return Change("UnitPreDamaged", damage, newDamage, impulse, args);
		return ChangeDirect("UnitPreDamaged", BlowOn(*u, attacker, damage, weapon, projectile, paralyzer), newDamage, impulse, &Rule::PassBlow, args);
	}
	bool FeaturePreDamaged(const CFeature* f, const CUnit* attacker, float damage, int weapon, int projectile, float* newDamage, float* impulse) override {
		const auto args = [&](lua_State* L, float d) {
			lua_pushnumber(L, f->id);
			lua_pushnumber(L, f->def->id);
			lua_pushnumber(L, f->team);
			lua_pushnumber(L, d);
			lua_pushnumber(L, weapon);
			lua_pushnumber(L, projectile);
			LuaUtils::PushAttackerInfo(L, attacker);
		};
		if (!HitsDirect()) return Change("FeaturePreDamaged", damage, newDamage, impulse, args);
		Rule::Blow blow{f->id, f->def->id, f->team, damage, false, weapon, projectile};
		Struck(blow, attacker);
		return ChangeDirect("FeaturePreDamaged", blow, newDamage, impulse, &Rule::PassPropBlow, args);
	}
	void UnitCommand(const CUnit* u, const Command& c, int player, bool fromSynced, bool fromLua) override {
		const auto args = [&](lua_State* L) { OrderAsk::Push(L, u, c, player, fromSynced, fromLua); };
		if (!OrderAsk::Direct(c)) return Tell("UnitCommand", u, args);
		const Only only(*this, Fakes::Is(u));        // as Tell
		Orders("UnitCommand", OrderAsk::Of({u->id, u->unitDef->id, u->team}, c, player, fromSynced, fromLua), false, args);
	}
	void UnitLoaded(const CUnit* u, const CUnit* t) override { Cargo("UnitLoaded", u, *t); }
	void UnitUnloaded(const CUnit* u, const CUnit* t) override { Cargo("UnitUnloaded", u, *t); }
	void ProjectileCreated(const CProjectile* p) override {
		Shot("ProjectileCreated", *p, p->owner() != nullptr ? p->owner()->id : -1);   // DESIGN: -1 none, as Lua's
	}
	void ProjectileDestroyed(const CProjectile* p) override { Shot("ProjectileDestroyed", *p, p->GetOwnerID()); }
	bool Explosion(int weapon, const WeaponDef*, const CExplosionParams& e) override {
		if (!Watched(&Core::Registry::LayerPass::blasts, blasts, weapon)) return false;
		const auto args = [&](lua_State* L) {
			lua_pushnumber(L, weapon);
			for (const float v : {e.pos.x, e.pos.y, e.pos.z}) lua_pushnumber(L, v);
			if (e.owner != nullptr) lua_pushnumber(L, e.owner->id);
			else lua_pushnil(L);
			lua_pushnumber(L, e.projectileID);
		};
		bool hidden = false;                         // the first yes: no effect is drawn
		const auto answer = [&](lua_State* L, int first) { hidden = lua_toboolean(L, first) != 0; return hidden; };
		// a blast of no shot has an id that Lua's numbers do not hold exactly: it goes the old way, which alone says what a pass then reads
		if (!HitsDirect() || e.projectileID > LUA_EXACT) {
			Each("Explosion", args, answer);
			return hidden;
		}
		if (!missing.empty()) return false;
		const float at[3] = {e.pos.x, e.pos.y, e.pos.z};
		const int owner = e.owner != nullptr ? e.owner->id : Rule::NONE_THERE;
		const CallIn& c = PassesOf("Explosion");
		for (const Listed& l : c.list) {
			Rule* rule = Of(*l.pass);
			if (rule == nullptr) continue;
			if (!PassWatch::Watched(l.pass->name, "Explosion") && rule->PassBlast(l.pass->name, weapon, at, owner, static_cast<int>(e.projectileID))) continue;
			if (Call(c, l, rule, lua_gettop(stack.L), [&] { args(stack.L); }, answer)) break;
		}
		return hidden;
	}
	bool CommandFallback(const CUnit* u, const Command& c) override {
		bool remove = true;                          // a command no pass knows is removed
		Each("CommandFallback", [&](lua_State* L) { LuaUtils::PushUnitAndCommand(L, u, c); }, [&](lua_State* L, int first) {
			if (lua_toboolean(L, first) == 0) return false;
			remove = lua_gettop(L) <= first || lua_isnil(L, first + 1) || lua_toboolean(L, first + 1) != 0;
			return true;
		});
		return remove;
	}
	bool AllowUnitTransport(const CUnit* t, const CUnit* u) override {
		return Ask("AllowUnitTransport", [&](lua_State* L) {
			Unit(L, *t);
			Unit(L, *u);
		}).first;
	}
	bool AllowUnitTransfer(const CUnit* u, int team, bool capture) override {
		return Ask("AllowUnitTransfer", [&](lua_State* L) {
			Unit(L, *u);
			lua_pushnumber(L, team);
			lua_pushboolean(L, capture);
		}).first;
	}
	bool AllowUnitTransportLoad(const CUnit* t, const CUnit* u, const float3& pos, bool allowed) override { return Transport("AllowUnitTransportLoad", *t, *u, pos, allowed); }
	bool AllowUnitTransportUnload(const CUnit* t, const CUnit* u, const float3& pos, bool allowed) override { return Transport("AllowUnitTransportUnload", *t, *u, pos, allowed); }
	void FeatureCreated(const CFeature* f) override { Feature("FeatureCreated", *f); }
	void FeatureDestroyed(const CFeature* f) override { Feature("FeatureDestroyed", *f); }

	bool AllowCommand(const CUnit* u, const Command& c, int player, bool fromSynced, bool fromLua) override {
		const auto args = [&](lua_State* L) { OrderAsk::Push(L, u, c, player, fromSynced, fromLua); };
		if (!OrderAsk::Direct(c)) return Ask("AllowCommand", args).first;
		return Orders("AllowCommand", OrderAsk::Of({u->id, u->unitDef->id, u->team}, c, player, fromSynced, fromLua), true, args);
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
	struct Only {                                    // while it lives a call-in reaches the one pass that sees fakes
		Only(Host& h, bool is) : host(h), was(h.fake) { h.fake = is; }
		~Only() { host.fake = was; }
		Host& host;
		bool was;
	};
	static bool Has(const Core::Registry::LayerPass& p, std::string_view callin) {
		return std::find(p.callins.begin(), p.callins.end(), callin) != p.callins.end();
	}
	Rule* Of(const Core::Registry::LayerPass& p) const {
		if (sandbox && std::none_of(std::begin(SANDBOX), std::end(SANDBOX), [&](const char* s) { return p.name == s; })) return nullptr;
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
	static void Damage(lua_State* L, const CUnit& u, const CUnit* attacker, float damage, int weapon, int projectile, bool paralyzer) {
		Unit(L, u);
		lua_pushnumber(L, damage);
		lua_pushboolean(L, paralyzer);
		lua_pushnumber(L, weapon);
		lua_pushnumber(L, projectile);
		LuaUtils::PushAttackerInfo(L, attacker);
	}
	void Cargo(const char* callin, const CUnit* u, const CUnit& transport) {
		Tell(callin, u, [&](lua_State* L) {
			Unit(L, *u);
			lua_pushnumber(L, transport.id);
			lua_pushnumber(L, transport.team);
		});
	}
	bool Transport(const char* callin, const CUnit& t, const CUnit& u, const float3& pos, bool allowed) {
		return Ask(callin, [&](lua_State* L) {
			Unit(L, t);
			Unit(L, u);
			for (const float v : {pos.x, pos.y, pos.z}) lua_pushnumber(L, v);
			lua_pushboolean(L, allowed);
		}).first;
	}
	void Shot(const char* callin, const CProjectile& p, int owner) {
		const WeaponDef* wd = p.weapon ? static_cast<const CWeaponProjectile&>(p).GetWeaponDef() : nullptr;
		if (wd == nullptr || !Watched(&Core::Registry::LayerPass::shots, shots, wd->id)) return;
		const auto args = [&](lua_State* L) { for (const int v : {p.id, owner, wd->id}) lua_pushnumber(L, v); };
		if ((Core::Move::matchSpeed.ruleDirect & Core::Move::RULE_SHOTS) == 0) return (void)Ask(callin, args, false);
		const bool made = std::string_view(callin) == "ProjectileCreated";
		Direct(callin, [&](Rule* rule, const std::string& name) { return rule->PassShot(name, made, p.id, owner, wd->id); }, args);
	}
	// a call-in without an answer, as Ask and Each, but a pass that can hears it in the engine
	template<class Hears, class Args> void Direct(const char* callin, Hears hears, Args args) {
		if (!missing.empty()) return;
		const CallIn& c = PassesOf(callin);
		const bool fakesOnly = std::exchange(fake, false);
		for (const Listed& l : c.list) {
			Rule* rule = !fakesOnly || l.seesFakes ? Of(*l.pass) : nullptr;
			if (rule == nullptr) continue;
			if (PassWatch::Watched(l.pass->name, callin) || !hears(rule, l.pass->name)) One(c, l, rule, args);
		}
	}
	static constexpr uint32_t LUA_EXACT = 1u << 24;   // DESIGN: Lua's numbers are floats here: every whole number up to this is one
	static bool HitsDirect() { return (Core::Move::matchSpeed.ruleDirect & Core::Move::RULE_HITS) != 0; }
	static void Struck(Rule::Blow& blow, const CUnit* attacker) {
		if (attacker == nullptr) return;
		blow.attacker = attacker->id;
		blow.attackerDef = attacker->unitDef->id;
		blow.attackerTeam = attacker->team;
	}
	static Rule::Blow BlowOn(const CUnit& u, const CUnit* attacker, float damage, int weapon, int projectile, bool paralyzer) {
		Rule::Blow blow{u.id, u.unitDef->id, u.team, damage, paralyzer, weapon, projectile};
		Struck(blow, attacker);
		return blow;
	}
	static void TakeChange(lua_State* L, int first, float& damage, float& push) {
		if (lua_isnumber(L, first)) damage = lua_tofloat(L, first);
		if (lua_gettop(L) > first && lua_isnumber(L, first + 1)) push = lua_tofloat(L, first + 1);
	}
	// as Change, but a pass that can answers in the engine
	template<class Args> bool ChangeDirect(const char* callin, Rule::Blow blow, float* newDamage, float* impulse, bool (Rule::*answers)(const std::string&, Rule::Blow&), Args args) {
		if (missing.empty()) {
			const CallIn& c = PassesOf(callin);
			const bool fakesOnly = std::exchange(fake, false);
			for (const Listed& l : c.list) {
				Rule* rule = !fakesOnly || l.seesFakes ? Of(*l.pass) : nullptr;
				if (rule == nullptr) continue;
				if (!PassWatch::Watched(l.pass->name, callin) && (rule->*answers)(l.pass->name, blow)) continue;
				Call(c, l, rule, lua_gettop(stack.L), [&] { args(stack.L, blow.damage); }, [&](lua_State* L, int first) {
					TakeChange(L, first, blow.damage, blow.push);
					return false;
				});
			}
		}
		*newDamage = blow.damage;
		*impulse = blow.push;
		return blow.damage == 0.0f && blow.push == 0.0f;
	}
	// each pass gets the damage the one before returned; the last impulse given stands
	template<class Args> bool Change(const char* callin, float damage, float* newDamage, float* impulse, Args args) {
		float now = damage, push = 1.0f;
		Each(callin, [&](lua_State* L) { args(L, now); }, [&](lua_State* L, int first) {
			TakeChange(L, first, now, push);
			return false;
		}, true);
		*newDamage = now;
		*impulse = push;
		return now == 0.0f && push == 0.0f;
	}
	// a unit call-in about a fake reaches the pass that makes the fakes alone
	template<class Args> void Tell(const char* callin, const CUnit* u, Args args) {
		const Only only(*this, Fakes::Is(u));
		Ask(callin, args, false);
	}
	// a question to the passes; allow: the first no ends it. No answer is a yes. -> allow, drop
	template<class Args> std::pair<bool, bool> Ask(const char* callin, Args args, bool allow = true) {
		std::pair<bool, bool> out{true, true};
		if (!missing.empty()) return {!allow, true};    // a refused match: no orders, no building
		Each(callin, args, [&](lua_State* L, int first) {
			if (!allow || lua_isnil(L, first) || lua_toboolean(L, first) != 0) return false;
			out = {false, lua_gettop(L) <= first || lua_toboolean(L, first + 1) != 0};   // the second answer; none is yes
			return true;
		});
		return out;
	}
	// the passes of a call-in in their order, with what each call needs of them; made at its first call, anew if the passes change
	struct Listed {
		const Core::Registry::LayerPass* pass;
		unsigned timer;
		bool seesFakes;
	};
	struct CallIn {
		std::string name;
		std::vector<Listed> list;
	};
	const CallIn& PassesOf(const char* callin) {
		const auto& all = Registry::Get().Passes().All();
		if (listedFrom != all.data() || listedCount != all.size()) {
			lists.clear();
			listedFrom = all.data();
			listedCount = all.size();
		}
		for (const auto& c : lists) if (c->name == callin) return *c;
		auto made = std::make_unique<CallIn>();
		made->name = callin;
		const auto& rules = Registry::Get().All();
		for (const auto& p : all) {
			if (!(Has(p, callin) || (p.callins.empty() && made->name == "GameFrame"))) continue;
			if (p.id < 0 || static_cast<size_t>(p.id) >= rules.size()) continue;
			made->list.push_back({&p, hashString(rules[static_cast<size_t>(p.id)]->TimerName().c_str()), p.name == SEES_FAKES});
		}
		lists.push_back(std::move(made));
		return *lists.back();
	}
	// An order without Lua (kt1orderask): every pass in its order answers or hears it in the engine; one that cannot, and one a watcher
	// asked for, gets the call-in as before. The first no ends it, as in Ask. 2: a pass that says it has no part in the order is asked
	// through Lua as well, and a no there is logged.
	template<class Args> bool Orders(const char* callinName, const OrderAsk& ask, bool allow, Args args) {
		if (!missing.empty()) return !allow;         // a refused match: no orders
		const CallIn& callin = PassesOf(callinName);
		const bool fakesOnly = std::exchange(fake, false);
		const bool check = Core::Move::matchSpeed.orderAsk == ORDER_CHECK;
		for (const Listed& l : callin.list) {
			const auto& p = *l.pass;
			Rule* rule = !fakesOnly || l.seesFakes ? Of(p) : nullptr;
			if (rule == nullptr) continue;
			if (!PassWatch::Watched(p.name, callinName)) {
				if (!allow) {
					if (rule->PassHears(p.name, ask)) continue;
				} else if (const OrderAnswer said = rule->PassAllow(p.name, ask); said == OrderAnswer::No) return false;
				else if (said == OrderAnswer::Nothing && check) {
					if (!One(callin, l, rule, args)) LOG_L(L_ERROR, "[KT1Passes] MISMATCH pass %s: no part in order %d of unit %d, but its call-in refuses", p.name.c_str(), ask.Id(), ask.unit);
					continue;
				} else if (said != OrderAnswer::Ask) continue;
			}
			if (!One(callin, l, rule, args) && allow) return false;
		}
		return true;
	}
	// one pass asked through Lua; false: it says no
	template<class Args> bool One(const CallIn& callin, const Listed& l, Rule* rule, Args args) {
		lua_State* L = stack.L;
		bool yes = true;
		Call(callin, l, rule, lua_gettop(L), [&] { args(L); }, [&](lua_State*, int first) {
			yes = lua_isnil(L, first) || lua_toboolean(L, first) != 0;
			return false;
		});
		return yes;
	}
	// every pass with the call-in in order; answer(state, the first answer's place), where there is one, ends it with true
	// The arguments are made once and copied to each pass (a pass only reads them), or for each pass where `anew`
	template<class Args, class Answer> void Each(const char* callinName, Args args, Answer answer, bool anew = false) {
		if (!missing.empty()) return;                // a refused match runs no pass
		const CallIn& callin = PassesOf(callinName);
		const bool fakesOnly = std::exchange(fake, false);   // the calls a pass causes are about other units
		if (callin.list.empty()) return;
		lua_State* L = stack.L;
		const int base = lua_gettop(L);
		int top = base;                              // above the arguments, where they are kept
		lua_checkstack(L, STACK);
		if (!anew) {
			args(L);
			top = lua_gettop(L);
			lua_checkstack(L, STACK);
		}
		const auto give = [&] {
			if (anew) args(L);
			else for (int i = base + 1; i <= top; ++i) lua_pushvalue(L, i);
		};
		for (const Listed& l : callin.list) {
			Rule* rule = !fakesOnly || l.seesFakes ? Of(*l.pass) : nullptr;
			if (rule == nullptr) continue;
			if (Call(callin, l, rule, top, give, answer)) break;
		}
		lua_settop(L, base);
	}
	// one pass's call-in: the arguments are given above stack place `top`; true: the answer ends the round
	template<class Give, class Answer> bool Call(const CallIn& callin, const Listed& l, Rule* rule, int top, Give give, Answer answer) {
		lua_State* L = stack.L;
		const auto& p = *l.pass;
		ScopedTimer t(l.timer);
		Question q{rule, &p, &callin.name, 0};
		const bool watched = PassWatch::Watched(p.name, callin.name.c_str());
		lua_checkstack(L, STACK);
		if (watched) {
			give();
			Watcher(true, p, callin.name.c_str(), top + 1, 0);
			lua_settop(L, top);
		}
		lua_rawgeti(L, LUA_REGISTRYINDEX, runRef);
		lua_pushlightuserdata(L, &q);
		give();
		if (lua_pcall(L, lua_gettop(L) - top - 1, LUA_MULTRET, 0) != 0) {
			LOG_L(L_ERROR, "[KT1] pass %s, %s: %s", p.name.c_str(), callin.name.c_str(), lua_isstring(L, -1) ? lua_tostring(L, -1) : "error");
			lua_settop(L, top);
			return false;
		}
		if (watched) {
			const int answers = lua_gettop(L);
			give();
			Watcher(false, p, callin.name.c_str(), answers + 1, answers - top);
			lua_settop(L, answers);
		}
		const bool end = lua_gettop(L) > top && answer(L, top + 1);
		lua_settop(L, top);
		return end;
	}

	// development: a watcher is told; the arguments are the stack's from `first` up, the answers the `answers` values below them
	void Watcher(bool before, const Core::Registry::LayerPass& p, const char* callin, int first, int answers) {
		PassWatch::Tell(before, p.name, callin, stack.L, first, lua_gettop(stack.L), first - answers, first - 1);
	}

	void Check() {
		if (Registry::Get().Passes().All().empty()) return;   // another game: nothing here to play without
		CFileHandler file(Data::REQUIRED, SPRING_VFS_MOD);     // the game's own, packed or a folder
		std::string text;
		if (!file.FileExists() || !file.LoadStringData(text)) {
			missing = Data::REQUIRED;
			return;
		}
		missing = Data::MissingSystems(text, [](const std::string& name) {
			const Rule* r = Registry::Get().Find(name.c_str());
			return r != nullptr && r->Enabled() && r->SwitchMode() == Rule::Mode::On;
		});
	}
	void Refuse() {
		if (!told) LOG_L(L_ERROR, "[KT1] this game requires %s%s", missing == Data::REQUIRED ? Data::REQUIRED : "native ",
			missing == Data::REQUIRED ? ", which its package lacks" : (missing + " in mode on: use the team engine, or an older game build").c_str());
		told = true;
		if (ended || game == nullptr) return;
		ended = true;
		game->GameEnd({});
	}

	Stack stack;
	int runRef = LUA_NOREF;                          // Run, made once
	std::vector<std::unique_ptr<CallIn>> lists;      // by call-in
	const void* listedFrom = nullptr;                // the passes they were made from
	size_t listedCount = 0;
	std::vector<char> shots, blasts;                 // by weapon def: some pass watches it
	std::string missing;
	bool told = false, ended = false;
	const bool sandbox;
	bool fake = false;                               // the call-in is about a fake
};

// not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit
std::unique_ptr<Host> host;

} // namespace

void Start() {
	Reset();
	// the menu shell has no match
	if (Option("frontend") && Option("setup_menu")) return;
	if (Exists("LuaRules/kt1_passes.lua")) return;
	host = std::make_unique<Host>();
	eventHandler.AddClient(host.get());
	LOG("[KT1] passes: %d, run by the engine", static_cast<int>(Registry::Get().Passes().All().size()));
}
void Reset() {
	if (host == nullptr) return;
	eventHandler.RemoveClient(host.get());
	host.reset();
}
void Begin() {
	if (host != nullptr) host->Begin();
}
bool Message(const std::string& msg, int player) { return host != nullptr && host->Message(msg, player); }

const char* SyncedFile() { return !Exists("LuaRules/main.lua") && Exists("LuaRules/dev_main.lua") ? "LuaRules/dev_main.lua" : "LuaRules/main.lua"; }
const char* UnsyncedFile() { return !Exists("LuaRules/draw.lua") && Exists("LuaRules/dev_draw.lua") ? "LuaRules/dev_draw.lua" : "LuaRules/draw.lua"; }

} // namespace KT1::PassHost
