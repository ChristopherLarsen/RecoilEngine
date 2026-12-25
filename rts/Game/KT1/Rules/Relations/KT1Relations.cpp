/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Relations (version 2; LUA-FREE S27). Alliances, army control, gifts, pings and markers, a defeated army's handover.
//
// Replaces:   LuaRules/Gadgets/mch_alliance.lua (REQ MCH-004), mch_pings.lua, mch_defeat.lua (REQ MCH-006). Three H07 passes keep
//             their places ("Alliances and sharing" 1100, "Pings and markers" 1110, "Defeat share" 10: RelationsPasses.cpp); the pings
//             and markers go to the panel HudPings through Host/PingInbox.
// Switch:     mod option kt1_relations (default off); needs kt1_matchend and kt1_economy on
// Config:     data tables gamedata/match_times and, not design, mch_recall_roster; read at the passes' Initialize, saved
// Timer:      KT1::Relations
// Lua:        Spring.KT1.Relations (RelationsLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Overflow totals use the final economy settlement, including upkeep and refunds.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <variant>

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/HudScore/Rows.h"
#include "Game/KT1/Core/Relations/RelationsEvents.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/UnitCap/UnitCapWorld.h"
#include "Sim/Misc/TeamStatistics.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/CommandHooks.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/PingInbox.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Core/Economy/EconomyStep.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/KT1/Core/MatchEnd/ComputerArmy.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Game/KT1/Rules/Relations/RelationsRule.h"
#include "Game/KT1/Rules/Relations/RelationsText.h"
#include "Game/KT1/Rules/UnitCap/UnitCapApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace RL = Core::Relations;

namespace {
constexpr const char* NAME = "Relations";
constexpr int VERSION = 2;                                  // DESIGN: v2 runs the gadgets' call-ins itself
constexpr const char* NO_ALLY = "only allies can be given units";
constexpr const char* LOCKED = "teams are locked";
constexpr const char* OLDOWNER = RelationsApi::LOAN_OWNER;            // unit param: the army it is borrowed from, +1; 0 none
constexpr int FALLBACK_ORDER = 4785;                        // DESIGN: the rule's own place

// the interface's banner; display only
void Announce(int32_t from, int32_t to, RL::Deed kind) {
	DisplayEvents::Send(RL::Diplomacy{from, to, static_cast<uint8_t>(kind)});
}

void SetRelation(int32_t a, int32_t b, bool on) {
	const int32_t x = teamHandler.AllyTeam(a), y = teamHandler.AllyTeam(b);
	teamHandler.SetAlly(x, y, on);
	teamHandler.SetAlly(y, x, on);
	CPlayer::UpdateControlledTeams();   // 15-006: revoke or acquire disconnected-ally control immediately
}
bool GaiaArmy(int32_t t) { return t == teamHandler.GaiaTeamID(); }
bool Out(int32_t t) { return teamHandler.Team(t)->isDead; }
bool BuilderKind(const UnitDef& d) { return d.IsBuilderUnit() || d.builder || d.IsFactoryUnit() || !d.buildOptions.empty(); }
bool CommandUnit(const UnitDef& d) {
	const auto it = d.customParams.find("command_unit");
	return it != d.customParams.end() && it->second == "1";
}
// the original's ENGINEER category (our target class "maker")
bool EngineerUnit(const UnitDef& d) {
	const auto it = d.customParams.find("target_classes");
	return it != d.customParams.end() && Core::Orders::EngineerClass(it->second);
}
// the original's INSIGNIFICANTUNIT category, as a def flag (game data customParams.mch_no_gift = "1")
bool NoGift(const UnitDef& d) {
	const auto it = d.customParams.find("mch_no_gift");
	return it != d.customParams.end() && it->second == "1";
}
bool Eligible(const CUnit& u, int32_t giver, const std::string& mode) {
	return !u.isDead && RL::GiftAllowed(mode, BuilderKind(*u.unitDef), CommandUnit(*u.unitDef), u.captureProgress > 0, u.team, giver, u.beingBuilt,
		NoGift(*u.unitDef));
}
// PARITY:15-105 transfer the most valuable units first when space is limited.
void MostValuableFirst(std::vector<int32_t>& ids) {
	std::stable_sort(ids.begin(), ids.end(), [](int32_t a, int32_t b) {
		const CUnit* x = Doors::Unit(a);
		const CUnit* y = Doors::Unit(b);
		return (x != nullptr ? x->unitDef->cost.metal : 0.0f) > (y != nullptr ? y->unitDef->cost.metal : 0.0f);
	});
}
void OfferedFirst(std::vector<int32_t>& ids) {   // EC14c
	std::set<int32_t> inside;
	for (const int32_t id : ids) if (const auto* f = dynamic_cast<const CFactory*>(Doors::Unit(id)); f != nullptr && f->curBuild != nullptr) inside.insert(f->curBuild->id);
	std::vector<std::pair<RL::Offered, int32_t>> order;
	for (const int32_t id : ids) {
		const CUnit* u = Doors::Unit(id);
		order.push_back({u == nullptr ? RL::Offered() : RL::Offered{u->beingBuilt && !inside.contains(id), u->unitDef->cost.metal}, id});
	}
	std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return RL::OfferedBefore(a.first, b.first); });
	for (size_t i = 0; i < ids.size(); ++i) ids[i] = order[i].second;
}
int32_t OldOwner(const CUnit& u) { return static_cast<int32_t>(Doors::ParamOf(u, OLDOWNER, 0.0f)) - 1; }
// an ally's gift is a loan: the first owner is remembered through later transfers, and forgotten when the unit is home
void Lend(CUnit& u, int32_t from, int32_t to) {
	int32_t owner = OldOwner(u);
	if (owner < 0 && Relations::Allied(from, to)) owner = from;
	Doors::Param(u, OLDOWNER, owner < 0 || owner == to ? 0.0f : static_cast<float>(owner + 1));
}
} // namespace

