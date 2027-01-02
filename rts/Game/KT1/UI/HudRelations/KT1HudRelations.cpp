/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U08: the relations panel, resource gifts, alliance offers and the surrender vote (code/LuaUI/Widgets/hud_relations.lua).

#include "Game/KT1/Core/HudRelations/Rules.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScoreReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Input/KeyInput.h"

#include <SDL_keycode.h>

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace R = Core::HudRelations;
namespace M = HudMatch;
using Core::HudKit::Esc;
using HudKit::Class;

constexpr char NAME[] = "HudRelations";
constexpr float TURN_WAIT = 5.0f;       // DESIGN: seconds for the sim to answer; refused after that
constexpr float SCAN_EVERY = 1.0f;      // DESIGN: seconds, as the Lua

class HudRelations final: public HudKit::Panel {
public:
	HudRelations(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_relations.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-37, {   // DESIGN: the widget's layer
			{"api", "hudRelations.Toggle", "toggle"},
			{"api", "hudRelations.Close", "close"},
			{"api", "hudRelations.IsOpen", "open"},
			{"api", "hudRelations.ShareAmount", "shareamount"},
			{"api", "hudRelations.Give", "give"},
			{"api", "hudRelations.GiveShares", "giveshares"},
			{"api", "hudRelations.Answer", "answer"},
			{"api", "hudRelations.AskGiveUnits", "askgive"},
			{"api", "hudRelations.OfferFrom", "offerfrom"},
			{"api", "hudRelations.OpenGive", "opengive"},
			{"action", "relations", "toggle"},
			{"action", "recallvote", "recallkey"},   // port 18-040: the team recall vote on its own key
			{"intercept", "offer", "offerkey", {"textFocus", "hudModal.Top"}},
		}};
	}
	void Attach() override {
		open = false;
		OnClick("sc-relations", [this] { Toggle(); });
		OnClick("offer-yes", [this] { Answer("accept"); });
		OnClick("offer-no", [this] { Answer("reject"); });
		OnClick("offer-never", [this] { Answer("never"); });
	}

	void Taken() override {
		lastRml.reset();
		if (const auto* e = HudKit::El("relations")) open = !e->IsClassSet("hidden");   // as the Lua left it
		if (open) Render();
		ShowOffer();
	}

	void Update(float dt) override {
		DrawNotice();
		since += dt;
		// "Take control" also turns the view there, once the sim has granted it: units are selected only in the army in view
		if (turnTo >= 0 && (M::Focus(turnTo) || HudKit::Now() > turnUntil)) turnTo = -1;
		if (since <= SCAN_EVERY) return;
		since = 0.0f;
		ScanRecallVote();
		ScanOffers();
		if (open) Render();
	}

	int Event(const std::string& name) override {
		const int team = static_cast<int>(ArgNumber(0));
		if (name == "toggle") Toggle();
		else if (name == "close") Close();
		else if (name == "open") {
			lua_pushboolean(L, open);
			return 1;
		} else if (name == "key") {
			lua_pushboolean(L, Key(team));
			return 1;
		} else if (name == "offerkey") {   // a text field or a dialog has the keyboard: not ours
			lua_pushboolean(L, !ArgBool(0) && !ArgBool(1) && Key(static_cast<int>(ArgNumber(2))));   // DESIGN: argument place
			return 1;
		} else if (name == "give") {
			lua_pushnumber(L, Give(team, ArgString(1) == "metal", ArgNumber(2, R::SHARE)));   // DESIGN: argument place or text format
			return 1;
		} else if (name == "giveshares") {
			lua_pushnumber(L, ArgNumber(1) > 0.0f ? Give(team, true, ArgNumber(1)) : 0.0f);
			lua_pushnumber(L, ArgNumber(2) > 0.0f ? Give(team, false, ArgNumber(2)) : 0.0f);   // DESIGN: argument place or text format
			return 2;   // DESIGN: argument place or text format
		} else if (name == "shareamount") {
			lua_pushnumber(L, Amount(ArgString(0) == "metal", static_cast<int>(ArgNumber(1)), ArgNumber(2, R::SHARE)));   // DESIGN: argument place or text format
			return 1;
		} else if (name == "askgive") AskGiveUnits(team);
		else if (name == "giveunits") GiveUnits(team);
		else if (name == "recallkey") {
			if (hidden || !Available()) return 0;
			ScanRecallVote();
			if (const auto* offer = queue.Front(); offer != nullptr && offer->recall) Answer("accept");
		} else if (name == "recall") {
			recall.pending = RecallStamp("mch_recall_ack");
			Message("recall");
			Close();
		} else if (name == "answer") Answer(ArgString(0));
		else if (name == "offerfrom") {
			queue.Push(team, ArgString(1));
			ShowOffer();
		} else if (name == "opengive") {
			giving = R::Giving{team};
			lastRml.reset();
			if (open) Render();
		}
		return 0;
	}

