/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the neighbour-link look of scripts/pm/link.lua: the first tick pulls the plugs in and
// hides the lamps, a change of a side moves its plug and switches its lamp in the Lua's order, the cell beside a side turns with
// the heading, and the saved part reads back the same.

#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/Link.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
}

KT1_CASE("ANM-LINK-01", "the first tick pulls each plug in at once and hides each lamp, n e s w, and nothing more with no neighbour") {
	LinkState s;
	std::vector<LinkCall> c;
	const bool none[N_LINK_SIDE] = {false, false, false, false};
	Link::Tick(s, none, c);
	KT1_CHECK_EQ(c.size(), size_t(8));
	KT1_CHECK(c[0].op == LK_MOVE_NOW && c[0].piece == 0 && c[0].axis == 2 && c[0].dest == 1.28f);
	KT1_CHECK(c[1].op == LK_HIDE && c[1].piece == 4);
	KT1_CHECK(c[2].op == LK_MOVE_NOW && c[2].piece == 1 && c[2].axis == 0 && c[2].dest == -1.28f);
	KT1_CHECK(c[4].piece == 2 && c[4].axis == 2 && c[4].dest == -1.28f);
	KT1_CHECK(c[6].piece == 3 && c[6].axis == 0 && c[6].dest == 1.28f && c[7].piece == 7);
	KT1_CHECK(Link::Mask(s) == "");
	c.clear();
	Link::Tick(s, none, c);
	KT1_CHECK(c.empty());
}

KT1_CASE("ANM-LINK-02", "a side that links moves its plug out to 0 over 0.5 s and shows its lamp; unlinking moves it back and hides") {
	LinkState s;
	std::vector<LinkCall> c;
	const bool none[N_LINK_SIDE] = {false, false, false, false};
	Link::Tick(s, none, c);
	c.clear();
	const bool ne[N_LINK_SIDE] = {true, true, false, false};
	Link::Tick(s, ne, c);
	KT1_CHECK_EQ(c.size(), size_t(4));
	KT1_CHECK(c[0].op == LK_MOVE && c[0].piece == 0 && c[0].dest == 0 && c[0].speed == 1.28f / 0.5f);
	KT1_CHECK(c[1].op == LK_SHOW && c[1].piece == 4);
	KT1_CHECK(c[2].op == LK_MOVE && c[2].piece == 1 && c[3].op == LK_SHOW && c[3].piece == 5);
	KT1_CHECK(Link::Mask(s) == "NE" && s.on[0] && s.on[1] && !s.on[2]);
	c.clear();
	const bool n[N_LINK_SIDE] = {true, false, false, false};
	Link::Tick(s, n, c);
	KT1_CHECK_EQ(c.size(), size_t(2));
	KT1_CHECK(c[0].op == LK_MOVE && c[0].piece == 1 && c[0].dest == -1.28f && c[1].op == LK_HIDE && c[1].piece == 5);
	KT1_CHECK(Link::Mask(s) == "N");
	const bool all[N_LINK_SIDE] = {true, true, true, true};
	c.clear();
	Link::Tick(s, all, c);
	KT1_CHECK(Link::Mask(s) == "NESW" && c.size() == 6);
}

KT1_CASE("ANM-LINK-03", "the cell beside a side: north is -z, east +x at heading 0; a quarter turn turns them; cell xsize * 8") {
	const float cell = Link::Cell(2);
	KT1_CHECK_EQ(cell, 16.0f);
	KT1_CHECK_EQ(Link::Radius(cell), 16.0f * 0.3f);
	float wx = 0, wz = 0;
	Link::Offset(0, 1, 0, cell, wx, wz); KT1_CHECK(wx == 0 && wz == -16);   // n
	Link::Offset(1, 1, 0, cell, wx, wz); KT1_CHECK(wx == 16 && wz == 0);    // e
	Link::Offset(2, 1, 0, cell, wx, wz); KT1_CHECK(wx == 0 && wz == 16);    // s
	Link::Offset(3, 1, 0, cell, wx, wz); KT1_CHECK(wx == -16 && wz == 0);   // w
	// heading +90 degrees (c 0, sn 1): the Lua's wx = (dx c + dz sn) cell, wz = (-dx sn + dz c) cell
	Link::Offset(0, 0, 1, cell, wx, wz); KT1_CHECK(wx == -16 && wz == 0);
	Link::Offset(1, 0, 1, cell, wx, wz); KT1_CHECK(wx == 0 && wz == -16);
}