std::string ArmyName(int32_t t) {
	const std::vector<uint8_t>& ais = skirmishAIHandler.GetSkirmishAIsInTeam(t);
	if (!ais.empty()) return skirmishAIHandler.GetSkirmishAI(ais[0])->name;
	const int leader = teamHandler.Team(t)->GetLeader();
	if (leader >= 0 && playerHandler.IsValidPlayer(leader)) return playerHandler.Player(leader)->name;
	return "Army " + std::to_string(t);
}

Relations::Relations()
	: Rule({NAME, VERSION, true, "LuaRules/Gadgets/mch_alliance.lua, mch_pings.lua, mch_defeat.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Relations* Relations::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Relations*>(r) : nullptr;
}

void Relations::Start() {
	CTimeProfiler::RegisterTimer("KT1::Relations");
	PingInbox::Clear();
	notes.clear();
	handed.clear();
	FindWalls();
	// 15-003: armies that stand neutral pick no targets of each other (DESIGN: an order to attack one still stands)
	AllowChain::AddWeaponTarget(NAME, FALLBACK_ORDER, [](unsigned attacker, unsigned target, unsigned, unsigned, float*, Faked) {
		const Relations* r = Find();
		const CUnit* a = r != nullptr ? Doors::Unit(static_cast<int32_t>(attacker)) : nullptr;
		const CUnit* t = a != nullptr ? Doors::Unit(static_cast<int32_t>(target)) : nullptr;
		return t == nullptr || !r->Neutral(a->team, t->team);
	});
	CommandHooks::AddFallback(NAME, FALLBACK_ORDER, [](const CUnit* u, const Command& c, Faked) {
		if (c.GetID() != RL::CMD_GIVE) return Fallback::Pass;
		Relations* r = Find();
		if (r == nullptr || u == nullptr || c.GetNumParams() < 1) return Fallback::Done;
		const int32_t to = static_cast<int32_t>(c.GetParam(0));
		if (c.GetNumParams() > 1 && c.GetParam(1) != static_cast<float>(u->team)) return Fallback::Done;
		if (!r->CanGive(*u, u->team, to, MatchOptionsApi::Text("gift_units", "all"))) return Fallback::Done;
		const auto& list = r->state.arrived;
		if (std::none_of(list.begin(), list.end(), [u](const RL::Arrived& a) { return a.unit == u->id; })) r->state.arrived.push_back({u->id, to});
		return Fallback::Keep;
	});
	for (const char* need : {"MatchEnd", "Economy"}) {
		const Rule* r = Registry::Get().Find(need);
		if (r != nullptr && r->SwitchMode() == Mode::On) continue;
		LOG_L(L_FATAL, "[KT1] kt1_relations needs the rule %s on", need);
		std::abort();
	}
}

void Relations::Save(Core::Registry::Writer& w) const {
	RL::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Relations::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version < MinLoadVersion() || version > SaveVersion()) return false;
	Core::Registry::WalkIn a(r);
	state = {};
	if (version == RL::MIN_SAVE_VERSION) state.WalkV4(a);
	else a(state);
	if (!a.Ok()) return false;
	// PARITY:DS-000205 the original renews every marker after a load; the panel starts empty and takes these without a cue
	for (const auto& [team, id] : state.AllMarkers()) MarkRenew(team, id);
	return true;
}

bool Relations::Allied(int32_t a, int32_t b) {
	if (!teamHandler.IsValidTeam(a) || !teamHandler.IsValidTeam(b)) return false;
	return a == b || (teamHandler.AlliedTeams(a, b) && teamHandler.AlliedTeams(b, a));
}

std::vector<int32_t> Relations::Teams() {
	std::vector<int32_t> out;
	for (int t = 0; t < teamHandler.ActiveTeams(); ++t) if (!GaiaArmy(t)) out.push_back(t);
	return out;
}

// ------------------------------------------------------------------ relations (MCH-004 R1, R2)
void Relations::Publish(int32_t a, int32_t b, bool on) {
	Doors::TeamParam(a, ("mch_offer_" + std::to_string(b)).c_str(), on ? 1.0f : 0.0f, Doors::PUBLIC);
	if (!on) return;
	// The recipient can order several arrivals between HUD scans, even within
	// one simulation step. Team params are saved and private by default.
	const auto& params = teamHandler.Team(b)->modParams;
	const auto it = params.find("mch_offer_sequence");
	const float* last = it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
	const float sequence = last != nullptr ? *last + 1.0f : 1.0f;
	Doors::TeamParam(b, "mch_offer_sequence", sequence);
	Doors::TeamParam(b, ("mch_offer_order_" + std::to_string(a)).c_str(), sequence);
}

// what stands between `a` and an alliance with `b`, for an offer and for its acceptance alike
const char* Relations::MayAlly(int32_t a, int32_t b) const {
	if (a == b || GaiaArmy(a) || GaiaArmy(b) || !teamHandler.IsValidTeam(a) || !teamHandler.IsValidTeam(b)) return "no such army";
	// 15-008: a defeated team may still have units during the grace period. Civilian teams never negotiate.
	const auto active = MatchEndApi::InPlay();
	const auto participating = [&active](int32_t t) { return std::find(active.begin(), active.end(), t) != active.end(); };
	if (Out(a) || Out(b) || !participating(a) || !participating(b)) return "only participating armies can form an alliance";
	if (state.locked) return LOCKED;
	if (state.Refuses(b, a)) {
		LOG("[MCH] %s: %s is ignoring your alliance offers", ArmyName(a).c_str(), ArmyName(b).c_str());
		return "that army refuses offers from you";
	}
	if (MatchEndApi::Computer(b)) return "an AI army accepts no offer";   // DS-000059: a taken-over army too
	if (Allied(a, b)) return "already allied";
	return nullptr;
}

