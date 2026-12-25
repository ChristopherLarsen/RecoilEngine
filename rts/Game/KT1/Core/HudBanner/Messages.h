/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What the title banner says for army results, handovers and diplomacy (UI-SCAN PNG-036 to 038), and where it grows
// from. PARITY: lua.nx2 lua/ui/game/gameresult.lua, lua/UserSync.lua:53-66,173-191 and
// lua/ui/game/diplomacy.lua:74-117 say which events are announced and where; the wording is ours. No engine include.

#ifndef KT1_CORE_HUD_BANNER_MESSAGES_H
#define KT1_CORE_HUD_BANNER_MESSAGES_H

#include "Banner.h"
#include "../HudScore/Rows.h"
#include "../Relations/RelationsEvents.h"

#include <vector>

namespace KT1::Core::HudBanner {

constexpr const char* MENU = "sc-menu";              // our own result
constexpr const char* RELATIONS = "sc-relations";    // diplomacy
inline std::string ScoreRow(int team) { return "sb-t" + std::to_string(team); }

// an army fell: mine at the menu button, another's at its score row
inline Request Defeat(const std::string& name, int team, bool mine, bool recalled, bool atEnd) {
	if (recalled) return {mine ? "Your team has recalled" : name + "'s team has recalled", "", RELATIONS, atEnd};
	return mine ? Request{"You have been defeated", "", MENU, atEnd} : Request{name + " has been defeated", "", ScoreRow(team), atEnd};
}

struct Winner { int team = -1; std::string name; };
struct Ending {
	bool played = false;        // the viewer commanded an army in this match
	int army = -1;              // that army
	bool won = false, draw = false, replay = false;
	bool defeatTold = false;    // the viewer's own defeat has had its banner
	std::vector<Winner> winners;
};
// the one banner at the match's end: the last one announced is the one seen, so it carries the whole news
inline Request End(const Ending& e) {
	std::string names;
	for (size_t i = 0; i < e.winners.size(); ++i)
		names += (i == 0 ? "" : i + 1 == e.winners.size() ? " and " : ", ") + e.winners[i].name;
	const std::string wins = e.winners.empty() ? std::string() : names + (e.winners.size() > 1 ? " win" : " wins");
	if (e.played && !e.replay) {
		if (e.draw) return {"The match is a draw", "", MENU, true};
		if (e.won) return {"Victory", "", MENU, true};
		if (!e.defeatTold) return {"You have been defeated", "", MENU, true};
	}
	const std::string result = e.draw ? std::string("The match is a draw") : wins;
	const std::string goal = !e.draw && !e.winners.empty() ? ScoreRow(e.winners.front().team) : std::string();
	const char* over = e.replay ? "Replay over" : "Game over";
	if (result.empty()) return {over, "", goal, true};
	return e.replay ? Request{over, result, goal, true} : Request{result, over, goal, true};
}

// a whole army is now the viewer's to command
inline Request Handed(const Relations::ArmyHanded& e, const std::string& sender) {
	using Why = Relations::Handover;
	const auto why = static_cast<Why>(e.reason);
	const char* title = why == Why::Partial ? "Partial share" : why == Why::Killer ? "Taken by your army"
		: why == Why::Defectors ? "Defectors" : why == Why::Disconnect ? "Disconnected: army shared"
		: why == Why::DisconnectTemporary ? "Disconnected: army on loan" : "Full share";
	std::string text;
	if (why == Why::Disconnect) text = sender + "'s units and commander are yours until the commander is lost";
	else if (why == Why::DisconnectTemporary) text = sender + "'s units and commander are yours until the commander is lost or recalls";
	else text = sender + "'s units have been handed to you";
	if (why == Why::Disconnect || why == Why::DisconnectTemporary)
		text += "\nAfter that: " + std::string(HudScore::DefeatRule(e.after));
	return {title, text, "", false};
}

// me: the viewer's army (-1: none). Nothing for an event that concerns only others
inline std::optional<Request> Diplomacy(const Relations::Diplomacy& e, int me, const std::string& from, const std::string& to) {
	using Kind = Relations::Deed;
	std::string title;
	switch (static_cast<Kind>(e.kind)) {
		case Kind::Accepted: title = me == e.to ? from + " accepts your alliance" : from + " and " + to + " are now allies"; break;
		case Kind::Broken: title = me == e.to ? from + " has broken your alliance" : from + " and " + to + " are no longer allies"; break;
		case Kind::Rejected: if (me == e.to) title = from + " rejects your alliance"; break;
		case Kind::Ignored: if (me == e.to) title = from + " is ignoring your offers"; break;
	}
	if (title.empty()) return std::nullopt;
	return Request{title, "", RELATIONS, false};
}

} // namespace KT1::Core::HudBanner

#endif
