/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U08 relations panel: the share and draw rules of LuaUI/lib/relations_ui.lua and the panel's markup. No engine include.

#ifndef KT1_CORE_HUD_RELATIONS_RULES_H
#define KT1_CORE_HUD_RELATIONS_RULES_H

#include "../HudKit/Format.h"

#include <cmath>
#include <map>
#include <optional>

namespace KT1::Core::HudRelations {

constexpr float SHARE = 0.25f;          // DESIGN: quick share, UI-SPEC 11.2 (share of my stored)
constexpr float GIVE_DEFAULT = 0.5f;    // PLACEHOLDER: slider start (MCH-004 gift_share 0.5)

// An ally acquired during play can receive gifts without exposing their storage.
// When room is private, quote the amount offered. The simulation applies its own cap.
inline float ShareAmount(float stored, std::optional<float> free, float share) {
	if (!(stored > 0 && share > 0 && share <= 1)) return 0;
	return std::floor(std::min(stored * share, std::max(0.0f, free.value_or(stored))));
}

enum class Offer { None, From, To };
struct Army {
	int team = 0;
	std::string name;
	bool ai = false, dead = false, otherAllyTeam = false;
	std::string color;
	Offer offer = Offer::None;          // enemies
	bool abandoned = false;             // 15-084: its last player has left (team param mch_disconnected)
};
struct Giving { int team = -1; float metal = GIVE_DEFAULT, energy = GIVE_DEFAULT; };

struct View {
	std::vector<Army> allies, enemies;
	bool locked = false, giftsOff = false;
	bool share = false, alliedVictory = true, draw = false;
	std::string control;                // the mch_army_control value
	int focus = -1;                     // 15-084: the ally whose army I order, -1 none
	bool recallPending = false;
	std::string recallRefused;          // empty: the control is offered
	std::optional<Giving> giving;
};

// PNG-096: the chat line a player's own draw offer and its withdrawal send to everyone (PARITY: lua.nx2
// lua/ui/game/diplomacy.lua:596-628, in our words). It follows the army's offer as the rules hold it, so a refused request
// says nothing and every control that offers is covered.
struct DrawWatch {
	int team = -1;
	bool offered = false;
	// null: nothing to say. A first look (or another army's) only records; a beaten army's offer lapses in silence
	const char* Update(int now, bool on, bool beaten) {
		const bool said = now == team && on != offered && !beaten;
		team = now;
		offered = on;
		return !said ? nullptr : on ? "I am offering a draw." : "I am withdrawing my draw offer.";
	}
};

// what a control does; the panel carries it out
enum class Act { Overflow, AlliedVictory, Recall, GiveUnits, GiveResources, Break, GiveConfirm, GiveCancel, Draw, Accept, OfferAlliance, Focus, Unfocus, None };
struct Bind { std::string id; Act act; int team = -1; };
struct Page { std::string rml; std::vector<Bind> binds; };

// PARITY:15-084 (ShareControlWithAllies): who may take control of an ally's army. focus: any living ally, one at a time;
// union_on_disconnect: only an ally whose players have all left (the original's union share mode); separate and common: never; union: never, the
// allies command it without taking control
inline bool TakeControlShown(const View& v, const Army& a) {
	if (a.dead) return false;
	if (v.control == "focus") return true;
	if (v.control == "union_on_disconnect") return a.abandoned || v.focus == a.team;   // a held focus can always be released
	return false;
}

// R5: a draw is possible only when every other army still in play is human
inline bool DrawShown(const View& v) {
	const auto ai = [](const Army& a) { return a.ai && !a.dead; };
	return std::none_of(v.allies.begin(), v.allies.end(), ai) && std::none_of(v.enemies.begin(), v.enemies.end(), ai);
}

inline Page Render(const View& v) {
	using HudKit::Esc;
	Page page;
	std::string& rml = page.rml;
	const auto onOff = [](bool b) { return b ? "on" : "off"; };
	struct Button { const char* key; const char* label; Act act; };
	const auto row = [&](const Army& a, const std::vector<Button>& buttons) {
		std::string spans;
		for (const auto& b: buttons) {
			const std::string id = "rel-" + std::to_string(a.team) + "-" + b.key;
			spans += "<span class=\"ksmall\" id=\"" + id + "\">" + b.label + "</span>";
			page.binds.push_back({id, b.act, a.team});
		}
		rml += std::string("<div class=\"rel-row") + (a.dead ? " dead" : "") + "\"><span class=\"sb-swatch\" style=\"background-color: " + a.color
			+ ";\"></span><span class=\"rel-name\">" + (a.ai ? "[AI] " : "") + Esc(a.name) + (a.dead ? " (defeated)" : "") + "</span>" + spans + "</div>";
	};

	rml += "<div class=\"ohead\">Allies <span class=\"rel-note\">army control: " + Esc(v.control) + "</span></div>";
	const std::string allied = std::string("<span class=\"ksmall\" id=\"rel-allied\">Allied victory: ") + onOff(v.alliedVictory) + "</span></div>";
	if (!v.locked) {
		rml += std::string("<div class=\"rel-row\"><span class=\"ksmall\" id=\"rel-overflow\">Share resources: ") + onOff(v.share) + "</span>" + allied;
		page.binds.push_back({"rel-overflow", Act::Overflow});
		page.binds.push_back({"rel-allied", Act::AlliedVictory});
	} else {
		rml += std::string("<div class=\"rel-row\"><span class=\"rel-none\">Share resources: ") + onOff(v.share) + " (teams locked)</span></div>";
	}
	if (v.recallPending || !v.recallRefused.empty()) {
		rml += "<div class=\"rel-row\"><span class=\"rel-none\" id=\"rel-recall\" tip=\"Surrender\" tipdesc=\""
			+ (v.recallPending ? std::string("Your request is pending.") : Esc(v.recallRefused)) + "\">Surrender (unavailable)</span></div>";
	} else {
		rml += "<div class=\"rel-row\"><span class=\"ksmall\" id=\"rel-recall\" tip=\"Surrender\" tipdesc=\"Ask your team to leave the battle.\">Surrender</span></div>";
		page.binds.push_back({"rel-recall", Act::Recall});
	}
	if (v.allies.empty()) rml += "<div class=\"rel-none\">none</div>";
	for (const auto& a: v.allies) {
		std::vector<Button> b;
		if (!a.dead && !a.ai) {
			if (v.giftsOff) b.push_back({"units", "Give units (off)", Act::None});
			else b.push_back({"units", "Give units", Act::GiveUnits});
			b.push_back({"res", "Give resources", Act::GiveResources});
		}
		// PARITY:15-084: the take-control action sends mch:focus (KT1HudRelations); the sim checks it again (MayOrder)
		if (TakeControlShown(v, a)) {
			if (v.focus == a.team) b.push_back({"focus", "Release control", Act::Unfocus});
			else b.push_back({"focus", "Take control", Act::Focus});
		}
		if (!a.dead && !v.locked && a.otherAllyTeam) b.push_back({"break", "Break", Act::Break});   // AI allies too (REL-BREAK-AI)
		row(a, b);
		if (!a.dead && !a.ai && v.giving && v.giving->team == a.team) {
			rml += HudKit::Fmt("<div class=\"rel-give\">Material <input type=\"range\" id=\"rel-sm\" min=\"0\" max=\"100\" step=\"5\" value=\"%d\"/>"
				" Power <input type=\"range\" id=\"rel-se\" min=\"0\" max=\"100\" step=\"5\" value=\"%d\"/>"
				"<span class=\"ksmall\" id=\"rel-gok\">Confirm</span><span class=\"ksmall\" id=\"rel-gno\">Cancel</span></div>",
				static_cast<int>(std::floor(v.giving->metal * 100.0f)), static_cast<int>(std::floor(v.giving->energy * 100.0f)));   // DESIGN: percent
			page.binds.push_back({"rel-gok", Act::GiveConfirm});
			page.binds.push_back({"rel-gno", Act::GiveCancel});
		}
	}
	if (DrawShown(v)) {
		rml += std::string("<div class=\"ohead\">Enemies <span class=\"ksmall\" id=\"rel-draw\">") + (v.draw ? "Withdraw draw" : "Offer draw") + "</span></div>";
		page.binds.push_back({"rel-draw", Act::Draw});
	} else {
		rml += "<div class=\"ohead\">Enemies</div>";
	}
	if (v.enemies.empty()) rml += "<div class=\"rel-none\">none</div>";
	for (const auto& a: v.enemies) {
		std::vector<Button> b;
		if (!a.dead && !a.ai && !v.locked) {
			if (a.offer == Offer::From) b.push_back({"accept", "Accept alliance", Act::Accept});
			else if (a.offer == Offer::To) b.push_back({"offered", "Offer sent", Act::None});
			else b.push_back({"offer", "Offer alliance", Act::OfferAlliance});
		}
		row(a, b);
	}
	std::erase_if(page.binds, [](const Bind& b) { return b.act == Act::None; });
	return page;
}

// the page without where the sliders stand: a page drawn again takes a slider out of the player's hand
inline std::string Shape(View v) {
	if (v.giving) v.giving->metal = v.giving->energy = 0.0f;
	return Render(v).rml;
}

// 15-068: the surrender vote's line: whole seconds left and the yes / no tally of the armies that vote
inline std::string RecallLine(float framesLeft, float framesPerSecond, int yes, int no, int size) {
	const int secs = framesPerSecond > 0.0f && framesLeft > 0.0f ? static_cast<int>(std::ceil(framesLeft / framesPerSecond)) : 0;
	return "Surrender vote: leave the battle? " + std::to_string(secs) + " s left, " + std::to_string(yes) + " yes, " + std::to_string(no) +
		" no of " + std::to_string(size) + ".";
}

// The panel closes when a request is sent. Observe the simulation's
// acknowledgement independently of panel visibility or the cooldown text.
struct RecallFeedback {
	std::optional<float> pending;
	std::optional<float> closed;
	bool Poll(float ack, float resultFrame) {
		if (pending && *pending != ack) pending.reset();
		const bool notify = closed && resultFrame >= 0 && *closed != resultFrame;
		closed = resultFrame;
		return notify;
	}
};

// Incoming alliance offers and the recall vote (UIA-097, UI-321): arrival order, the vote first, one answer per sender.
struct Incoming { int team = -1; std::string name; bool recall = false; float sequence = 0; };
class OfferQueue {
public:
	const Incoming* Front() const { return offers.empty() ? nullptr : &offers.front(); }
	bool Empty() const { return offers.empty(); }
	void Push(int team, std::string name) { offers.push_back({team, std::move(name), false}); }
	std::optional<Incoming> Answer() {
		if (offers.empty()) return std::nullopt;
		Incoming first = offers.front();
		offers.erase(offers.begin());
		if (first.recall) voted = true;
		else std::erase_if(offers, [&](const Incoming& o) { return !o.recall && o.team == first.team; });
		return first;
	}
	// true: the queue changed
	bool Recall(bool asked) {
		if (!asked) voted = false;
		if (voted) return false;   // the local answer can precede the next synced ballot update
		const auto held = std::find_if(offers.begin(), offers.end(), [](const Incoming& o) { return o.recall; });
		if (asked == (held != offers.end())) return false;
		if (asked) offers.insert(offers.begin(), Incoming{-1, {}, true});
		else offers.erase(held);
		return true;
	}
	// Several offers can arrive between HUD scans. A new sequence from the
	// same sender also catches a withdrawal and re-offer within one scan.
	bool Scan(int team, const std::string& name, bool proposes, float sequence = 0) {
		const auto at = seen.find(team);
		if (at == seen.end() && !proposes) return false;
		if (at != seen.end() && proposes && at->second == sequence) return false;
		const auto removed = std::erase_if(offers, [team](const Incoming& o) { return !o.recall && o.team == team; });
		if (!proposes) { seen.erase(team); return removed != 0; }
		seen[team] = sequence;
		const auto before = std::find_if(offers.begin(), offers.end(), [sequence](const Incoming& o) { return !o.recall && o.sequence > sequence; });
		offers.insert(before, Incoming{team, name, false, sequence});
		return true;
	}

private:
	std::vector<Incoming> offers;
	std::map<int, float> seen;
	bool voted = false;
};

} // namespace KT1::Core::HudRelations

#endif