const char* Relations::Offer(int32_t a, int32_t b, bool& done) {
	done = false;
	if (const char* why = MayAlly(a, b)) return why;
	if (state.Offered(a, b)) return "already offered";          // one standing offer per army
	// PARITY:MCH-004-I crossing offers both stay pending: only an acceptance forms the alliance
	done = true;
	state.offers[a].insert(b);
	Publish(a, b, true);
	LOG("[MCH] %s offers an alliance to %s", ArmyName(a).c_str(), ArmyName(b).c_str());
	return "offered";
}

const char* Relations::Accept(int32_t a, int32_t b, bool& done) {
	done = false;
	if (!state.Offered(b, a)) return "no offer";
	if (const char* why = MayAlly(a, b)) return why;
	done = true;
	state.offers[a].erase(b);
	state.offers[b].erase(a);
	Publish(a, b, false);
	Publish(b, a, false);
	SetRelation(a, b, true);
	for (const auto& [team, id] : state.Renewals(a, b)) MarkRenew(team, id);   // PARITY: the new ally sees the markers
	LOG("[MCH] armies %d and %d are allied", a, b);
	LOG("[MCH] %s accepted the alliance with %s", ArmyName(a).c_str(), ArmyName(b).c_str());
	Announce(a, b, RL::Deed::Accepted);
	return "allied";
}

void Relations::Reject(int32_t a, int32_t b) {
	if (!state.Offered(b, a)) return;
	state.offers[b].erase(a);
	Publish(b, a, false);
	LOG("[MCH] %s rejected the alliance offer from %s", ArmyName(a).c_str(), ArmyName(b).c_str());
	Announce(a, b, RL::Deed::Rejected);
}

void Relations::Never(int32_t a, int32_t b) {
	if (!teamHandler.IsValidTeam(b)) return;
	Reject(a, b);
	state.never[a].insert(b);
	LOG("[MCH] %s: %s is ignoring your alliance offers", ArmyName(b).c_str(), ArmyName(a).c_str());
	Announce(a, b, RL::Deed::Ignored);
}

const char* Relations::Break(int32_t a, int32_t b, bool& done) {
	done = false;
	if (state.locked) return LOCKED;
	if (!Allied(a, b)) return "not allied";
	if (teamHandler.AllyTeam(a) == teamHandler.AllyTeam(b)) return "same alliance group";
	std::erase_if(state.focus, [a, b](const auto& f) {
		return (f.first == a && f.second == b) || (f.first == b && f.second == a);
	});
	SetRelation(a, b, false);
	LOG("[MCH] armies %d and %d are no longer allied", a, b);
	LOG("[MCH] %s broke the alliance with %s", ArmyName(a).c_str(), ArmyName(b).c_str());
	Announce(a, b, RL::Deed::Broken);
	done = true;
	return nullptr;
}

void Relations::Begin() {
	state.start.clear();
	const std::vector<int32_t> teams = Teams();
	for (const int32_t a : teams)
		for (const int32_t b : teams)
			if (a != b && teamHandler.AllyTeam(a) != teamHandler.AllyTeam(b)) state.start.push_back({a, b, teamHandler.AlliedTeams(a, b)});
}

void Relations::Enforce() {   // teams locked: the engine's own alliance changes are put back at once (R2)
	if (!state.enforce) return;
	for (const RL::Start& p : state.start)
		if (teamHandler.AlliedTeams(p.a, p.b) != p.allied) teamHandler.SetAlly(teamHandler.AllyTeam(p.a), teamHandler.AllyTeam(p.b), p.allied);
}

// ------------------------------------------------------------------ army control (R3), overflow (R4)
const char* Relations::MayOrder(int32_t issuer, int32_t owner) const {
	if (issuer == owner) return nullptr;
	return Allied(issuer, owner) ? state.MayOrder(issuer, owner) : "not allied";
}

const char* Relations::Focus(int32_t issuer, int32_t owner) {
	if (owner < 0) {
		state.focus.erase(issuer);
		CPlayer::UpdateControlledTeams();
		return nullptr;
	}
	if (state.control != "focus" && state.control != "union_on_disconnect") return "not available";
	if (!Allied(issuer, owner)) return "not allied";
	if (Out(issuer) || Out(owner)) return "defeated";
	state.focus[issuer] = owner;
	CPlayer::UpdateControlledTeams();   // R3: the focused army is selectable and takes orders
	return nullptr;
}

const char* Relations::SetOverflow(int32_t team, bool on) {
	if (state.locked) return LOCKED;                            // runtime only while teams are unlocked
	state.overflow[team] = on;
	Doors::TeamParam(team, "mch_overflow", on ? 1.0f : 0.0f);
	return nullptr;
}

bool RelationsApi::MayShare(int from, int to) {
	if (from == to || GaiaArmy(from) || GaiaArmy(to) || !teamHandler.IsValidTeam(from) || !teamHandler.IsValidTeam(to)) return false;
	const Relations* relations = Relations::Find();
	return RL::MayShare(teamHandler.AlliedTeams(from, to), teamHandler.AlliedTeams(to, from),
		relations != nullptr && relations->Neutral(from, to), Out(from), Out(to));
}

