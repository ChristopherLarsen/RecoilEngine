/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Options.h"
#include "Game/KT1/Core/HudRelations/Rules.h"

#include <algorithm>

using namespace KT1::Core::HudRelations;

namespace {
bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
bool Binds(const Page& page, Act act) {
	return std::any_of(page.binds.begin(), page.binds.end(), [&](const Bind& b) { return b.act == act; });
}
View Two() {
	View v;
	v.control = "separate";
	v.allies.push_back({1, "A<b>", false, false, true, "#ff0000", Offer::None});
	v.enemies.push_back({2, "Foe", false, false, true, "#00ff00", Offer::None});
	return v;
}
}

KT1_CASE("HUD-RELATIONS-SHARE", "a gift is a whole share of the store, within the receiver's free storage") {
	KT1_CHECK_EQ(ShareAmount(1001.0f, 5000.0f, SHARE), 250.0f);
	KT1_CHECK_EQ(ShareAmount(1000.0f, 99.5f, SHARE), 99.0f);
	KT1_CHECK_EQ(ShareAmount(1000.0f, -1.0f, SHARE), 0.0f);
	KT1_CHECK_EQ(ShareAmount(1000.0f, std::nullopt, SHARE), 250.0f);   // a new alliance keeps its capacity private
	KT1_CHECK_EQ(ShareAmount(1000.0f, std::nullopt, 1.5f), 0.0f);
}
KT1_CASE("HUD-RELATIONS-PAGE", "rows, escaped names, locked teams, AI and dead armies, and the draw offer") {
	auto v = Two();
	auto page = Render(v);
	KT1_CHECK(Has(page.rml, "A&lt;b&gt;") && Binds(page, Act::Break) && Binds(page, Act::OfferAlliance) && Binds(page, Act::Draw));
	KT1_CHECK(Binds(page, Act::Overflow) && Has(page.rml, "Allied victory: on"));
	v.locked = true;
	page = Render(v);
	KT1_CHECK(!Binds(page, Act::Break) && !Binds(page, Act::OfferAlliance) && !Binds(page, Act::Overflow) && Has(page.rml, "(teams locked)"));
	KT1_CHECK(!Binds(page, Act::AlliedVictory) && !Has(page.rml, "Allied victory"));
	v = Two();
	v.enemies[0].ai = true;
	page = Render(v);
	KT1_CHECK(!Binds(page, Act::Draw) && !Binds(page, Act::OfferAlliance) && Has(page.rml, "[AI] Foe"));
	v.enemies[0].dead = true;
	KT1_CHECK(DrawShown(v) && Has(Render(v).rml, "(defeated)"));
	v.giving = Giving{1};
	KT1_CHECK(Has(Render(v).rml, "value=\"50\"") && Binds(Render(v), Act::GiveConfirm));
	v.giftsOff = true;
	KT1_CHECK(!Binds(Render(v), Act::GiveUnits) && Has(Render(v).rml, "Give units (off)"));
	v.allies[0].dead = true;
	KT1_CHECK(!Binds(Render(v), Act::GiveConfirm) && !Binds(Render(v), Act::GiveResources));
}
KT1_CASE("HUD-RELATIONS-SLIDER", "a slider in the player's hand does not draw the page again, a change of the armies does") {
	auto v = Two();
	v.giving = Giving{v.allies.front().team, 0.25f, 0.25f};
	const auto before = Shape(v);
	v.giving->metal = 0.8f;
	KT1_CHECK(Shape(v) == before && Has(Render(v).rml, "value=\"80\""));
	v.allies.front().dead = true;
	KT1_CHECK(Shape(v) != before);
}
KT1_CASE("HUD-RELATIONS-QUEUE", "offers answer in order, one per sender, and the recall vote comes first") {
	OfferQueue q;
	KT1_CHECK(q.Scan(3, "Three", true) && !q.Scan(3, "Three", true));
	q.Push(4, "Four");
	q.Push(3, "Three");
	KT1_CHECK(q.Recall(true) && !q.Recall(true) && q.Front()->recall);
	KT1_CHECK(q.Answer()->recall);
	KT1_CHECK(q.Answer()->team == 3);
	KT1_CHECK(q.Answer()->team == 4);
	KT1_CHECK(q.Empty() && !q.Answer());
	KT1_CHECK(!q.Scan(3, "Three", false) && q.Scan(3, "Three", true));
}

KT1_CASE("HUD-RELATIONS-ARRIVAL", "offers detected in one scan follow arrival order and a fast re-offer is a new request") {
	OfferQueue q;
	KT1_CHECK(q.Scan(1, "One", true, 2) && q.Scan(5, "Five", true, 1));
	KT1_CHECK(q.Front() && q.Front()->team == 5);
	q.Answer();
	KT1_CHECK(!q.Scan(5, "Five", true, 1) && q.Scan(5, "Five", true, 3));
	KT1_CHECK(q.Front() && q.Front()->team == 1);
	q.Answer();
	KT1_CHECK(q.Front() && q.Front()->team == 5);
}