private:
	static void Message(const std::string& verb) { RulesMsg("mch:" + verb); }
	static void Message(const std::string& verb, const std::string& a) { RulesMsg("mch:" + verb + ":" + a); }

	bool Locked() const {
		const auto lock = M::GameParam("mch_team_lock");
		return std::holds_alternative<std::monostate>(lock) || M::IsOne(lock);   // without the param the Lua's Game.fixedAllies fallback is true
	}
	static bool Available() { return !M::Replay() && !M::Spectating(); }
	bool OfferFrom(int team) const { return M::IsOne(M::TeamParam(L, team, "mch_offer_" + std::to_string(M::OwnTeam()))); }
	bool OfferTo(int team) const { return M::IsOne(M::TeamParam(L, M::OwnTeam(), "mch_offer_" + std::to_string(team))); }

	float Amount(bool metal, int team, float share) const {
		const auto army = M::Army(team);
		if (!Available() || !army || team == M::OwnTeam() || !army->mutual || army->dead || army->gaia) return 0;
		const auto mine = M::Resources(L, M::OwnTeam(), metal);
		const auto theirs = M::Resources(L, team, metal);
		std::optional<float> free;
		if (theirs) free = theirs->capacity - theirs->current;
		else if (const auto score = ReadHudScore(L, Core::HudScore::Mode::Net, false, false)) {
			// Split ally teams can see their mutual allies' economy on the score
			// board, even though the private team-resource read is unavailable.
			for (const auto& row: score->rows) {
				if (row.team != team || !row.ally || row.dead) continue;
				const auto& resource = row.resources[metal ? 0 : 1];
				if (resource.store) free = resource.capacity - *resource.store;
				break;
			}
		}
		return R::ShareAmount(mine ? mine->current : 0.0f, free, share);
	}
	// the gadget moves the amount and announces it; the return is the expected amount
	float Give(int team, bool metal, float share) const {
		const float amount = Amount(metal, team, share);
		if (amount <= 0.0f) return 0.0f;
		Message("giveres", std::to_string(team) + (metal ? ":metal:" : ":energy:") + HudKit::Number(share, "%.3f"));
		return amount;
	}
	void AskGiveUnits(int team) {
		const auto army = M::Army(team);
		if (!Available() || !army || team == M::OwnTeam() || !army->mutual || army->dead || army->gaia) return;
		giveTeam = team;
		giveList.clear();
		for (const int id: M::Selection()) giveList += (giveList.empty() ? "" : ",") + std::to_string(id);
		if (giveList.empty()) return;
		giveQueued = KeyInput::GetKeyModState(KMOD_SHIFT) != 0;   // shift: each unit is given when it gets there
		Call("WG.hudNative.Confirm", {"Give the selected units to " + army->name + (giveQueued ? " after their orders?" : "?"),
			std::string(NAME), std::string("giveunits"), static_cast<float>(team)});
	}
	void GiveUnits(int team) {
		if (team != giveTeam || giveList.empty() || !Available()) return;
		Message(giveQueued ? "givequeued" : "giveunits", std::to_string(team) + ":" + giveList);
		giveList.clear();
	}

	int giveTeam = -1;
	std::string giveList;   // selection at the time of the confirmation prompt
	bool giveQueued = false;

	// every frame, so an offer withdrawn at once is still told
	void DrawNotice() {
		if (!Available()) {
			drawWatch = {};
			return;
		}
		const int me = M::OwnTeam();
		const auto army = M::Army(me);
		if (const char* line = drawWatch.Update(me, M::IsOne(M::TeamParam(L, me, "mch_draw_offer")), army && army->dead))
			Command(std::string("say ") + line);
	}

	void Close() {
		open = false;
		Class("relations", "hidden", true);
	}
	void Toggle() {
		if (open) {
			Close();
			return;
		}
		if (!Available() || hidden) return;
		Call("WG.hudSession.SetMenu", {false});   // menu and relations exclude each other
		Call("WG.hudSession.Reveal", {false});
		Call("WG.hudTools.SetOpen", {false});
		open = true;
		lastRml.reset();
		Render();
		Class("relations", "hidden", false);
	}

	R::View Read() {
		R::View v;
		const int me = M::OwnTeam();
		v.locked = Locked();
		v.giftsOff = M::String(M::GameParam("mch_gift_units")) == "none";
		v.share = M::IsOne(M::TeamParam(L, me, "mch_overflow"));
		auto allied = M::TeamParam(L, me, "mch_allied_victory");
		if (std::holds_alternative<std::monostate>(allied)) allied = M::GameParam("mch_allied_victory");
		v.alliedVictory = std::holds_alternative<std::monostate>(allied) || M::IsOne(allied);
		v.draw = M::IsOne(M::TeamParam(L, me, "mch_draw_offer"));
		v.control = M::String(M::GameParam("mch_army_control"));
		if (v.control.empty()) v.control = "separate";
		v.recallRefused = M::String(M::TeamParam(L, me, "mch_recall_refused"));
		v.recallPending = recall.pending.has_value() && v.recallRefused.empty();
		v.giving = giving;
		v.focus = focus;
		for (const auto& army: M::Armies()) {
			if (army.team == me || army.gaia || M::IsOne(M::TeamParam(L, army.team, "mch_civilian"))) continue;
			R::Army row;
			row.team = army.team;
			row.name = army.name;
			row.ai = army.ai;
			row.dead = army.dead;
			row.abandoned = M::IsOne(M::TeamParam(L, army.team, "mch_disconnected"));   // 15-084
			row.otherAllyTeam = army.allyTeam != M::OwnAllyTeam();
			row.color = Core::HudKit::Hex(army.rgb);
			if (!row.otherAllyTeam || army.mutual) {
				v.allies.push_back(std::move(row));
			} else {
				row.offer = OfferFrom(army.team) ? R::Offer::From : OfferTo(army.team) ? R::Offer::To : R::Offer::None;
				v.enemies.push_back(std::move(row));
			}
		}
		return v;
	}

	void Render() {
		const auto view = Read();
		auto shape = R::Shape(view);
		if (lastRml && *lastRml == shape) return;
		lastRml = std::move(shape);
		const auto page = R::Render(view);
		if (auto* e = HudKit::El("relations")) e->SetInnerRML(page.rml);
		for (const auto& bind: page.binds) {
			OnClick(bind.id, [this, bind, share = view.share, allied = view.alliedVictory, draw = view.draw, allies = !view.allies.empty()] {
				Run(bind, share, allied, draw, allies);
				lastRml.reset();
				Render();
			});
		}
		for (const bool metal: {true, false}) {
			On(metal ? "rel-sm" : "rel-se", "change", [this, metal](const Rml::Dictionary& parameters) {
				if (!giving) return;
				const float value = Rml::Get<float>(parameters, "value", 0.0f) / 100.0f;   // DESIGN: percent
				(metal ? giving->metal : giving->energy) = value;
			});
		}
	}

	void Run(const R::Bind& bind, bool share, bool allied, bool draw, bool allies) {
		const auto team = std::to_string(bind.team);
		switch (bind.act) {
			case R::Act::Overflow: Message("overflow", share ? "0" : "1"); break;
			case R::Act::AlliedVictory: Message("allied_victory", allied ? "0" : "1"); break;
			case R::Act::Draw: Message("draw", draw ? "0" : "1"); break;
			case R::Act::Recall:
				Call("WG.hudNative.Confirm", {std::string(allies
					? "Send your team a vote to leave the battle? Your army leaves if it passes."
					: "Leave the battle? You have no living allies, so there is no vote."), std::string(NAME), std::string("recall")});
				break;
			case R::Act::GiveUnits: AskGiveUnits(bind.team); break;
			case R::Act::GiveResources:
				if (giving && giving->team == bind.team) giving.reset();
				else giving = R::Giving{bind.team};
				break;
			case R::Act::Break: Message("break", team); break;
			case R::Act::GiveConfirm:
				if (giving && giving->metal > 0.0f) Give(giving->team, true, giving->metal);
				if (giving && giving->energy > 0.0f) Give(giving->team, false, giving->energy);
				giving.reset();
				break;
			case R::Act::GiveCancel: giving.reset(); break;
			case R::Act::Accept: Message("accept", team); break;
			case R::Act::OfferAlliance: Message("offer", team); break;
			case R::Act::Focus: Message("focus", team); focus = turnTo = bind.team; turnUntil = HudKit::Now() + TURN_WAIT; break;   // the sim refuses if not allowed
			case R::Act::Unfocus: Message("focus", "-1"); focus = turnTo = -1; M::Focus(M::OwnTeam()); break;
			case R::Act::None: break;
		}
	}

	void ShowOffer() {
		const auto* o = queue.Front();
		Class("offer", "hidden", o == nullptr || hidden);
		Class("offer-never", "hidden", o != nullptr && o->recall);
		if (o != nullptr) HudKit::Text("offer-text", o->recall ? RecallText() : Esc(o->name) + " offers an alliance.");
	}
	std::string RecallText() const {   // 15-068: the countdown and who has voted
		const int me = M::OwnTeam();
		const auto Num = [&](const char* k) { return M::Float(M::TeamParam(L, me, k), 0.0f); };
		return R::RecallLine(Num("mch_recall_end") - static_cast<float>(M::Frame()), M::FramesPerSecond(), static_cast<int>(Num("mch_recall_yes")),
			static_cast<int>(Num("mch_recall_no")), static_cast<int>(Num("mch_recall_size")));
	}
	void Answer(const std::string& kind) {
		const auto o = queue.Answer();
		if (!o) return;
		if (o->recall) Message("vote", kind == "accept" ? "1" : "0");
		else if (kind == "accept" || kind == "reject" || kind == "never") Message(kind, std::to_string(o->team));
		ShowOffer();
	}
	float RecallStamp(const char* key) const { return M::Float(M::TeamParam(L, M::OwnTeam(), key), -1.0f); }
	void ScanRecallVote() {
		if (!Available()) return;
		if (recall.Poll(RecallStamp("mch_recall_ack"), RecallStamp("mch_recall_closed"))) {
			const auto result = M::String(M::TeamParam(L, M::OwnTeam(), "mch_recall_result"));
			if (!result.empty()) Call("WG.hudAlerts.Raise", {std::string("recall_result"), std::string("match"), "Surrender vote " + result, std::string("caution")});
		}
		if (queue.Recall(M::IsOne(M::TeamParam(L, M::OwnTeam(), "mch_recall_vote")))) ShowOffer();
		else if (const auto* o = queue.Front(); o != nullptr && o->recall && !hidden) HudKit::Text("offer-text", RecallText());   // the countdown ticks
	}
	void ScanOffers() {
		if (Locked() || !Available()) return;
		for (const auto& army: M::Armies()) {
			if (army.team == M::OwnTeam() || army.gaia) continue;
			const bool proposes = !army.dead && !army.ai && !army.mutual && !M::IsOne(M::TeamParam(L, army.team, "mch_civilian")) && OfferFrom(army.team) && army.allyTeam != M::OwnAllyTeam();
			const float sequence = proposes ? M::Float(M::TeamParam(L, M::OwnTeam(), "mch_offer_order_" + std::to_string(army.team)), 0.0f) : 0.0f;
			if (queue.Scan(army.team, army.name, proposes, sequence)) ShowOffer();
		}
	}
	// Enter (and keypad Enter) accepts, Esc rejects; the widget has asked about text focus and the modal
	bool Key(int key) {
		constexpr int ENTER = 13, KEYPAD_ENTER = 0x4000010E, ESCAPE = 27;   // DESIGN: SDL key codes
		if (queue.Empty() || hidden) return false;
		if (key != ENTER && key != KEYPAD_ENTER && key != ESCAPE) return false;
		Answer(key == ESCAPE ? "reject" : "accept");
		return true;
	}

	bool open = false;
	R::RecallFeedback recall;
	float since = 0.0f;
	std::optional<std::string> lastRml;
	std::optional<R::Giving> giving;
	int turnTo = -1;  // the ally whose army my view turns to when control is granted
	float turnUntil = 0.0f;
	int focus = -1;   // 15-084: the ally I asked to order (local; the sim holds the truth)
	R::OfferQueue queue;
	R::DrawWatch drawWatch;
};

} // namespace

KT1_REGISTER_SYSTEM(HudRelations, 8070, HudRelations)

} // namespace KT1
