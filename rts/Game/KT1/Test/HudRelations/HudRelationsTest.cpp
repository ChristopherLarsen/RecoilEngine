/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudRelations/Rules.h"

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
}
KT1_CASE("HUD-RELATIONS-PAGE", "rows, escaped names, locked teams, AI and dead armies, and the draw offer") {
	auto v = Two();
	auto page = Render(v);
	KT1_CHECK(Has(page.rml, "A&lt;b&gt;") && Binds(page, Act::Break) && Binds(page, Act::OfferAlliance) && Binds(page, Act::Draw));
	KT1_CHECK(Binds(page, Act::Overflow) && Has(page.rml, "Allied victory: on"));
	v.locked = true;
	page = Render(v);
	KT1_CHECK(!Binds(page, Act::Break) && !Binds(page, Act::OfferAlliance) && !Binds(page, Act::Overflow) && Has(page.rml, "(teams locked)"));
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

KT1_CASE("HUD-RELATIONS-RECALL-LINE", "15-068: the surrender vote shows whole seconds left and the yes / no tally") {
	KT1_CHECK(RecallLine(31, 30, 1, 0, 2) == "Surrender vote: leave the battle? 2 s left, 1 yes, 0 no of 2.");
	KT1_CHECK(RecallLine(-5, 30, 2, 1, 3) == "Surrender vote: leave the battle? 0 s left, 2 yes, 1 no of 3.");
}
