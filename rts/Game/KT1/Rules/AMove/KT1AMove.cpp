/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove (family ORDERS, steps S03 and S04): the attack-move task of ord_orders.lua, run by the engine. The task's
// rules are Core/AMove; this file gives the walk system Orders calls in its step, and hears deaths.
//
// Switch kt1_amove, default off, no family switch yet: it needs system Orders running the unit turn natively (S12), which
// starts the tasks and keeps the family's own steps, and system Targeting on. With the Lua's turn still running, switching
// it on would drive every attack-move twice. No check mode: the family's proof is the same seed with the family off and on.
// The walk runs inside Spring.KT1.Orders.Step (ord_orders' GameFrame, numbered as that frame), between Orders' pre-turn
// and its turn, only while this system is installed.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/AMove/AMoveSave.h: every task in slot order with all its columns
//             and its route, the wheel's last step, the changed and stepping lists, the seen cache, the attackers, and
//             this step's started and events. Rebuilt, not saved: the wheel's entries (from due and pickDue), the params
//             (Ready, from the config and Orders' shared config, loaded before this rule), the scratch and the own-step list.

#include <memory>
#include <string>

#include "AMoveApi.h"
#include "AMoveBridge.h"
#include "AMoveRuntime.h"
#include "AMoveTraceFeed.h"
#include "Game/KT1/Core/AMove/AMoveSave.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Game/KT1/Rules/Targeting/TargetingApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {

namespace AMove {

namespace {

std::unique_ptr<Runtime>& Instance() {
	// never destroyed: the engine's allocator is gone when a static of this size would be (crash at exit)
	static auto& runtime = *new std::unique_ptr<Runtime>();
	return runtime;
}

void Ready(Runtime& r) {
	const Core::Orders::OrdersConfig& config = Orders::Internal::Config();
	r.params = Core::AMove::MakeParams(config, r.config, Orders::Internal::Defs());
	r.state.Init(static_cast<int32_t>(unitHandler.MaxUnits()), teamHandler.ActiveAllyTeams(), r.params);
	r.ready = true;
	if (!Targeting::Active()) LOG_L(L_WARNING, "[KT1] AMove: system Targeting is off, so attack-moving units only drive");
}

} // namespace

void Install(const Core::Orders::AMoveConfig& config) {
	Instance() = std::make_unique<Runtime>();
	Instance()->config = config;
}

void Uninstall() { Instance().reset(); }

Runtime* Live() {
	Runtime* r = Instance().get();
	if (r == nullptr) return nullptr;
	if (!r->ready && Core::Rate::IsSet()) Ready(*r);
	return r->ready ? r : nullptr;
}

Core::AMove::Walker WalkerOf(Runtime& r, int step) {
	return {r.state, r.port, r.params, Orders::Internal::Config().patrol, r.scratch, step};
}

// ord_orders.lua AMoveFrame: the units due, and those the family holds a step for
void Walk(const SimContext& c) {
	Runtime* r = Live();
	if (r == nullptr) return;
	r->own.clear();
	for (const int32_t unit : r->state.units.index.AscendingIds()) {
		if (r->port.OwnStepOf(unit).kind != Core::Orders::OwnKind::None) r->own.push_back(unit);
	}
	Core::AMove::Walker w = WalkerOf(*r, c.frame);
	Core::AMove::RunWalk(w, r->own);
}

} // namespace AMove

namespace {

constexpr const char* SYSTEM = "AMove";
constexpr int CLIENT_ORDER = LUA_HANDLE_ORDER_RULES + 3;   // DESIGN: after LuaRules, as the family's other clients

class Deaths final : public CEventClient {
public:
	Deaths() : CEventClient("[KT1AMove]", CLIENT_ORDER, true) {}
	bool WantsEvent(const std::string& name) override { return name == "UnitDestroyed"; }
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void UnitDestroyed(const CUnit* u, const CUnit*, int) override {
		AMove::Runtime* r = AMove::Live();
		if (r == nullptr || Fakes::Is(u)) return;
		Core::AMove::Walker w = AMove::WalkerOf(*r, gs->frameNum);
		Core::AMove::UnitDestroyed(w, u->id);
	}
};

void RegisterDeaths() {
	// not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit
	static Deaths* client = nullptr;
	if (client == nullptr) client = new Deaths();
	else eventHandler.RemoveClient(client);
	eventHandler.AddClient(client);
}

class AMoveRule : public Rule {
public:
	AMoveRule()
		: Rule({SYSTEM, 1, true, "LuaRules/Gadgets/ord_orders.lua (attack-move task)", false, false, false,
		        Core::Registry::Persist::Saved}) {}
	~AMoveRule() override {
		AMove::ResetShadow();
		AMove::Uninstall();
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		AMove::Install(config);
		RegisterDeaths();
		LOG("[KT1] %s: native attack-move", SYSTEM);
	}

	// a leading flag: whether a running state follows (none while the system is not installed)
	uint32_t SaveVersion() const override { return Core::AMove::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		const AMove::Runtime* r = AMove::Live();
		out.Bool(r != nullptr);
		if (r != nullptr) Core::AMove::SaveState(r->state, out);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != Core::AMove::SAVE_VERSION) return false;
		const bool running = in.Bool();
		// Live() runs Ready first (the rate is set at the registry's init): params from the config and Orders' shared
		// config (Orders loads first, run order 200), and a fresh State whose unit limit LoadState compares
		AMove::Runtime* r = AMove::Live();
		if (!running) return in.Ok() && (r == nullptr || r->state.units.index.Size() == 0);
		return r != nullptr && Core::AMove::LoadState(r->state, in);   // a save with tasks needs the system installed
	}

	void PushLua(lua_State* L) override { PushAMoveBridge(L); }

private:
	Core::Orders::AMoveConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(AMove, 2300, AMoveRule)   // DESIGN: OrdersInternal.h RUN_ORDER_AMOVE

} // namespace KT1
