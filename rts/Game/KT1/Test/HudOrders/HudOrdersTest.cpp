/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/Core/HudKit/Strings.h"
#include "Game/KT1/Core/HudOrders/Grid.h"

using namespace KT1::Core::HudOrders;

namespace {
Cmd Of(int id, int type = 10, std::vector<std::string> params = {}) { return {id, type, false, "name" + std::to_string(id), "", std::move(params)}; }
Input Base() {
	Input in;
	in.customs = Customs({"Alpha"});
	in.mode = [](int) { return Mode{}; };
	in.fire = {"Hold", "Free", "Ground"};
	return in;
}
}

KT1_CASE("HUD-ORDERS-BASIC", "the basic set keeps its places, disabled without its order") {
	auto in = Base();
	in.cmds = {Of(MOVE), Of(FIGHT)};
	in.active = MOVE;
	auto g = Build(in);
	KT1_CHECK(g.slots[0] && !g.slots[0]->cmd && g.slots[1]->cmd && !g.slots[RING1]);   // no mobile unit: no attack-move
	KT1_CHECK(g.rml.find("class=\"obtn armed\" id=\"ob-2\" data-name=\"Move\" data-action=\"move\"") != std::string::npos);
	KT1_CHECK(g.rml.find("id=\"ob-1\" data-name=\"Attack-move\" data-action=\"fight\"><div class=\"tc\"><div class=\"ti ic-fight\" style=\"image-color: #FF5A4D66;\">") != std::string::npos);
	in.mobile = true;
	KT1_CHECK(Build(in).slots[0]->cmd.has_value());
}

KT1_CASE("HUD-ORDERS-RING2", "abilities, then states, known orders first, the repeat mode tile among the states; skipped orders and interceptor launches leave") {
	auto in = Base();
	in.cmds = {Of(39403), Of(MOVE_STATE, TYPE_MODE, {"1", "a", "b"}), Of(CAPTURE), Of(FIRE_STATE, TYPE_MODE), Of(115, TYPE_MODE), Of(TACTICAL), Of(-12),
		Of(39512, TYPE_MODE, {"1", "Off", "On"})};
	in.mode = [](int id) { return id == FIRE_STATE ? Mode{0.0f, false} : Mode{1.0f, false}; };
	const auto g = Build(in);
	const int ids[] = {CAPTURE, 39403, FIRE_STATE, MOVE_STATE, REPEAT, 39512};   // UI-T7: the repeat order is a mode tile
	for (int i = 0; i < 6; ++i) KT1_CHECK(g.slots[RING1 + i] && g.slots[RING1 + i]->cmd->id == ids[i]);
	KT1_CHECK(!g.slots[RING1 + 6]);
	KT1_CHECK(g.rml.find("data-name=\"Hold\" data-action=\"firestate\"><div class=\"tc\"><div class=\"ti ic-holdfire\"") != std::string::npos);
	KT1_CHECK(g.rml.find("sec-state on\" id=\"ob-13\" data-name=\"On\"") != std::string::npos);
}

KT1_CASE("HUD-ORDERS-LAUNCH", "the launch tile shows its missiles as pips and is off without one") {
	auto in = Base();
	in.cmds = {Of(STRATEGIC)};
	in.launch = LaunchOf({{true, false, 7.0f}, {true, true, 3.0f}, {false, false, 2.0f}});
	KT1_CHECK(in.launch && in.launch->count == 7);
	auto g = Build(in);
	size_t pips = 0;
	for (size_t at = 0; (at = g.rml.find("<span", at)) != std::string::npos; ++at) ++pips;
	KT1_CHECK(pips == PIP_CAP && g.rml.find("Launch \xC2\xB7 7") != std::string::npos);
	in.launch = Launch{};
	KT1_CHECK(Build(in).rml.find("obtn r2t sec-unit disabled") != std::string::npos);
	KT1_CHECK(!LaunchOf({{false, false, 2.0f}}));
}

KT1_CASE("HUD-ORDERS-NEXT", "a click cycles a mode order; mixed goes on") {
	const auto c = Of(39512, TYPE_MODE, {"0", "a", "b", "c"});
	KT1_CHECK(NextState(c, {2.0f, false}) == 0.0f && NextState(c, {0.0f, false}) == 1.0f && NextState(c, {2.0f, true}) == 1.0f);
}

