/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: alliances, army control, the overflow books, gifts, pings and markers, a defeated army's handover (mch_alliance.lua,
// mch_pings.lua, mch_defeat.lua): what the rule keeps and the pure decisions on it. No engine include.

#ifndef KT1_CORE_RELATIONS_H
#define KT1_CORE_RELATIONS_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::Relations {

constexpr int32_t CMD_GIVE = 39408;    // DESIGN: queued give order, receiver and original giver (legacy orders only have receiver)
constexpr uint32_t SAVE_VERSION = 5;   // v5: shared commanders, departures and deferred handovers
constexpr uint32_t MIN_SAVE_VERSION = 4;   // v4: abandoned army handover mode and commander fate
constexpr float ABANDON_EXPLODE_S = 3;    // PARITY: AbandonedArmyGracePeriod, before an abandoned army's commanders explode
constexpr float ABANDON_SHARE_S = 10;     // PARITY: EndGameGracePeriod, before an abandoned army's other units are handed over

// recheck 01-019: what becomes of an abandoned army's commanders (option disconnect_command)
enum class CommandFate { Keep, Explode, Share, Recall, Delayed };
inline CommandFate AbandonedCommand(const std::string& option) {
	if (option == "delayed") return CommandFate::Delayed;
	if (option == "recall") return CommandFate::Recall;
	if (option == "destroy") return CommandFate::Explode;   // PARITY: the original's default, Explode
	if (option == "share") return CommandFate::Share;       // PARITY: Permanent shares them with the rest
	return CommandFate::Keep;                                // DESIGN: kept, destroyed after the grace (MCH-002 v6 R7)
}

// PARITY:FAF lua/SimUtils.lua partialShareCategory: structures and engineers, not every mobile unit with a build rate
// (a carrier, a repair ship or a factory giant is neither)
constexpr bool PartialKind(bool structure, bool engineer, bool command) { return structure || engineer || command; }
inline bool KeepLoan(const std::string& mode, bool partialKind) {
	return mode == "share" || (mode == "partial" && partialKind);
}
// a beaten army's own unit goes over under partial share: that kind, but never a commander
constexpr bool PartialHandover(bool structure, bool engineer, bool command) { return !command && PartialKind(structure, engineer, command); }
// PARITY:MR6b (lua/SimUtils.lua:836-838, 1051-1053, 1120-1200): what a handover does with one unit of the beaten army. Walls go
// only under partial share, as structures; full share, the killer, defectors and civilians leave them standing, with nobody.
enum class HandoverFate { Give, Kill, Stay };
inline HandoverFate FateOf(const std::string& how, bool wall, bool structure, bool engineer, bool command) {
	if (how == "until_death") return HandoverFate::Kill;
	if (how == "neutral") return HandoverFate::Give;   // REQ MCH-006 R4: ours, everything
	if (how == "partial") return PartialHandover(structure, engineer, command) ? HandoverFate::Give : HandoverFate::Kill;
	if (wall) return HandoverFate::Stay;
	return command ? HandoverFate::Kill : HandoverFate::Give;
}
constexpr int32_t COMMAND_SAFE_S = 120;   // PARITY: CommanderSafeTime
constexpr int32_t EARLIEST_RECALL_S = 300;   // PARITY: MinimumShareTime
inline int32_t RecallAt(int32_t now, int32_t fps) {
	return std::max(EARLIEST_RECALL_S * fps, now + COMMAND_SAFE_S * fps);
}
inline bool SafeToRecall(int32_t now, int32_t lastHit, int32_t fps) {
	return lastHit < 0 || now - lastHit >= COMMAND_SAFE_S * fps;
}
struct SharedArmy {
	int32_t since = 0, until = -1;   // permanent when negative
	std::string mode;
	std::vector<int32_t> commanders;
	bool Due(int32_t frame) const { return until >= 0 && frame >= until; }
	bool EarlyLoss(int32_t frame, int32_t fps) const {
		return until >= 0 ? frame < until : frame - since < COMMAND_SAFE_S * fps;
	}
	template<class A> void Walk(A& a) { a(since, until, mode, commanders); }
};
struct Departure {
	int32_t unit = -1, at = 0;
	bool recall = false;
	template<class A> void Walk(A& a) { a(unit, at, recall); }
};

