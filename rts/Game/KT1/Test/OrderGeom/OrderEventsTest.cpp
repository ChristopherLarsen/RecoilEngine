/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom OrderEvents and AckMark's lives (hud_orderlines, orderline_geom).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"
#include "Game/KT1/Core/OrderGeom/PlayersOrder.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber CosE(LuaNumber a) { return std::cos(a); }
LuaNumber SinE(LuaNumber a) { return std::sin(a); }
const SegTrig TRIG{CosE, SinE, 3.14159265f};
bool Near(LuaNumber a, LuaNumber b) { return std::fabs(a - b) < 0.001f; }
}

KT1_CASE("HUD-ORDEV-INSERT", "a queued order wrapped in an INSERT at the end is the player's; others leave no mark") {
	KT1_CHECK(Acknowledged(10, {1, 2, 3})->params.size() == 3);
	const auto g = Acknowledged(1, {-1, 10, 0, 5, 6, 7});
	KT1_CHECK(g && g->cmd == 10 && g->params == std::vector<float>({5, 6, 7}));
	KT1_CHECK(!Acknowledged(1, {0, 10, 0, 5, 6, 7}) && !Acknowledged(1, {-1, 39401, 0, 5}) && !Acknowledged(1, {}));
}
KT1_CASE("HUD-ORDEV-BOOK", "one mark per place and moment; a formation's slot orders leave none") {
	AckBook b;
	b.list.push_back({100, 0, 100, 5});
	KT1_CHECK(b.Same(110, 90, 5.04f) && !b.Same(117, 100, 5.0f) && !b.Same(100, 100, 5.06f));
	b.formed = {{7, 5.0f}, {8, 5.0f}, {9, 5.0f}};
	KT1_CHECK(b.Slot(7, 10, 6) && !b.Slot(7, 10, 6));
	KT1_CHECK(!b.Slot(8, 20, 6) && b.Slot(8, 39404, 6));
	KT1_CHECK(!b.Slot(9, 10, 8.5f) && !b.formed.contains(9));
	Ack m{100, 0, 0};
	KT1_CHECK(Direction({{0, 0}, {50, 0}}, m) && Near(m.dx, 1) && Near(m.dz, 0));
	Ack n{0.5f, 0, 0};
	KT1_CHECK(!Direction({{0, 0}}, n) && !Direction({}, n));
}
KT1_CASE("HUD-ORDEV-LIFE", "a mark's life and frame") {
	AckValues v;
	auto& a = v.kinds[static_cast<size_t>(AckKind::Attack)];
	a.set = true; a.gone = 0.5f;
	KT1_CHECK(AckKindOf(20, true, v) == AckKind::Attack && AckKindOf(5, false, v) == AckKind::None && AckKindOf(16, false, v) == AckKind::AMove);
	v.kinds[static_cast<size_t>(AckKind::AttackGround)].set = true;
	KT1_CHECK(AckKindOf(20, true, v) == AckKind::AttackGround && AckKindOf(20, false, v) == AckKind::Attack);
	KT1_CHECK(Near(AckLife(AckKind::Attack, v), 0.5f) && Near(AckLife(AckKind::Guard, v), 0.7f));
	AckFrame f;
	KT1_CHECK(FrameAt(AckKind::Attack, 0.25f, v, f) && Near(f.alpha, 0.5f) && Near(f.scale, 0.9f));
	KT1_CHECK(FrameAt(AckKind::Move, 0.25f, v, f) && Near(f.alpha, 0.75f) && Near(f.scale, 1) && !FrameAt(AckKind::Attack, 0.5f, v, f));
	KT1_CHECK(FrameAt(AckKind::Attack, -1, v, f) && Near(f.alpha, 1));
}
KT1_CASE("HUD-ORDEV-GLYPH", "an icon or a polygon for every kind") {
	KT1_CHECK(GlyphOf(81) == AckGlyph::Unload && GlyphOf(80) == AckGlyph::Unload);
	KT1_CHECK(GlyphOf(90) == AckGlyph::Reclaim && IconOf(AckGlyph::Reclaim)->x == 102 && !IconOf(AckGlyph::Load));
	KT1_CHECK(GlyphOf(12345) == AckGlyph::Generic && PolygonOf(AckGlyph::Generic, TRIG).size() == 4);
	KT1_CHECK(PolygonOf(AckGlyph::Sacrifice, TRIG).size() == 10 && Near(PolygonOf(AckGlyph::Nuke, TRIG)[0][1], 1));
}
KT1_CASE("HUD-ORDEV-ETA", "straight legs: distance over speed; none without speed") {
	const auto e = Eta({{0, 0}, {100, 0}, {300, 0}}, 10);
	KT1_CHECK(e.size() == 2 && std::fabs(e[0] - 10) < 0.05f && std::fabs(e[1] - 30) < 0.05f);
	KT1_CHECK(Eta({{0, 0}, {1, 0}}, 0).empty() && Eta({{0, 0}}, 1).empty());
	const auto builds = Eta({{0, 0}, {100, 0, 7}, {100, 0, 9}, {300, 0}}, 10);
	KT1_CHECK(builds.size() == 3 && Near(builds[0], 10) && Near(builds[1], 17) && Near(builds[2], 46));
}