KT1_CASE("ANM-LINK-04", "a link look in the saved part reads back the same; version 2 has none") {
	Saved a;
	LinkSaved m;
	m.pieces[0] = 4; m.pieces[7] = 11; m.cell = 16;
	std::vector<LinkCall> c;
	const bool ns[N_LINK_SIDE] = {true, false, true, false};
	Link::Tick(m.s, ns, c);
	a.linkIds = {5, 40};
	a.links = {m, LinkSaved()};
	KT1::Core::Registry::Writer w;
	Save(a, w);
	KT1::Core::Registry::Reader rd(w.Bytes());
	Saved b;
	KT1_CHECK(Load(b, rd, 100, SAVE_VERSION) && rd.AtEnd());
	KT1_CHECK(b.linkIds == a.linkIds && b.links.size() == 2);
	KT1_CHECK(b.links[0].pieces[0] == 4 && b.links[0].pieces[7] == 11 && b.links[0].pieces[1] == -1 && b.links[0].cell == 16);
	KT1_CHECK(b.links[0].s.started && b.links[0].s.on[0] && !b.links[0].s.on[1] && b.links[0].s.on[2] && !b.links[1].s.started);
	KT1::Core::Registry::Writer w2;
	Save(b, w2);
	KT1_CHECK(w2.Bytes() == w.Bytes());
	Saved none;   // version 2: the bytes end after the radar looks
	KT1::Core::Registry::Writer w1;
	Save(none, w1);
	const std::string v2 = w1.Bytes().substr(0, w1.Bytes().size() - 16);   // without the link, stage, function and work counts
	KT1::Core::Registry::Reader r2(v2);
	Saved c2;
	KT1_CHECK(Load(c2, r2, 100, 2) && r2.AtEnd() && c2.linkIds.empty());
}

KT1_CASE("ANM-LINK-BIND", "native binding translates model indices to script slots and skips unmapped pieces") {
	LinkSaved m;
	const int32_t scriptSlots[] = {4, 7, 1, 6, 5, 2, -1, -1};
	const auto scriptSlot = [&scriptSlots](int32_t index) { return scriptSlots[index]; };
	Link::BindPiece(m, "base", 0, scriptSlot);
	Link::BindPiece(m, "spin1", 1, scriptSlot);
	for (const int32_t index : m.pieces) KT1_CHECK_EQ(index, -1);   // a model can omit every link piece
	Link::BindPiece(m, "conn_n", 1, scriptSlot);
	Link::BindPiece(m, "lamp_e", 2, scriptSlot);
	Link::BindPiece(m, "conn_n", 3, scriptSlot);  // later duplicates overwrite in GetUnitPieceMap
	Link::BindPiece(m, "CONN_S", 4, scriptSlot);  // keys in the Lua piece map are case-sensitive
	Link::BindPiece(m, "lamp_w", 5, scriptSlot);
	Link::BindPiece(m, "conn_e", 6, scriptSlot);  // piece exists in the model but has no script slot
	KT1_CHECK(m.pieces[0] == 6 && m.pieces[1] == -1 && m.pieces[2] == -1 && m.pieces[3] == -1);
	KT1_CHECK(m.pieces[4] == -1 && m.pieces[5] == 1 && m.pieces[6] == -1 && m.pieces[7] == 2);
	Link::BindPiece(m, "lamp_w", 7, scriptSlot);  // the winning model piece is unmapped
	KT1_CHECK_EQ(m.pieces[7], -1);
	KT1_CHECK(!m.s.started && Link::Mask(m.s).empty());
	KT1_CHECK_EQ(Link::Cell(0), 0.0f);
	KT1_CHECK_EQ(Link::Cell(1), 8.0f);
	KT1_CHECK_EQ(Link::Cell(2), 16.0f);
	KT1_CHECK_EQ(Link::Cell(6), 48.0f);
}

KT1_CASE("ANM-LINK-EAST", "a model whose east and west plugs have each other's names gets them, and their lamps, changed round") {
	using namespace KT1::Core::UnitAnim;
	LinkSaved m;
	for (int k = 0; k < N_LINK_PIECE; ++k) m.pieces[k] = k + 1;
	Link::EastIsEast(m, 3.1f);
	KT1_CHECK(m.pieces[1] == 2 && m.pieces[3] == 4);
	Link::EastIsEast(m, -3.1f);
	KT1_CHECK(m.pieces[0] == 1 && m.pieces[1] == 4 && m.pieces[2] == 3 && m.pieces[3] == 2 && m.pieces[5] == 8 && m.pieces[7] == 6);
}