bool RelationsApi::PacketGift(bool observer, int from, int to, float metal, float energy, const std::vector<int32_t>& units) {
	const std::string mode = MatchOptionsApi::Text("gift_units", "all");
	const bool may = MayShare(from, to);
	const auto pass = RL::PacketGiftAllowed(observer, may, mode);
	if (!pass.resources) {
		LOG("[MCH] a gift of army %d to army %d refused: %s", from, to, observer ? "from an observer" : "not two allied armies in play");
		return true;
	}
	Relations* relations = Relations::Find();
	if (relations == nullptr) return false;
	const CTeam& giver = *teamHandler.Team(from);
	const auto part = [](float amount, float stored) { return amount > 0 && stored > 0 ? std::min(1.0f, amount / stored) : 0.0f; };
	const float shareM = part(metal, giver.res.metal), shareE = part(energy, giver.res.energy);
	if (shareM > 0) relations->GiveResource(from, to, 0, shareM);
	if (shareE > 0) relations->GiveResource(from, to, 1, shareE);
	if (pass.units && !units.empty()) {
		std::vector<int32_t> done, refused;
		relations->GiveUnits(from, to, units, mode, done, refused);
	}
	return true;
}

bool RelationsApi::HandsOverArmies() { return Relations::Find() == nullptr; }

void RelationsApi::BookOverflow(const Core::Economy::EconomyStep& step) {
	Relations* relations = Relations::Find();
	if (relations == nullptr) return;
	for (int32_t t = 0; t < step.Teams(); ++t) {
		if (GaiaArmy(t)) continue;
		RL::Books& b = relations->state.books[t];
		const Core::Economy::Army& army = step.ArmyOf(t);
		const Core::Economy::Amounts wasted = army.Excess();
		const CTeam& team = *teamHandler.Team(t);
		RL::Book(b, 0, team.res.metal, wasted.m, army.given.m);
		RL::Book(b, 1, team.res.energy, wasted.e, army.given.e);
	}
}

// ------------------------------------------------------------------ gifts (R5, R6)
// Freeze the audience at the time of the transfer. A third party in a
// non-transitive alliance must not learn the new owner's unit position.
static void NotifyGift(int32_t from, int32_t to, std::string text, const CUnit* unit = nullptr) {
	PingInbox::Gift gift{from, to, std::move(text), {}};
	for (int32_t team = 0; team < teamHandler.ActiveTeams(); ++team)
		if (Relations::Allied(team, from) && Relations::Allied(team, to)) gift.audience.push_back(team);
	if (unit) {
		gift.linked = true;
		gift.x = unit->pos.x;
		gift.z = unit->pos.z;
	}
	PingInbox::PutGift(std::move(gift));
}

float Relations::GiveResource(int32_t giver, int32_t receiver, size_t resource, float share) {
	if (!RelationsApi::MayShare(giver, receiver)) return 0;
	CTeam& g = *teamHandler.Team(giver);
	CTeam& r = *teamHandler.Team(receiver);
	const bool metal = resource == 0;
	float& from = metal ? g.res.metal : g.res.energy;
	float& to = metal ? r.res.metal : r.res.energy;
	const float max = metal ? r.resStorage.metal : r.resStorage.energy;
	const auto gift = RL::Gift(from, share == -1 ? state.values.giftShare : share, to, max);
	if (gift.spent <= 0) return 0;
	from = std::max(0.0f, from - gift.spent);   // KT1 lint: allow direct-write the rule has no check mode
	state.books[giver].stored[resource].reset();
	if (gift.received > 0) {
		to = std::min(max, to + gift.received);   // KT1 lint: allow direct-write the rule has no check mode
		state.books[receiver].stored[resource].reset();
		NotifyGift(giver, receiver, ArmyName(giver) + " sent " + std::to_string(static_cast<int>(std::floor(gift.received))) +
			(metal ? " Material to " : " Power to ") + ArmyName(receiver));
	}
	return gift.received;
}

const char* Relations::GiveUnits(int32_t giver, int32_t receiver, const std::vector<int32_t>& units, const std::string& mode, std::vector<int32_t>& done, std::vector<int32_t>& refused) {
	const char* why = giver == receiver || !Allied(giver, receiver) ? NO_ALLY : nullptr;
	if (why == nullptr && (Out(giver) || Out(receiver))) why = "a defeated army cannot give or receive units";   // ORD-012 R8
	if (why != nullptr) {
		refused = units;
		return why;
	}
	auto ids = units;
	MostValuableFirst(ids);
	for (const int32_t id : ids) {
		CUnit* u = Doors::Unit(id);
		std::vector<int32_t> cargo;
		bool ok = u != nullptr && CanGive(*u, giver, receiver, mode, &cargo);
		if (ok) {
			Doors::Give(*u, receiver);
			u = Doors::Unit(id);
			if (u == nullptr || u->team != receiver) cargo.clear();
			else Lend(*u, giver, receiver);
			for (const int32_t c : cargo) {
				CUnit* x = Doors::Unit(c);
				if (x == nullptr || (x->team != giver && x->team != receiver)) continue;
				if (x->team != receiver) Doors::Give(*x, receiver);
				if (CUnit* moved = Doors::Unit(c); moved != nullptr && moved->team == receiver) Lend(*moved, giver, receiver);
			}
			u = Doors::Unit(id);
			ok = u != nullptr && u->team == receiver;
		}
		(ok ? done : refused).push_back(id);
	}
	if (!done.empty()) {
		const std::string no = refused.empty() ? "" : " (" + std::to_string(refused.size()) + " refused)";
		NotifyGift(giver, receiver, ArmyName(giver) + " gave " + std::to_string(done.size()) +
			(done.size() == 1 ? " unit to " : " units to ") + ArmyName(receiver) + no, Doors::Unit(done.front()));
	}
	return nullptr;
}