KT1_CASE("HUD-ORDERS-AUTODEPLOY", "port 13-093: the transport tile shows the carriers' auto-deploy; a right-click turns all-on off, else on") {
	KT1_CHECK(AutoDeployNext({1.0f, false}) == 0.0f && AutoDeployNext({0.0f, false}) == 1.0f && AutoDeployNext({1.0f, true}) == 1.0f
		&& AutoDeployNext({}) == 1.0f);
	auto in = Base();
	in.cmds = {Of(TRANSPORT)};
	KT1_CHECK(Build(in).rml.find("deploy-") == std::string::npos);   // no carrier selected: no mark
	in.autoDeploy = Mode{1.0f, false};
	KT1_CHECK(Build(in).rml.find("obtn r2t sec-unit deploy-on\"") != std::string::npos);
	in.autoDeploy = Mode{0.0f, true};
	KT1_CHECK(Build(in).rml.find("obtn r2t sec-unit deploy-mixed\"") != std::string::npos);
	in.autoDeploy = Mode{0.0f, false};
	KT1_CHECK(Build(in).rml.find("deploy-") == std::string::npos);
	in.cmds = {Of(MOVE)};
	in.autoDeploy = Mode{1.0f, false};
	KT1_CHECK(Build(in).rml.find("deploy-") == std::string::npos);   // only the transport tile carries it
}

KT1_CASE("HUD-ORDERS-OVERFLOW", "the last mode and transport stay addressable after command changes") {
	auto in = Base();
	in.cmds = {Of(MOVE), Of(-20), Of(0, TYPE_NEXT), Of(0, TYPE_PREV)};
	for (int id = 40000; id < 40030; ++id) in.cmds.push_back(Of(id));
	in.cmds.push_back(Of(TRANSPORT));
	in.cmds.push_back(Of(FIRE_STATE, TYPE_MODE));
	auto g = Build(in);
	KT1_CHECK(g.Size() == RING1 + 32);
	KT1_CHECK(!g.At(-1) && !g.At(g.Size()));
	KT1_CHECK(g.At(g.Size() - 1)->cmd->id == FIRE_STATE);
	KT1_CHECK(g.At(g.Size() - 2)->cmd->id == TRANSPORT);
	in.cmds = {Of(MOVE)};
	g = Build(in);
	KT1_CHECK(!g.At(POSITIONS) && !g.At(RING1) && g.At(1)->cmd->id == MOVE);
}

KT1_CASE("HUD-ORDERS-FIT", "all command and toggle hit boxes fit without overlap across resolutions and UI scales") {
	namespace P = KT1::Core::HudUnitPanel;
	for (int width: {800, 1024, 1280, 1920, 2560}) {
		for (int count: {7, 16, 35, 52, 64}) {
			const auto rows = P::Fit(count, width);
			const auto box = P::Box(rows.columns - P::BASIC);
			KT1_CHECK(box.width <= width && rows.Height() <= 450);
			for (int i = 0; i < count; ++i) {
				const int x = rows.Left(i), y = rows.Top(i);
				KT1_CHECK(x >= 0 && x + 38 <= box.width && y >= 0 && y + 38 <= rows.Height());
				if (i >= rows.columns) {
					const int screen = x + (width - box.width) / 2;
					KT1_CHECK(screen >= 220 && screen + 38 <= width - 304);
				}
				for (int k = 0; k < i; ++k)
					KT1_CHECK(std::abs(x - rows.Left(k)) >= 38 || std::abs(y - rows.Top(k)) >= 38);
			}
		}
	}
}

KT1_CASE("HUD-TEXT-LOOKUP", "language, then English, then the key; plurals and arguments") {
	using namespace KT1::Core::HudKit;
	TextTable en, de;
	en["a"].text = "one {x} {2}";
	en["n"].forms = {{"one", "{n} unit"}, {"other", "{n} units"}};
	de["a"].text = "eins {x}";
	const Strings s("de", de, en, false);
	KT1_CHECK(s.T("a", {{"x", "y"}}) == "eins y" && s.T("zz") == "zz");
	KT1_CHECK(s.T("n", {{"n", "1"}}) == "1 unit" && s.T("n", {{"n", "3"}}) == "3 units");
	KT1_CHECK(Strings("en", {}, en, true).T("a", {{"x", "y"}}) == "one y {2}");
	KT1_CHECK(PluralCategory("ru", 22) == "few" && PluralCategory("ru", 11) == "many" && PluralCategory("pl", 1) == "one" && PluralCategory("fr", 1.5) == "one");
}
