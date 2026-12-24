/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: the calls of AMoveApi.h (LUA-FREE S03). Each does nothing while the system is off.

#include "AMoveApi.h"

#include "AMoveRuntime.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"

namespace KT1::AMove {

namespace CA = Core::AMove;

const CA::State* State() {
	const Runtime* r = Live();
	return r ? &r->state : nullptr;
}

void ConfigChanged() {
	if (Runtime* r = Live(); r != nullptr)
		r->params = CA::MakeParams(Orders::Internal::Config(), r->config, Orders::Internal::Defs());
}

void Start(const SimContext& context, int unit, std::uint32_t tag, float x, float y, float z) {
	Runtime* r = Live();
	if (r == nullptr) return;
	CA::Walker w = WalkerOf(*r, context.frame);
	CA::StartTask(w, unit, tag, {x, y, z});
}

bool Running(int unit, std::uint32_t tag) {
	const Runtime* r = Live();
	return r != nullptr && r->state.Running(unit, tag);
}

bool Fights(int unit, std::uint32_t tag, int target) {
	const CA::State* s = State();
	if (s == nullptr || !s->Running(unit, tag)) return false;
	const auto slot = s->SlotOf(unit);
	return s->mode[slot] == static_cast<uint8_t>(CA::Mode::Fight) && s->target[slot] == target;
}

void End(const SimContext& context, int unit) {
	Runtime* r = Live();
	if (r == nullptr) return;
	CA::Walker w = WalkerOf(*r, context.frame);
	CA::EndTask(w, unit);
}

void UnitDestroyed(const SimContext& context, int unit) {
	Runtime* r = Live();
	if (r == nullptr) return;
	CA::Walker w = WalkerOf(*r, context.frame);
	CA::UnitDestroyed(w, unit);
}

// The unit is looked at in the next walk. ord_orders.lua on this engine does not do this: a caller that does differs from
// it (a replaced order ends its task sooner).
void FrontChanged(int unit) {
	if (Runtime* r = Live(); r != nullptr) r->state.MarkFrontChanged(unit);
}

void CapGroups(const SimContext& context) {
	Runtime* r = Live();
	if (r == nullptr) return;
	CA::Walker w = WalkerOf(*r, context.frame);
	CA::CapGroups(w);
}

} // namespace KT1::AMove