// 15-054: higher-rated humans have priority. Unrated players and AI
// are ordered by current score, with team order breaking ties.
struct Recipient {
	int32_t team = -1;
	std::optional<float> rating;
	float score = 0;
	bool BetterThan(const Recipient& other) const {
		if (other.team < 0) return true;
		if (rating.has_value() != other.rating.has_value()) return rating.has_value();
		if (rating != other.rating) return rating > other.rating;
		return score != other.score ? score > other.score : team < other.team;
	}
};
template<class Fits> int32_t RecipientWithRoom(const std::vector<Recipient>& ranked, Fits fits) {
	for (const auto& candidate : ranked) if (fits(candidate.team)) return candidate.team;
	return -1;
}
// The order a beaten army's units are offered in, so the order they take room under a cap: first its unfinished sites, not those inside a
// factory (PARITY: lua/SimUtils.lua:724-744, 913-920, EC14c), then the dearest first (:233-238)
struct Offered { bool site = false; float mass = 0; };
inline bool OfferedBefore(const Offered& a, const Offered& b) { return a.site != b.site ? a.site : a.mass > b.mass; }
// the army credited with a beaten army's end. PARITY: "command": who killed its command unit; "team_command": who killed the
// one that died last on its side; else who last killed a unit of it. Killers are stored + 1, 0: none. -1: none.
struct KillerRow {
	int32_t team = -1;
	bool allied = false;       // on the beaten army's side
	float commandDeath = 0;    // the step its command unit died, 0: it did not
	int32_t commandKiller = 0, lastKiller = 0;
};
inline int32_t KillerChoice(const std::string& mode, int32_t beaten, const std::vector<KillerRow>& rows) {
	const KillerRow* pick = nullptr;
	for (const KillerRow& r : rows) if (r.team == beaten) pick = &r;
	if (pick == nullptr) return -1;
	if (mode == "team_command")
		for (const KillerRow& r : rows) if (r.allied && r.commandDeath > pick->commandDeath) pick = &r;
	return (mode == "command" || mode == "team_command" ? pick->commandKiller : pick->lastKiller) - 1;
}
inline bool EligibleRecipient(const std::string& mode, bool allied, bool neutral, bool killed) {
	if (mode == "killer") return killed && !allied && !neutral;
	if (mode == "defect") return !allied && !neutral;
	return allied;
}

// the pings a player may send (png:<kind>:<x>:<z>); both looks receive all of them, "need" has its button in the Bulkhead look
inline bool PingKind(std::string_view kind) { return kind == "alert" || kind == "move" || kind == "attack" || kind == "need"; }

struct Values {
	float giftShare = 0, shareDelay = 0, mergeElmos = 0;   // shareDelay: steps
	int32_t pingRate = 1, launchMerge = 1, markerCap = 0, nameMax = 0;   // steps, steps, markers, characters
	template<class A> void Walk(A& a) { a(giftShare, shareDelay, mergeElmos, pingRate, launchMerge, markerCap, nameMax); }
};
struct Start {   // two armies' relation at the start
	int32_t a = 0, b = 0;
	bool allied = false;
	template<class A> void Walk(A& w) { w(a, b, allied); }
};
struct Books {   // by resource: metal, energy
	std::array<float, 2> wasted{}, delivered{};
	std::array<std::optional<float>, 2> stored{};
	template<class A> void Walk(A& a) { a(wasted, delivered, stored); }
};
struct Marker {
	float x = 0, z = 0;
	std::string name;
	template<class A> void Walk(A& a) { a(x, z, name); }
};
struct Launch {
	int32_t team = 0, frame = 0;
	float x = 0, z = 0;
	template<class A> void Walk(A& a) { a(team, frame, x, z); }
};
struct Pending {   // a defeated army's units waiting out the delay
	float at = 0;
	int32_t team = 0;
	bool share = false;   // else to the neutral army
	bool keepCommand = false;   // recheck 01-019: an abandoned army's commanders stay behind
	std::string mode;           // recheck 01-019: an abandoned army's disconnect_share; empty: share_on_defeat
	template<class A> void Walk(A& a) { a(at, team, share, keepCommand, mode); }
};