KT1_CASE("HUD-ORDEV-ETA-REFRESH", "labels follow the queue key, hover and selection immediately and refresh periodically") {
	EtaRefresh r;
	KT1_CHECK(!r.Due(false, 1, -1, 3));
	KT1_CHECK(r.Due(true, 1, -1, 3));
	KT1_CHECK(!r.Due(true, 1, -1, 3));
	KT1_CHECK(!r.Due(true, 1, -1, 3));
	KT1_CHECK(r.Due(true, 1, -1, 3));
	KT1_CHECK(r.Due(true, 1, 0, 3));
	KT1_CHECK(r.Due(true, 2, 0, 3));
	KT1_CHECK(!r.Due(false, 2, 0, 3));
	KT1_CHECK(r.Due(true, 2, 0, 3));
	KT1_CHECK(r.Due(true, 2, -1, 3));
}

KT1_CASE("HUD-ORDEV-TAIL", "Shift preview follows the last visible player step beyond the first 24 orders") {
	struct Cmd { int id, options, x; };
	std::vector<Cmd> queue(24, Cmd{10, 0, 8});
	queue.push_back({ID_STEP, 8, 400});
	queue.push_back({10, 8, 600});  // an internal detour
	queue.push_back({20, 0, -1});  // lost target
	int x = 0;
	KT1_CHECK(LastDestination(queue, [&](const Cmd& c) { if (c.x < 0) return false; x = c.x; return true; }));
	KT1_CHECK_EQ(x, 400);
}

KT1_CASE("HUD-ORDEV-SHOWN", "bounded army reads prefer selected and hovered members and omit internal commands") {
	const auto selected = [](int unit) { return unit == 1 || unit == 4; };
	std::vector<int> units{0, 1, 2, 3, 4, 5};
	LimitArmy(units, 6, 5, selected);
	KT1_CHECK((units == std::vector<int>{0, 1, 2, 3, 4, 5}));
	LimitArmy(units, 3, 5, selected);
	KT1_CHECK((units == std::vector<int>{1, 4, 5}));
	LimitArmy(units, 2, 8, selected);
	KT1_CHECK((units == std::vector<int>{1, 4}));
	KT1_CHECK_EQ(VisibleOrder(ID_STEP, 8), 10);
	KT1_CHECK_EQ(VisibleOrder(10, 8), 0);
	KT1_CHECK_EQ(VisibleOrder(15, 32), 15);
	KT1_CHECK_EQ(VisibleOrder(-4, 32), -4);
}