bool Relations::CanGive(const CUnit& u, int32_t giver, int32_t receiver, const std::string& mode, std::vector<int32_t>* cargo) const {
	if (!RelationsApi::MayShare(giver, receiver)) return false;
	if (!Eligible(u, giver, mode) || u.GetTransporter() != nullptr) return false;
	std::vector<int32_t> defs = {u.unitDef->id};
	// PARITY:02-109 a frame cannot be gifted separately. A factory takes its active item
	// with it, so reserve both cap costs before moving either unit.
	if (const auto* factory = dynamic_cast<const CFactory*>(&u); factory && factory->curBuild) {
		const CUnit* item = factory->curBuild;
		if (!item->isDead && item->team == giver) {
			defs.push_back(item->unitDef->id);
			if (cargo) cargo->push_back(item->id);
		}
	}
	for (const CUnit::TransportedUnit& c : u.transportedUnits) {
		if (c.unit == nullptr || !Eligible(*c.unit, giver, mode)) return false;
		if (cargo != nullptr) cargo->push_back(c.unit->id);
		defs.push_back(c.unit->unitDef->id);
	}
	// MCH-004: stored aircraft travel with the carrier and consume the recipient's cap too.
	if (const Carry* carry = Carry::Find()) {
		if (carry->state.carrierOf.count(u.id)) return false;
		const auto stored = carry->state.stored.find(u.id);
		if (stored != carry->state.stored.end()) {
			for (const int32_t a : stored->second) {
				const CUnit* aircraft = Doors::Living(a);
				const auto owner = carry->state.carrierOf.find(a);
				if (aircraft == nullptr || owner == carry->state.carrierOf.end() || owner->second != u.id) continue;
				if (!Eligible(*aircraft, giver, mode)) return false;
				if (cargo != nullptr) cargo->push_back(a);
				defs.push_back(aircraft->unitDef->id);
			}
		}
	}
	if (UnitCapApi::FitsTransfer(giver, receiver, defs)) return true;
	if (cargo != nullptr) UnitCapApi::TransferRefused(receiver);   // only the giving itself asks for the cargo, not an order's check
	return false;
}

void Relations::QueueGive(int32_t giver, int32_t receiver, const std::vector<int32_t>& units) {
	for (const int32_t id : units) {
		CUnit* u = Doors::Unit(id);
		if (u != nullptr && !u->unitDef->IsFactoryUnit() && CanGive(*u, giver, receiver, MatchOptionsApi::Text("gift_units", "all")))
			Doors::Order(*u, RL::CMD_GIVE, {static_cast<float>(receiver), static_cast<float>(giver)}, SHIFT_KEY);
	}
}

// PARITY:15-102 group arrivals by giver and recipient before spending cap space.
// GiveUnits applies the same highest-value-first order as an immediate gift.
void Relations::Arrivals(int32_t /*frame*/, const std::string& giftMode) {
	std::vector<RL::Arrived> list;
	list.swap(state.arrived);
	std::map<std::pair<int32_t, int32_t>, std::vector<int32_t>> batches;
	for (const RL::Arrived& a : list) {
		const CUnit* u = Doors::Unit(a.unit);
		if (u == nullptr) continue;
		// Fallback kept the order until this pass. Stop, replacement and owner
		// changes between the two must not give away a unit on a stale request.
		const auto& orders = Doors::Queue(*u);
		if (orders.empty() || orders.front().GetNumParams() < 1) continue;
		const Command& front = orders.front();
		const int32_t giver = front.GetNumParams() > 1 ? static_cast<int32_t>(front.GetParam(1)) : u->team;
		if (!RL::CurrentGift(a, front.GetID(), static_cast<int32_t>(front.GetParam(0)), giver, u->team)) continue;
		batches[{giver, a.to}].push_back(a.unit);
	}
	for (const auto& [pair, units] : batches) {
		const auto [giver, receiver] = pair;
		std::vector<int32_t> done, refused;
		GiveUnits(giver, receiver, units, giftMode, done, refused);
		if (done.empty()) continue;
		// A handover alert is addressed to its recipient and independent of the manual ping cooldown.
		if (const CUnit* first = Doors::Living(done.front()))
			Tell({"ping", {static_cast<float>(giver), first->pos.x, first->pos.z, static_cast<float>(receiver)}, "alert"});
	}
}

namespace {

int32_t KillerOf(int32_t team) {
	std::vector<RL::KillerRow> rows;
	for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t)
		rows.push_back({t, teamHandler.AlliedTeams(team, t), UnitCapWorld::ScoreValue(t, "mch_command_death"),
			static_cast<int32_t>(UnitCapWorld::ScoreValue(t, "mch_command_killer")), static_cast<int32_t>(UnitCapWorld::ScoreValue(t, "mch_last_killer"))});
	return RL::KillerChoice(MatchOptionsApi::Text("victory_mode", "command"), team, rows);
}