struct Arrived {   // a unit that reached its queued give order, given at the next step
	int32_t unit = 0, to = 0;
	template<class A> void Walk(A& a) { a(unit, to); }
};

struct State {
	Values values;
	bool locked = true, enforce = false;
	std::string control = "separate";
	std::map<int32_t, std::set<int32_t>> offers, never;   // by the army that offers / refuses
	std::map<int32_t, int32_t> focus;
	std::set<int32_t> disconnected;
	std::map<int32_t, bool> overflow;
	std::map<int32_t, Books> books;
	std::vector<Start> start;
	std::map<int32_t, int32_t> lastPing, nextMark;
	std::map<int32_t, std::map<int32_t, Marker>> markers;
	std::vector<Launch> launches;
	std::string signature;
	std::vector<Pending> pending;
	std::vector<Pending> explode;   // recheck 01-019: abandoned armies whose commanders explode at `at`
	std::set<int32_t> queued;
	std::vector<Arrived> arrived;
	std::map<int32_t, std::set<int32_t>> neutral;   // 15-003: armies that stand neutral to each other, both ways
	std::map<int32_t, SharedArmy> shared;
	std::vector<Departure> departures;
	std::map<int32_t, std::set<int32_t>> attempted;   // over-cap transfers continue with the next recipient
	template<class A> void WalkV4(A& a) {
		a(values, locked, enforce, control, offers, never, focus, disconnected, overflow, books, start, lastPing, nextMark, markers, launches, signature,
			pending, explode, queued, arrived, neutral);
	}
	template<class A> void Walk(A& a) { WalkV4(a); a(shared, departures, attempted); }
	bool Offered(int32_t a, int32_t b) const;
	bool Refuses(int32_t a, int32_t b) const;                     // a takes no offer from b
	bool Neutral(int32_t a, int32_t b) const;                     // 15-003: neither army takes the other as a target
	void SetNeutral(int32_t a, int32_t b, bool on);               // both ways; a == b: nothing
	const char* MayOrder(int32_t issuer, int32_t owner) const;    // of an ally: nullptr: yes, else why not
	bool HandedOver(int32_t owner) const;                        // its allies hold real control of it (union_on_disconnect, owner disconnected)
	bool Commands(int32_t issuer, int32_t owner) const;          // of an ally: the engine lets the issuer select and order it
	// PARITY:lua/aibrain.lua:518 an army is abandoned only when every player who commands it has left; under `union` each allied
	// human does from the start (lua/simInit.lua:461-475), under union_on_disconnect from the leaving on
	static bool OutlivesItsPlayers(const std::string& control);
	// PARITY:lua/sim/VictoryCondition/AbstractVictoryCondition.lua:304-345 a beaten player loses command of every army once no allied
	// human army is left in the match, also where a computer ally fights on
	// a player of a beaten army, who may still command its allies' armies. A lobby spectator, whom the engine keeps on army 0, is none
	static bool Beaten(bool spectator, bool startedAsPlayer, bool armyOut) { return spectator && startedAsPlayer && armyOut; }
	// PARITY:faf-re CWldSession.cpp:10678 only the army in view gives up its units to a click or a box, in every army control mode; a player turns the
	// view to an ally's army they command by its row on the score board (lua/ui/game/score.lua:398-400)
	static bool Selectable(bool inView, bool fullSelect, bool cheat, bool commands) { return inView || fullSelect || (commands && cheat); }
	static bool MayFocus(bool running, bool cheat, bool own, bool commands) { return running && !cheat && (own || commands); }
	static bool KeepsCommand(bool beaten, bool humanAllyInPlay) { return !beaten || humanAllyInPlay; }
	void DropFocus(int32_t team);                                // a defeated army takes no army over and none takes it
	// recheck 01-019: a connected player of army `taker` may take over abandoned army `owner`: allied both ways and not
	// abandoned itself. Defeat does not count: the original lets a defeated ally rejoin by taking control
	static bool TakesOver(int32_t owner, int32_t taker, bool connected, bool alliedBothWays, bool takerAbandoned) {
		return connected && taker != owner && alliedBothWays && !takerAbandoned;   // PARITY: ShareControlWithAllies
	}
	bool Ping(int32_t team, int32_t frame);                       // false: too soon
	bool LaunchPing(int32_t team, float x, float z, int32_t frame);   // false: merged
	int32_t AddMarker(int32_t team, float x, float z, const std::string& name, int32_t frame);   // 0: full, -1: too soon
	Marker* Mark(int32_t team, int32_t id);
	std::vector<int32_t> ClearMarkers(int32_t team);
	std::vector<std::pair<int32_t, int32_t>> Renewals(int32_t a, int32_t b) const;   // PARITY: (team, id) to resend when a and b ally   // PARITY: a defeated army loses its markers; the ids removed
	std::vector<std::pair<int32_t, int32_t>> AllMarkers() const;   // (team, id) of every marker, in order
	std::string Clean(const std::string& name) const;
};

