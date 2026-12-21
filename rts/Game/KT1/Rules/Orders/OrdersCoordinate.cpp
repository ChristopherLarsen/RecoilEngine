/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: coordinated attacks (port 17-074; Core/Orders/CoordinatedAttack.h). The HUD (KT1InputQueue.cpp) sends
//   coordattack:<unit>:<tag>:<unit>,<unit>,...
// the hovered attack (one unit's queue entry) and the units whose attack, given by the first click, is linked with it.
// The attack orders ask AttackWaits (CMobileCAI, CAirCAI, CCommandAI ExecuteAttack).

#include "OrdersApi.h"
#include "OrdersInternal.h"

#include "Game/KT1/Core/Orders/CoordinatedAttack.h"
#include "Game/KT1/Core/Orders/OrdersSave.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string_view>

namespace KT1::Orders {
namespace {

namespace CO = Core::Orders;

CO::CoordinatedAttacks book;

const ::Command* Queued(const CUnit& u, uint32_t tag) {
	for (const ::Command& c : u.commandAI->commandQue) if (c.GetTag() == tag) return &c;
	return nullptr;
}
bool SameTarget(const ::Command& a, const ::Command& b) {
	if (a.GetNumParams() != b.GetNumParams()) return false;
	for (unsigned i = 0; i < a.GetNumParams(); ++i) if (a.GetParam(i) != b.GetParam(i)) return false;
	return true;
}
// the unit is on this order now
bool Reached(const CUnit& u, uint32_t tag) {
	const CCommandQueue& q = u.commandAI->commandQue;
	return !q.empty() && q.front().GetTag() == tag && u.commandAI->inCommand == CMD_ATTACK;
}
// the number at the front of `text`, taken off it with the separator after it
template<typename T> std::optional<T> Take(std::string_view& text, char separator) {
	T value{};
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc{}) return std::nullopt;
	text.remove_prefix(static_cast<size_t>(end - text.data()));
	if (text.empty()) return value;
	if (text.front() != separator) return std::nullopt;
	text.remove_prefix(1);
	return value;
}

} // namespace

bool AttackWaits(int unit, uint32_t tag) {
	if (book.Empty()) return false;
	// an order on a unit that is gone is over: it waits for nothing and nothing waits for it
	const auto stands = [](const CO::LinkedOrder& o) {
		const CUnit* u = Doors::Living(o.unit);
		const ::Command* c = u != nullptr ? Queued(*u, o.tag) : nullptr;
		return c != nullptr && (c->GetNumParams() != 1 || Doors::Living(static_cast<int>(c->GetParam(0))) != nullptr);
	};
	return stands({unit, tag}) && book.Wait({unit, tag}, stands);
}

namespace Internal {

bool CoordinateMessage(std::string_view msg, int player, bool act) {
	constexpr std::string_view HEAD = "coordattack:";
	if (!msg.starts_with(HEAD)) return false;
	const CPlayer* p = playerHandler.IsValidPlayer(player) ? playerHandler.Player(player) : nullptr;
	if (!act || p == nullptr || !p->active) return true;
	const auto controlled = [&](int id) {
		const CUnit* u = Doors::Living(id);
		return u != nullptr && p->CanControlTeam(u->team) ? u : nullptr;
	};
	std::string_view rest = msg.substr(HEAD.size());
	const auto unit = Take<int>(rest, ':');
	const auto tag = unit ? Take<uint32_t>(rest, ':') : std::nullopt;
	const CUnit* leader = tag ? controlled(*unit) : nullptr;
	const ::Command* hovered = leader != nullptr ? Queued(*leader, *tag) : nullptr;
	if (hovered == nullptr || hovered->GetID() != CMD_ATTACK) return true;

	CO::LinkedCommand joining;
	std::vector<int> joiners;
	while (!rest.empty()) {
		const auto id = Take<int>(rest, ',');
		if (!id) return true;        // malformed: nothing done
		const CUnit* u = controlled(*id);
		if (u == nullptr || u == leader || std::find(joiners.begin(), joiners.end(), *id) != joiners.end()) continue;
		// the attack the first click gave: the last one queued, on the same unit when the hovered one is on a unit
		const CCommandQueue& q = u->commandAI->commandQue;
		const auto last = std::find_if(q.rbegin(), q.rend(), [](const ::Command& c) { return c.GetID() == CMD_ATTACK; });
		if (last == q.rend() || (hovered->GetNumParams() == 1 && !SameTarget(*last, *hovered))) continue;
		joiners.push_back(*id);
		joining.orders.push_back({*id, last->GetTag()});
		joining.started |= Reached(*u, last->GetTag());
	}
	if (joining.orders.empty()) return true;

	// the hovered command: every unit of its team that holds the same attack and is not joining (ascending ids)
	CO::LinkedCommand command{Reached(*leader, *tag), {{*unit, *tag}}};
	std::vector<int> others;
	for (const CUnit* u : unitHandler.GetActiveUnits()) if (u != leader && u->team == leader->team) others.push_back(u->id);
	std::sort(others.begin(), others.end());
	for (const int id : others) {
		if (std::find(joiners.begin(), joiners.end(), id) != joiners.end()) continue;
		const CUnit* u = Doors::Living(id);
		if (u == nullptr) continue;
		for (const ::Command& c : u->commandAI->commandQue) {
			if (c.GetID() != CMD_ATTACK || !SameTarget(c, *hovered)) continue;
			command.orders.push_back({id, c.GetTag()});
			command.started |= Reached(*u, c.GetTag());
			break;
		}
	}
	book.Link({*unit, *tag}, std::move(command), std::move(joining));
	return true;
}

void ResetCoordinated() { book.Clear(); }
void ForgetCoordinated(int unit) { book.Forget(unit); }
void SaveCoordinated(CO::RuleSave& out) { out.coordinated = book.Groups(); }
void LoadCoordinated(const CO::RuleSave& in) { book.Restore(in.coordinated); }

} // namespace Internal
} // namespace KT1::Orders