RL::Recipient Rank(int32_t t, const Core::HudScore::ScoreValues& score) {
	const CTeam* team = teamHandler.Team(t);
	const auto& keys = team->GetAllValues();
	const auto rating = keys.find("rating");
	std::optional<float> rank;
	if (rating != keys.end()) rank = Core::MatchEnd::RankRating(MatchFacts::ToNumber(rating->second), MatchEndApi::Computer(t));   // DS-000059
	const auto& stats = team->GetCurrentStats();
	const auto value = [t](const char* key) { return UnitCapWorld::ScoreValue(t, key); };
	const auto current = Core::HudScore::Score(Core::HudScore::Stats{stats.metalUsed, stats.energyUsed, 0, 0},
		{value("mch_score_md"), value("mch_score_ml"), value("mch_score_ed"), value("mch_score_el"), value("mch_score_kills")}, score);
	return {t, rank, current.value_or(0)};
}

} // namespace

// ------------------------------------------------------------------ a defeated army's units (MCH-006)
void Relations::TakeBack(int32_t team) {
	for (const int32_t t : Teams()) {
		if (t == team) continue;
		for (const int32_t id : Doors::TeamUnits(t)) {
			CUnit* u = Doors::Unit(id);
			if (u == nullptr || u->team != t || OldOwner(*u) != team) continue;
			Doors::Param(*u, OLDOWNER, 0.0f);
			Doors::Give(*u, team);
		}
	}
}

// A full share makes outstanding loans permanent. Partial share only keeps
// buildings and engineers. Borrowed units return before the remaining handover.
void Relations::Removing(int32_t team, const std::string& mode) {
	for (const int32_t t : Teams()) {
		if (t == team) continue;
		for (const int32_t id : Doors::TeamUnits(t)) {
			CUnit* u = Doors::Unit(id);
			if (u == nullptr || u->isDead || u->team != t || OldOwner(*u) != team) continue;
			Doors::Param(*u, OLDOWNER, 0.0f);
			if (!RL::KeepLoan(mode, RL::PartialKind(u->unitDef->IsImmobileUnit(), EngineerUnit(*u->unitDef), CommandUnit(*u->unitDef)))) Doors::KillAsHit(*u);   // PARITY: lua/SimUtils.lua:842-859
		}
	}
	if (mode == "share") return;
	const std::vector<int32_t> in = MatchEndApi::InPlay();
	UnitCapApi::Bypass(true);
	for (const int32_t id : Doors::TeamUnits(team)) {
		CUnit* u = Doors::Unit(id);
		if (u == nullptr || u->team != team || std::binary_search(walls.begin(), walls.end(), u->unitDef->id)) continue;
		const int32_t owner = OldOwner(*u);
		if (owner < 0 || std::find(in.begin(), in.end(), owner) == in.end()) continue;
		Doors::Param(*u, OLDOWNER, 0.0f);
		Doors::Give(*u, owner);                                 // a borrowed unit goes back
	}
	UnitCapApi::Bypass(false);
}

// 15-008: close outstanding dialogs at defeat, before the last unit disappears.
void Relations::ClearOffers(int32_t team) {
	for (auto& [sender, recipients] : state.offers) {
		if (sender == team) {
			for (int32_t target : recipients) Publish(sender, target, false);
			recipients.clear();
		} else if (recipients.erase(team)) {
			Publish(sender, team, false);
		}
	}
}

void Relations::Defeated(int32_t team, int32_t f, const std::string& how) {
	ClearOffers(team);
	state.DropFocus(team);
	CPlayer::UpdateControlledTeams();
	for (const int32_t id : state.ClearMarkers(team)) Marked("del", team, id, 0, 0, "");   // PARITY: its markers go at the defeat
	if (how == "keep") {                                        // R5: its walls are destroyed at the defeat, without waiting
		for (const int32_t id : Doors::TeamUnits(team)) {
			CUnit* u = Doors::Unit(id);
			if (u != nullptr && std::binary_search(walls.begin(), walls.end(), u->unitDef->id)) Doors::Kill(*u, false, false);
		}
		return;
	}
	if (!state.queued.insert(team).second) return;              // one handover per army, however often its defeat is reported
	if (how == "until_death")                                   // PARITY: share until death kills the walls at once, the rest after the grace
		for (const int32_t id : Doors::TeamUnits(team)) {
			CUnit* u = Doors::Unit(id);
			if (u != nullptr && std::binary_search(walls.begin(), walls.end(), u->unitDef->id)) Doors::Kill(*u, false, false);
		}
	state.pending.push_back({static_cast<float>(f) + state.values.shareDelay, team, how != "neutral" && how != "until_death" && how != "civilian", false,
		how == "until_death" ? how : std::string()});
}

namespace {
constexpr char DEPART_AT[] = "mch_dc_depart_at";
bool DepartCommand(RL::State& state, CUnit& u, int32_t frame, bool recall) {
	const int32_t hit = static_cast<int32_t>(Doors::ParamOf(u, RelationsApi::LAST_DAMAGE, static_cast<float>(u.lastAttackFrame)));
	const bool safe = recall && RL::SafeToRecall(frame, hit, GAME_SPEED);
	const int32_t at = frame + static_cast<int32_t>(RL::ABANDON_EXPLODE_S * GAME_SPEED);
	Doors::Param(u, DEPART_AT, static_cast<float>(at));
	state.departures.push_back({u.id, at, safe});
	return safe;
}
}

void Relations::CompleteShare(int32_t team, int32_t f, const std::string& how, bool keepCommand) {
	if (how == "keep" || how == "until_death") { Defeated(team, f, how); return; }
	if (!state.queued.insert(team).second) return;
	state.pending.push_back({static_cast<float>(f) + RL::ABANDON_SHARE_S * static_cast<float>(GAME_SPEED), team,
		how != "neutral" && how != "civilian", keepCommand, how});
}

