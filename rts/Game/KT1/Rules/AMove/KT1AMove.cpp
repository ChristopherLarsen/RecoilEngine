/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove (family ORDERS, steps S03 and S04): the attack-move task of ord_orders.lua, run by the engine. The task's
// rules are Core/AMove; this file gives the walk system Orders calls in its step, and hears deaths.
//
// Switch kt1_amove, default off, no family switch yet: it needs system Orders running the unit turn natively (S12), which
// starts the tasks and keeps the family's own steps, and system Targeting on. With the Lua's turn still running, switching
// it on would drive every attack-move twice. No check mode: the family's proof is the same seed with the family off and on.
// The walk runs inside Spring.KT1.Orders.Step (ord_orders' GameFrame, numbered as that frame), between Orders' pre-turn
// and its turn, only while this system is installed.

#include <memory>
#include <string>

#include "AMoveApi.h"
#include "AMoveBridge.h"
#include "AMoveRuntime.h"
#include "AMoveTraceFeed.h"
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
	static std::unique_ptr<Runtime> runtime;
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
	AMoveRule() : Rule({SYSTEM, 1, true, "LuaRules/Gadgets/ord_orders.lua (attack-move task)", false, false}) {}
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

	void PushLua(lua_State* L) override { PushAMoveBridge(L); }

private:
	Core::Orders::AMoveConfig config;
};

} // namespace

KT1_REGISTER_SYSTEM(AMove, 2300, AMoveRule)   // DESIGN: OrdersInternal.h RUN_ORDER_AMOVE

} // namespace KT1
