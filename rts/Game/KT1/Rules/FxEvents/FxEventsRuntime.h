/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the running system, shared by the rule's files (FxEventsRule.cpp, its world, the API, the Lua bridge and
// the check-mode table). Synced. Nothing outside Rules/FxEvents includes this.
//
// Every call into the Core goes through Run (or the phase functions): it computes into `out`, and the outputs are carried
// out at once through a SimContext, in the order made. In check mode nothing is written: the events go to the compare.

#ifndef KT1_FX_EVENTS_RUNTIME_H
#define KT1_FX_EVENTS_RUNTIME_H

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"
#include "Game/KT1/Core/FxEvents/FxLogic.h"
#include "Game/KT1/Core/FxEvents/FxRuleAdapter.h"
#include "Game/KT1/Core/FxEvents/FxRuleCheck.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/FxEvents/FxEventsPublish.h"
#include "System/GlobalRNG.h"

class CEventClient;
class CUnit;
class float3;
struct lua_State;

namespace KT1::Fx {

constexpr const char* NAME = "FxEvents";

// deletes the event client (its type is the world file's own)
struct ClientDelete {
	void operator()(CEventClient* client) const;
};
using ClientPtr = std::unique_ptr<CEventClient, ClientDelete>;

class System {
public:
	System();
	~System();
	System(const System&) = delete;
	System& operator=(const System&) = delete;

	void Start();                                          // game setup: defs, state, names, the event client
	Core::Fx::FxEnv Env();                                 // at the current step
	void Deliver(const SimContext& c);                     // carries `out` out and clears it
	static bool FeatureHiddenAtSave(int32_t feature);
	void RestoreHiddenFeatures();                         // H06: CREG restores motion, but not the draw flag
	void Flush();                                          // Deliver, for a call outside a phase

	// a call into the Core from outside a phase (an event, the API, the bridge)
	template<class F> auto Run(F&& fn) {
		const Check::Running running(NAME, checking);
		const Core::Fx::FxEnv env = Env();
		if constexpr (std::is_void_v<decltype(fn(env))>) {
			fn(env);
			Flush();
		} else {
			const auto result = fn(env);
			Flush();
			return result;
		}
	}

	// the step's parts the Lua gadgets run at their own places: "budget" (fx_core), "build" (fx_build_sets),
	// "deaths" (fx_death_sets, its UnitDestroyed included), "wrecks" (fx_wreck_physics). false: no such part
	bool Drive(std::string_view part);
	bool RunPart(std::string_view part);                   // a driven part, now; false: not driven (it ran at FrameStart)
	void Died(const CUnit& unit);                          // driven deaths: the dead unit's sets, in its call-in
	void FrameStart(const SimContext& c);                  // the parts no gadget drives: the budget's step, then the step
	void FrameEnd(const SimContext& c);                    // the draw samples; check mode: the step's compare
	void PushWrecks(const Core::Fx::FxEnv& env, int32_t weaponDef, const float3& at);

	// effect names (resolved once each; synced calls only)
	const Core::Fx::EffectRef& Ref(std::string_view name);
	Core::Fx::EffectRef RefOf(int32_t effect) const;       // by the id Ref gave
	bool MoveEffect(Core::Fx::MoveKind kind, Core::Fx::SizeBucket size, const Core::Fx::Vec3& pos);
	bool ForwardBlast(Core::Fx::BlastClass cls, Core::Fx::BlastFamily family, Core::Fx::Faction faction,
		const Core::Fx::Vec3& pos, int32_t weaponDef);

	const Core::Fx::SynWeapon* Weapon(int32_t weaponDef) const;

	Core::Fx::FxEventsConfig config;
	Core::Fx::FxRuleOptions options;
	Core::Fx::FxDefs defs;
	Core::Fx::FxState state;
	Core::Fx::FxOutput out;
	Core::Fx::WorldQuery world;
	Core::Fx::FxRuleCheck check;
	CGlobalSyncedRNG shadowRandom;                         // check mode draws from a copy: the game's stream is not touched
	std::unique_ptr<Publisher> publisher;                  // the draw samples; none in check mode (the Lua draws)
	float gravity = 0.0f;                                  // elmos per step squared, as read at load
	bool checking = false;
	bool started = false;
	uint32_t driven = 0;                                   // bit per driven part (FxEventsRule.cpp PARTS)
	uint32_t forwarded = 0, capped = 0;                    // ForwardBlast's calls (the bridge's CombatStats)

private:
	void SetupWorld();
	void SetupNames();
	void SetupMoves();

	std::unique_ptr<Core::Fx::FxCatalog> catalog;                 // the Lua budget's name table and the pooled names
	std::unordered_map<std::string, Core::Fx::EffectRef> names;   // looked up only, never walked
	std::unordered_map<int32_t, Core::Fx::EffectRef> byId;        // looked up only, never walked
	std::array<float, static_cast<size_t>(Core::Fx::MoveKind::Count)> moveMinScale{};
	std::array<bool, static_cast<size_t>(Core::Fx::MoveKind::Count)> moveKnown{};
	std::vector<Core::Fx::WreckNear> near;
	ClientPtr client;
};

System* Live();      // started with the switch on; else nullptr
System* Shadow();    // started in check mode; else nullptr
System* Held();      // the rule's System, started or not
void SetSystem(System* system);   // the rule's own: its System while it exists

ClientPtr MakeEventClient(System& system);
Core::Fx::Vec3 ToVec(const float3& v);
Core::Fx::UnitNow NowOf(const CUnit& u);

void PushCheckTable(lua_State* L);   // Spring.KT1.FxEvents: what the Lua reports in check mode
int LuaSilo(lua_State* L);           // Spring.KT1.Fx.Silo

} // namespace KT1::Fx

#endif