void Relations::Abandon(int32_t team, int32_t f, const std::string& mode, const std::string& command) {
	if (state.queued.contains(team) || state.shared.contains(team)) return;
	ClearOffers(team);
	const RL::CommandFate fate = RL::AbandonedCommand(command);
	const bool assassination = MatchOptionsApi::Text("victory_mode", "command") == "command";
	if (fate == RL::CommandFate::Delayed || fate == RL::CommandFate::Share) {
		RL::SharedArmy shared{f, fate == RL::CommandFate::Delayed ? RL::RecallAt(f, GAME_SPEED) : -1,
			assassination ? mode : "share", {}};
		// The ally can use the army now. Its loan is settled only after the
		// last shared commander dies or the temporary share expires.
		Handover({static_cast<float>(f), team, true, false, "share"}, false, "share", &shared);
		if (!shared.commanders.empty()) state.shared.emplace(team, std::move(shared));
		else CompleteShare(team, f, shared.mode, true);
		return;
	}
	bool safe = false;
	if (fate != RL::CommandFate::Keep) {
		for (const int32_t id : Doors::TeamUnits(team)) {
			CUnit* u = Doors::Living(id);
			if (u == nullptr || !CommandUnit(*u->unitDef)) continue;
			safe |= DepartCommand(state, *u, f, fate == RL::CommandFate::Recall);
		}
	}
	const bool regular = assassination && !safe && fate != RL::CommandFate::Keep;
	CompleteShare(team, f, regular ? MatchOptionsApi::Text("share_on_defeat", "share") : mode, true);
}

void Relations::CheckCommanders(int32_t f) {
	if (MatchEndApi::Ending()) return;
	for (auto it = state.shared.begin(); it != state.shared.end();) {
		const int32_t owner = it->first;
		auto& share = it->second;
		std::erase_if(share.commanders, [owner](int32_t id) {
			const CUnit* u = Doors::Living(id);
			return !u || Doors::ParamOf(*u, RelationsApi::SHARED_COMMAND, 0) != static_cast<float>(owner + 1);
		});
		if (!share.commanders.empty() && !share.Due(f)) { ++it; continue; }
		for (const int32_t id : share.commanders)
			if (CUnit* u = Doors::Living(id)) DepartCommand(state, *u, f, true);
		const bool regular = share.commanders.empty() && share.EarlyLoss(f, GAME_SPEED)
			&& MatchOptionsApi::Text("victory_mode", "command") == "command";
		const std::string how = regular ? MatchOptionsApi::Text("share_on_defeat", "share") : share.mode;
		it = state.shared.erase(it);
		CompleteShare(owner, f, how == "keep" ? "until_death" : how, true);
	}
	for (size_t i = state.departures.size(); i-- > 0;) {
		const auto event = state.departures[i];
		if (event.at > f) continue;
		state.departures.erase(state.departures.begin() + static_cast<std::ptrdiff_t>(i));
		CUnit* u = Doors::Living(event.unit);
		if (!u || Doors::ParamOf(*u, DEPART_AT, 0) != static_cast<float>(event.at)) continue;
		Doors::Kill(*u, false, event.recall);
	}
}