KT1_CASE("QUEUE-ALLIED-TEAMS", "Shift queue lines read my team first, then allied teams, never enemies") {
	const auto allied = [](int t) { return t == 0 || t == 3; };
	KT1_CHECK(QueueTeams(2, 5, allied) == std::vector<int>({2, 0, 3}));
	KT1_CHECK(QueueTeams(0, 5, allied) == std::vector<int>({0, 3}));
	KT1_CHECK(QueueTeams(-1, 5, allied) == std::vector<int>({0, 3}));
	KT1_CHECK(QueueTeams(1, 0, allied).empty());
}

KT1_CASE("ACK-PLAYER-ONLY", "only a player's order leaves a mark: not a unit sent back to its slot; the pickup and a formation's first slot orders stand for it") {
	KT1_CHECK(LeavesMark(0, 10, false) && LeavesMark(3, 20, false));
	KT1_CHECK(!LeavesMark(-1, 10, false) && !LeavesMark(-1, 16, false));
	KT1_CHECK(LeavesMark(-1, ID_PICKUP, false) && LeavesMark(-1, 10, true));
	FormationCentres book;
	KT1_CHECK(!book.Answering());
	{
		const FormationCentres::Answer outer(book);
		{ const FormationCentres::Answer inner(book); KT1_CHECK(book.Answering()); }
		KT1_CHECK(book.Answering());
	}
	KT1_CHECK(!book.Answering());
}

namespace {
// CCommandAI::GiveCommand's order of things: the rules are asked, which may give another order in its place; then the event
struct Giver {
	std::vector<int> marks = {};
	template <typename Rule> void Give(int player, int cmd, Rule rule) {
		{
			const PlayersOrder answered(player);
			if (!rule()) return;
		}
		if (LeavesMark(PlayersOrder::Giver(player), cmd, PlayersOrder::Clicked())) marks.push_back(cmd);
	}
	template <typename Rule> void Engine(int leader, int cmd, Rule rule) {   // GiveCommand(c): the engine's own, in the leader's name
		const PlayersOrder::Own own;
		Give(leader, cmd, rule);
	}
};
}

KT1_CASE("ACK-REISSUED", "a player's order refused and given again by a rule (a move to its rest point, an attack-move) leaves its mark; a rule's own order given again does not") {
	Giver g;
	const auto yes = [] { return true; };
	const auto again = [&](int cmd) { return [&g, cmd, yes] { g.Give(-1, cmd, yes); return false; }; };
	g.Give(0, 10, again(10));                                                          // a move: goal_cell
	KT1_CHECK(g.marks == std::vector<int>{10});
	g.Give(0, 16, [&] { g.Give(-1, 39404, again(39404)); return false; });             // given again twice
	KT1_CHECK((g.marks == std::vector<int>{10, 39404}));
	KT1_CHECK(!PlayersOrder::Asked());
	g.Give(-1, 10, again(10));                                                         // a unit sent back to its slot
	KT1_CHECK(g.marks.size() == 2);
	g.Give(0, 20, yes);                                                                // accepted as given: one mark
	g.Give(-1, 10, yes);
	KT1_CHECK((g.marks == std::vector<int>{10, 39404, 20}));
}

KT1_CASE("ACK-FACTORY-EXIT", "the orders a factory gives the unit it made carry the leader's number and leave no mark, nor does a rule's answer to them; the player's own do (playtest 1291 item 33)") {
	Giver g;
	bool asked = false;
	const auto yes = [] { return true; };
	g.Engine(0, 10, yes);                                                              // the way out
	g.Engine(0, 10, [&] { asked = PlayersOrder::Asked(); g.Give(-1, 10, yes); return false; });   // given again at its rest point
	KT1_CHECK(g.marks.empty());
	KT1_CHECK(asked && !PlayersOrder::Asked() && !PlayersOrder::Clicked());           // the formation rules read on as before
	g.Give(0, 10, [&] { g.Engine(0, 10, yes); return false; });                        // one that answers a click stands for it
	g.Give(0, 20, yes);
	KT1_CHECK((g.marks == std::vector<int>{10, 20}));
}
