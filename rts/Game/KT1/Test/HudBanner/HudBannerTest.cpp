/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The title banner (UI-SCAN PNG-033 to 038).

#include <cmath>
#include <string>

#include "Game/KT1/Core/HudBanner/Messages.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::HudBanner;
namespace R = KT1::Core::Relations;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 0.001f; }
}

KT1_CASE("BANNER-PHASES", "PNG-035: grows 0.4 s, words come 0.2 s, hold 1.4 s (2.2 s with text), words go and it shrinks 0.4 s each") {
	KT1_CHECK(Near(Life(false), 2.8f) && Near(Life(true), 3.6f));
	Banner banner;
	KT1_CHECK(!banner.At(0.0f));
	KT1_CHECK(banner.Show({"Title", "", "sb-units", false}, false, 10.0f));
	KT1_CHECK(Near(banner.At(10.2f)->back, 0.5f) && Near(banner.At(10.2f)->words, 0.0f));
	KT1_CHECK(Near(banner.At(10.5f)->back, 1.0f) && Near(banner.At(10.5f)->words, 0.5f));
	KT1_CHECK(Near(banner.At(11.5f)->words, 1.0f));
	KT1_CHECK(Near(banner.At(12.2f)->words, 0.5f));                                          // 0.2 s before the shrink
	KT1_CHECK(Near(banner.At(12.6f)->back, 0.5f) && Near(banner.At(12.6f)->words, 0.0f));
	KT1_CHECK(!banner.At(12.81f));
	KT1_CHECK(banner.Show({"Title", "Line", "", false}, false, 20.0f));
	KT1_CHECK(banner.At(23.5f).has_value() && !banner.At(23.61f));
}

KT1_CASE("BANNER-REPLACE-SKIP", "PNG-035: a new banner replaces the last; over the end card only a result shows") {
	Banner banner;
	KT1_CHECK(banner.Show({"One", "", "", false}, false, 0.0f));
	KT1_CHECK(banner.Show({"Two", "", "", false}, false, 1.0f));
	KT1_CHECK(banner.Current()->title == "Two" && banner.Shown() == 2 && Near(banner.At(1.2f)->back, 0.5f));
	KT1_CHECK(!banner.Show({"Three", "", "", false}, true, 1.5f));
	KT1_CHECK(banner.Current()->title == "Two" && banner.Shown() == 2);
	KT1_CHECK(banner.Show({"Victory", "", MENU, true}, true, 2.0f) && banner.Current()->title == "Victory");
}

KT1_CASE("BANNER-PATH", "PNG-035: the box runs from the control to the banner's place; the words are escaped") {
	const Box mid = Between({0, 0, 10, 20}, {100, 200, 30, 40}, 0.5f);
	KT1_CHECK(Near(mid.x, 50) && Near(mid.y, 100) && Near(mid.width, 20) && Near(mid.height, 30));
	const std::string page = Markup({"<A>", "b\nc", "", false});
	KT1_CHECK(page.find("&lt;A") != std::string::npos && page.find("b<br/>c") != std::string::npos);
	KT1_CHECK(Markup({"A", "", "", false}).find("bn-text") == std::string::npos);
}

KT1_CASE("BANNER-DEFEAT", "PNG-037: another army's defeat at its score row, mine at the menu button, a recall said as such") {
	const auto other = Defeat("Ann", 3, false, false, false);
	KT1_CHECK(other.title == "Ann has been defeated" && other.goal == "sb-t3" && !other.result);
	const auto mine = Defeat("Me", 0, true, false, true);
	KT1_CHECK(mine.title == "You have been defeated" && mine.goal == MENU && mine.result);
	const auto left = Defeat("Ann", 3, false, true, false);
	KT1_CHECK(left.title == "Ann's team has recalled" && left.goal == RELATIONS);
}

KT1_CASE("BANNER-END", "PNG-037: victory, draw, defeat, another's win and the game or replay end") {
	Ending e;
	e.played = true;
	e.army = 0;
	e.won = true;
	e.winners = {{0, "Me"}};
	KT1_CHECK(End(e).title == "Victory" && End(e).goal == MENU && End(e).result);
	e.won = false;
	e.draw = true;
	e.winners.clear();
	KT1_CHECK(End(e).title == "The match is a draw");
	e.draw = false;
	e.winners = {{2, "Bo"}};
	KT1_CHECK(End(e).title == "You have been defeated");
	e.defeatTold = true;
	KT1_CHECK(End(e).title == "Bo wins" && End(e).text == "Game over" && End(e).goal == "sb-t2");
	Ending watch;
	watch.winners = {{1, "Ann"}, {2, "Bo"}};
	KT1_CHECK(End(watch).title == "Ann and Bo win" && End(watch).goal == "sb-t1");
	watch.replay = true;
	KT1_CHECK(End(watch).title == "Replay over" && End(watch).text == "Ann and Bo win");
	watch.winners.clear();
	KT1_CHECK(End(watch).title == "Replay over" && End(watch).text.empty());
}

KT1_CASE("BANNER-HANDOVER", "PNG-036: the sender is named; a disconnect also says the share rule that follows") {
	KT1_CHECK(R::HandoverOf("share", false, -1) == R::Handover::Full && R::HandoverOf("partial", false, -1) == R::Handover::Partial);
	KT1_CHECK(R::HandoverOf("killer", false, -1) == R::Handover::Killer && R::HandoverOf("defect", false, -1) == R::Handover::Defectors);
	KT1_CHECK(R::HandoverOf("share", true, 900) == R::Handover::DisconnectTemporary && R::HandoverOf("share", true, -1) == R::Handover::Disconnect);
	R::ArmyHanded e;
	e.from = 1;
	e.to = 0;
	const auto full = Handed(e, "Ann");
	KT1_CHECK(full.title == "Full share" && full.text == "Ann's units have been handed to you" && full.goal.empty());
	e.reason = static_cast<uint8_t>(R::Handover::DisconnectTemporary);
	e.After("until_death");
	const auto loan = Handed(e, "Ann");
	KT1_CHECK(loan.text.find("Ann's") != std::string::npos && loan.text.find("recalls") != std::string::npos);
	KT1_CHECK(loan.text.find("\nAfter that: destroyed after delay") != std::string::npos);
	e.reason = static_cast<uint8_t>(R::Handover::Disconnect);
	KT1_CHECK(Handed(e, "Ann").text.find("recalls") == std::string::npos);
}

KT1_CASE("BANNER-DIPLOMACY", "PNG-038: answers go to the army they concern, alliances made and broken to everyone") {
	R::Diplomacy e;
	e.from = 1;
	e.to = 2;
	const auto say = [&](R::Deed kind, int me) {
		e.kind = static_cast<uint8_t>(kind);
		const auto out = Diplomacy(e, me, "Ann", "Bo");
		return out ? out->title : std::string();
	};
	KT1_CHECK(say(R::Deed::Accepted, 2) == "Ann accepts your alliance" && say(R::Deed::Accepted, 3) == "Ann and Bo are now allies");
	KT1_CHECK(say(R::Deed::Broken, 2) == "Ann has broken your alliance" && say(R::Deed::Broken, 1) == "Ann and Bo are no longer allies");
	KT1_CHECK(say(R::Deed::Rejected, 2) == "Ann rejects your alliance" && say(R::Deed::Rejected, 1).empty());
	KT1_CHECK(say(R::Deed::Ignored, 2) == "Ann is ignoring your offers" && say(R::Deed::Ignored, -1).empty());
}