void Relations::Handover(const RL::Pending& p, bool keepCommand, const std::string& mode, RL::SharedArmy* temporary) {
	const std::string how = mode.empty() ? MatchOptionsApi::Text("share_on_defeat", "share") : mode;   // 15-054, 15-083
	int32_t to = -1;                                            // DESIGN: no army
	std::vector<RL::Recipient> ranked;
	const bool lendBack = how != "share" && how != "partial" && how != "until_death";
	const auto attempted = state.attempted.find(p.team);
	const bool continuing = attempted != state.attempted.end();
	if (p.share) {
		const int32_t killer = how == "killer" ? KillerOf(p.team) : -1;
		const auto hud = MatchFacts::Table("gamedata/hud_values");
		const auto* root = MatchFacts::At(hud ? &*hud : nullptr, "score");
		const auto field = [root](const char* key) { return MatchFacts::Number(root, key, 0); };
		const Core::HudScore::ScoreValues values{field("part_weight"), field("energy_coefficient"), field("kill_mass_offset"), field("kill_energy_offset"), field("kill_bonus")};
		for (const int32_t t : MatchEndApi::InPlay()) {
			if (t == p.team || GaiaArmy(t) || !RL::EligibleRecipient(how, Allied(p.team, t), state.Neutral(p.team, t), t == killer)) continue;
			if (continuing && attempted->second.contains(t)) continue;
			ranked.push_back(Rank(t, values));
		}
		std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.BetterThan(b); });
		if (!ranked.empty()) to = ranked.front().team;
	} else if (how == "until_death") {
		to = -2;                                                // PARITY: nobody takes them, they are destroyed
	} else if (how == "civilian") {
		if (MatchOptionsApi::Get("civilians") == Core::MatchOptions::Value::Bool(false)) return;
		for (const int32_t t : Teams()) {
			if (teamHandler.Team(t)->isDead || UnitCapWorld::ScoreValue(t, "mch_civilian") == 0) continue;
			if (continuing && attempted->second.contains(t)) continue;
			ranked.push_back({t, std::nullopt, 0});
		}
		if (!ranked.empty()) to = ranked.front().team;
	} else {
		to = teamHandler.GaiaTeamID();
	}
	if (to == -1 || MatchEndApi::Ending()) return;                // CMD-013 R2: the match is already ending
	if (!temporary && !continuing && !lendBack) Removing(p.team, how);
	bool retry = false;
	std::map<int32_t, int32_t> received;
	UnitCapApi::Bypass(true);
	if (!continuing && lendBack) TakeBack(p.team);                             // what it lent comes back first, and goes with the rest
	std::vector<int32_t> ids = Doors::TeamUnits(p.team);
	if (p.share) OfferedFirst(ids);
	int32_t over = 0;
	for (const int32_t id : ids) {
		CUnit* u = Doors::Unit(id);
		if (u == nullptr || u->isDead || u->team != p.team) continue;        // moved once only, units under construction included
		if (keepCommand && CommandUnit(*u->unitDef)) continue;  // MCH-002 v6 R7: destroyed after the grace
		if (NoGift(*u->unitDef)) continue;                      // PARITY:FAF lua/SimUtils.lua:259-260: never handed over; it stays with the beaten army
		const bool wall = std::binary_search(walls.begin(), walls.end(), u->unitDef->id);
		const bool cmd = CommandUnit(*u->unitDef);
		const RL::HandoverFate fate = temporary ? RL::HandoverFate::Give : RL::FateOf(how, wall, u->unitDef->IsImmobileUnit(), EngineerUnit(*u->unitDef), cmd);
		if (fate == RL::HandoverFate::Stay) continue;           // PARITY:MR6b its walls are left as they stand
		if (fate == RL::HandoverFate::Kill) {
			Doors::KillAsHit(*u);                               // PARITY: lua/SimUtils.lua KillUnits: killed, with blast, sound and wreck
			continue;
		}
		const int32_t recipient = ranked.empty() ? to : RL::RecipientWithRoom(ranked, [&](int32_t candidate) {
			const bool fits = UnitCapApi::FitsTransfer(p.team, candidate, {u->unitDef->id});
			if (!fits) UnitCapApi::TransferRefused(candidate);
			return fits;
		});
		// Ordinary defeat shares offer leftovers to the next recipient
		// one second later. Temporary commanders must change hands now.
		if (!temporary && ranked.size() > 1 && recipient != to) {
			retry = true;
			continue;
		}
		if (recipient < 0 && wall) continue;   // PARITY:MR6b lua/SimUtils.lua KillRemaining: all but the walls
		if (recipient < 0) {   // destroy only the surplus that no eligible army can accept
			if (u->beingBuilt) Wrecks::Refund(Doors::Now(), id);
			Doors::KillAsHit(*u);   // PARITY: lua/SimUtils.lua KillRemaining
			over++;
			continue;
		}
		if (!Doors::Give(*u, recipient)) continue;
		if (temporary) {
			Lend(*u, p.team, recipient);
			if (cmd && Doors::ParamOf(*u, RelationsApi::SHARED_COMMAND, 0) == 0) {
				temporary->commanders.push_back(id);
				Doors::Param(*u, RelationsApi::SHARED_COMMAND, static_cast<float>(p.team + 1));
				if (temporary->until >= 0) Doors::Param(*u, RelationsApi::RECALL_AT, static_cast<float>(temporary->until), Doors::ALLIED);
			}
		} else {
			Doors::Param(*u, OLDOWNER, 0.0f);
		}
		++received[recipient];
	}
	UnitCapApi::Bypass(false);
	if (retry) {
		state.attempted[p.team].insert(to);
		state.queued.insert(p.team);
		RL::Pending next = p;
		next.at = static_cast<float>(gs->GetLuaSimFrame() + GAME_SPEED);
		state.pending.push_back(next);
	}
	if (over > 0) LOG("[MCH] %d units over all recipients' caps destroyed", over);
	if (received.empty()) received[to] = 0;
	for (const auto& [recipient, n] : received) {
		handed.push_back({"handover", {static_cast<float>(p.team), static_cast<float>(recipient), static_cast<float>(gs->GetLuaSimFrame()), static_cast<float>(n)}, ""});
		LOG("[MCH] army %d's %d units handed over (%s) to army %d, frame %d", p.team, n, how.c_str(), recipient, gs->GetLuaSimFrame());
		if (n == 0) continue;
		RL::ArmyHanded note{p.team, recipient, static_cast<uint8_t>(RL::HandoverOf(how, temporary != nullptr, temporary != nullptr ? temporary->until : -1))};
		if (temporary != nullptr) note.After(temporary->mode);
		DisplayEvents::Send(note);
	}
}

void Relations::Handovers(int32_t f) {
	CheckCommanders(f);
	for (size_t i = state.explode.size(); i-- > 0;) {          // recheck 01-019: an abandoned army's commanders explode
		if (static_cast<float>(f) < state.explode[i].at) continue;
		const int32_t team = state.explode[i].team;
		const bool recall = state.explode[i].mode == "recall";
		state.explode.erase(state.explode.begin() + static_cast<std::ptrdiff_t>(i));
		if (MatchEndApi::Ending()) continue;
		for (const int32_t id : Doors::TeamUnits(team)) {
			CUnit* u = Doors::Unit(id);
			if (u != nullptr && u->team == team && CommandUnit(*u->unitDef)) Doors::Kill(*u, false, recall);   // Recall departs without a blast or wreck
		}
	}
	for (size_t i = state.pending.size(); i-- > 0;) {
		if (i >= state.pending.size() || static_cast<float>(f) < state.pending[i].at) continue;
		const RL::Pending p = state.pending[i];
		state.queued.erase(p.team);
		state.pending.erase(state.pending.begin() + static_cast<std::ptrdiff_t>(i));
		Handover(p, p.keepCommand, p.mode);
		if (!state.queued.contains(p.team)) state.attempted.erase(p.team);
	}
}

// ORDER: 4785, after MatchEnd (4770), which it asks
KT1_REGISTER_SYSTEM(Relations, 4785, Relations)

} // namespace KT1