KT1_CASE("HUD-RELATIONS-RESOLVED", "withdrawn and mutually accepted offers leave the queue without disturbing a vote") {
	OfferQueue q;
	KT1_CHECK(q.Scan(3, "Three", true) && q.Scan(4, "Four", true));
	KT1_CHECK(q.Recall(true) && q.Scan(3, "Three", false));
	KT1_CHECK(q.Front() && q.Front()->recall);
	KT1_CHECK(q.Recall(false) && q.Front() && q.Front()->team == 4);
	KT1_CHECK(q.Scan(4, "Four", false) && q.Empty());
	KT1_CHECK(q.Scan(3, "Three", true) && q.Front() && q.Front()->team == 3);
}

KT1_CASE("HUD-RELATIONS-RECALL-KEY", "18-040: only the current recall can be answered, once, ahead of alliance offers") {
	OfferQueue q;
	q.Push(3, "Three");
	KT1_CHECK(!q.Recall(false) && !q.Front()->recall);
	KT1_CHECK(q.Recall(true) && q.Front()->recall);
	KT1_CHECK(q.Answer()->recall);
	KT1_CHECK(!q.Recall(true) && q.Front()->team == 3);
	KT1_CHECK(!q.Recall(false) && q.Recall(true));
	KT1_CHECK(q.Recall(false) && q.Front()->team == 3);
}

KT1_CASE("HUD-RELATIONS-RECALL-RESULT", "a closed panel still receives the vote acknowledgement and one alert per result") {
	RecallFeedback feedback;
	KT1_CHECK(!feedback.Poll(-1, -1));
	feedback.pending = -1;
	KT1_CHECK(!feedback.Poll(-1, -1) && feedback.pending);
	KT1_CHECK(feedback.Poll(10, 12) && !feedback.pending);
	KT1_CHECK(!feedback.Poll(10, 12));
	feedback.pending = 10;
	KT1_CHECK(!feedback.Poll(25, 12) && !feedback.pending);
	KT1_CHECK(feedback.Poll(25, 30));
	KT1_CHECK(!feedback.Poll(25, 30));
}

KT1_CASE("HUD-RELATIONS-RECALL-LINE", "15-068: the surrender vote shows whole seconds left and the yes / no tally") {
	KT1_CHECK(RecallLine(31, 30, 1, 0, 2) == "Surrender vote: leave the battle? 2 s left, 1 yes, 0 no of 2.");
	KT1_CHECK(RecallLine(-5, 30, 2, 1, 3) == "Surrender vote: leave the battle? 0 s left, 2 yes, 1 no of 3.");
}
KT1_CASE("SHARE-UNION-OPTION", "15-084: setup offers union on disconnect, union and focus beside separate and common (lua/ui/lobby/lobbyOptions.lua:179-206); separate is the default") {
	const auto rows = KT1::Core::Front::SkirmishOptions(false);
	const auto it = std::find_if(rows.begin(), rows.end(), [](const KT1::Core::Front::OptionRow& r) { return r.key == "army_control"; });
	KT1_CHECK(it != rows.end());
	std::vector<std::string> ids;
	for (const auto& c: it->choices) ids.push_back(c.value.s);
	KT1_CHECK(ids == (std::vector<std::string>{"separate", "common", "focus", "union_on_disconnect", "union"}));
	KT1_CHECK_EQ(it->def.s, std::string("separate"));
}
KT1_CASE("SHARE-UNION-ELIGIBLE", "15-084: take control of an ally is offered under union only once the ally is abandoned, under focus always, never otherwise") {
	auto v = Two();
	Army& a = v.allies[0];
	for (const char* c: {"separate", "common", "union"}) { v.control = c; KT1_CHECK(!TakeControlShown(v, a) && !Binds(Render(v), Act::Focus)); }
	v.control = "union_on_disconnect";
	KT1_CHECK(!TakeControlShown(v, a) && !Binds(Render(v), Act::Focus));
	a.abandoned = true;
	KT1_CHECK(TakeControlShown(v, a) && Binds(Render(v), Act::Focus) && Has(Render(v).rml, "Take control"));
	v.focus = a.team;
	KT1_CHECK(Binds(Render(v), Act::Unfocus));
	a.abandoned = false;   // the player came back: a held focus can still be released
	KT1_CHECK(Binds(Render(v), Act::Unfocus) && !Binds(Render(v), Act::Focus));
	v.focus = -1;
	a.dead = true;
	a.abandoned = true;
	KT1_CHECK(!TakeControlShown(v, a));
	a.dead = false;
	a.abandoned = false;
	v.control = "focus";
	KT1_CHECK(TakeControlShown(v, a) && Binds(Render(v), Act::Focus));
}

KT1_CASE("HUDREL-DRAW-NOTICE", "PNG-096: my draw offer and its withdrawal are each told once; a first look and a beaten army are not") {
	DrawWatch watch;
	KT1_CHECK(watch.Update(0, false, false) == nullptr);
	const char* offer = watch.Update(0, true, false);
	KT1_CHECK(offer != nullptr && watch.Update(0, true, false) == nullptr);
	const char* withdraw = watch.Update(0, false, false);
	KT1_CHECK(withdraw != nullptr && offer != nullptr && std::string(offer) != withdraw);
	KT1_CHECK(watch.Update(0, true, false) != nullptr);
	KT1_CHECK(watch.Update(0, false, true) == nullptr);   // the offer goes with the army
	DrawWatch loaded;
	KT1_CHECK(loaded.Update(0, true, false) == nullptr);   // a saved offer on load
	KT1_CHECK(loaded.Update(1, false, false) == nullptr);  // another army in view
}