struct ResourceGift { float spent = 0, received = 0; };
inline bool MayShare(bool allied, bool alliedBack, bool neutral, bool giverOut, bool receiverOut) {
	return allied && alliedBack && !neutral && !giverOut && !receiverOut;
}
// RR-2: what of an engine share packet (share box, chat, a computer player) may pass. mayShare: MayShare above
// PARITY:FAF lua/SimUtils.lua:748-756 (units: to allies, by the option), 1544-1555 (resources: to allies; an observer gives none)
struct PacketGift { bool resources = false, units = false; };
inline PacketGift PacketGiftAllowed(bool observer, bool mayShare, const std::string& mode) {
	const bool pass = !observer && mayShare;
	return {pass, pass && mode != "none"};
}
std::string CleanName(const std::string& name, int limit, bool marker);
// as the original, a player's starting commander carries the player's name; an AI's has none
std::optional<std::string> CommanderName(const std::string& player, bool ai, int limit);
// noGift: the def carries customParams.mch_no_gift = "1", the original's INSIGNIFICANTUNIT (never given, any mode)
bool GiftAllowed(const std::string& mode, bool builder, bool commander, bool capturing, int32_t owner, int32_t giver, bool unfinished = false,
	bool noGift = false);
bool CurrentGift(const Arrived& arrived, int32_t cmd, int32_t receiver, int32_t giver, int32_t owner);
ResourceGift Gift(float giverStored, float share, float allyStored, float allyMax);
// R4: record the final settlement, including the first tick and the tick after a gift.
void Book(Books& b, size_t resource, float stored, float wasted, float given);

bool CivilianKey(const std::string& value);                  // 15-012: a start script's civilian key: 1, true or yes
// DS-000064: a spectator's client may send orders when it holds real control of some army (a defeated ally that took
// over a disconnected one); the server still checks each unit against CanControlTeam. A lobby spectator controls none
inline bool ClientMayOrder(bool spectating, bool godMode, bool controlsAnyTeam) {
	return !spectating || godMode || controlsAnyTeam;   // PARITY: OkayToMessWith authorizes by command source, not spectator state
}
bool CivilianNeutral(const std::string& option);             // 15-025: the civilian_alliance option: neutral, else hostile

} // namespace KT1::Core::Relations

#endif
