/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudPanels/CameraShare.h"
#include "Game/KT1/Core/HudPanels/Fps.h"
#include "Game/KT1/Core/HudPanels/MapWindow.h"
#include "Game/KT1/Core/HudPanels/Fold.h"
#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Core/HudPanels/Reclaim.h"
#include "Game/KT1/Core/HudPanels/StrategicView.h"
#include "Game/KT1/Core/HudPanels/TeamColours.h"
#include "Game/KT1/Core/HudPanels/Tutorial.h"

using namespace KT1::Core::HudPanels;

KT1_CASE("HUD-PANELS-PING-CUE", "each ping kind has its own cue and a renewed ping is silent") {
	using namespace KT1::Core::HudPanels;
	KT1_CHECK(std::string(PingCue("alert")) == "ui_ping" && std::string(PingCue("launch")) == "ui_ping_attack");
	KT1_CHECK(std::string(PingCue("move")) == "ui_ping_move" && std::string(PingCue("attack")) == "ui_ping_attack");
	KT1_CHECK(std::string(PingCue("marker")) == "ui_ping_marker");
	KT1_CHECK(std::string(PingCue("move", true)).empty() && std::string(PingCue("marker", true)).empty());
	KT1_CHECK(std::string(PingCue("need")) == "ui_ping" && std::string(PingSign("need", 1.0f)) != "" && PingLife("need") == PingLife("alert") && ScoreFlash("need"));
	KT1_CHECK(PingColour("need") != PingColour("alert") && PingColour("need") != PingColour("move"));
}

KT1_CASE("HUD-PANELS-NEED-SIGN", "only the two-colour resource ground sign bypasses the ping tint") {
	const std::array<float, 3> white{1.0f, 1.0f, 1.0f};
	const std::array<float, 3> need{0.55f, 0.75f, 1.0f};
	KT1_CHECK(std::string(PingSign("need", 0.0f)) == "LuaUI/skin/img/ping_need.png");
	KT1_CHECK(std::string(PingSign("need", -1.0f)).empty() && std::string(PingSign("need", PingLife("need"))).empty());
	KT1_CHECK(PingSignColour("need") == white && PingColour("need") == need);
	KT1_CHECK(LaunchMark("launch") && !LaunchMark("attack") && std::string(PingSign("launch", 0.0f)).empty());   // playtest 1290 bug 35: no icon
	for (const char* kind: {"alert", "move", "attack"}) {
		KT1_CHECK(PingSignColour(kind) == PingColour(kind));
		KT1_CHECK(std::string(PingSign(kind, 0.0f)) == std::string("LuaUI/skin/img/ping_") + kind + ".png");
	}
	KT1_CHECK(std::string(PingSign("marker", 0.0f)).empty());
}

KT1_CASE("HUD-PANELS-FPS", "the graph's top, the newest bar on the right, the least and the mean") {
	KT1_CHECK(FpsTop({}) == 60.0f && FpsTop({60}) == 60.0f && FpsTop({61}) == 90.0f && FpsTop({144}) == 150.0f);
	KT1_CHECK(FpsBars({30, 60}, 4, 60) == std::vector<int>({0, 0, 30, 60}) && FpsBars({10, 20, 30, 60}, 2, 60) == std::vector<int>({30, 60}));
	const auto r = LeastAndMean({10, 20, 60});
	KT1_CHECK(r && r->first == 10.0f && r->second == 30.0f && !LeastAndMean({}));
}
KT1_CASE("HUD-PANELS-CURSOR-FOLD", "the orders fold away from the cursor by the open panel's place; in use, near or not wanted they stay open") {
	constexpr float NEAR = 80.0f;
	const Bounds open{0, 900, 300, 1034}, rim{0, 1016, 300, 1034};
	CursorFold f;
	KT1_CHECK(!f.Step(true, false, 900, 500, NEAR));                                // not measured yet
	f.Measure(open);
	KT1_CHECK(!f.Step(false, false, 900, 500, NEAR) && !f.Step(true, true, 900, 500, NEAR) && f.Step(true, false, 900, 500, NEAR));
	f.Measure(rim);                                                                 // the rim's place is not the panel's
	KT1_CHECK(!f.Step(true, false, 100, 830, NEAR));                                // near the open panel, far from the rim
	f.Measure(rim);                                                                 // opened a moment ago: still the rim's size
	KT1_CHECK(!f.Step(true, false, 100, 830, NEAR) && f.Step(true, false, 100, 810, NEAR));
	f.Forget();
	KT1_CHECK(!f.Step(true, false, 900, 500, NEAR));
}

KT1_CASE("HUD-PANELS-QUIET", "the distance from a panel: none inside, straight and diagonal outside") {
	const Bounds b{10, 10, 30, 20};
	KT1_CHECK(Distance(15, 15, b) == 0.0f && Distance(0, 15, b) == 10.0f && Distance(33, 24, b) == 5.0f);
}
KT1_CASE("HUD-PANELS-WINDOW", "saved positions survive a smaller view and a right column anchored to the new edge") {
	const auto chat = WindowPosition(1700, 910, 404, 128, 1280, 720);
	KT1_CHECK(chat.x == 876 && chat.y == 592);
	const auto score = WindowPosition(40, 50, 376, 90, 1280, 720, 888, 16);
	KT1_CHECK(score.x + 888 == 40 && score.y + 16 == 50);
	const auto tall = WindowPosition(-30, 600, 376, 850, 1280, 720, 888, 16);
	KT1_CHECK(tall.x == -888 && tall.y == -16);
}
KT1_CASE("HUD-PANELS-MAPWINDOW", "moved and resized inside the screen, not while expanded") {
	MapWindow w;
	w.Move(10, 10, 1000, 800);
	KT1_CHECK(!w.place);
	w.place = MapWindow::Place{100, 100, 200, 200};
	w.Move(-500, 900, 1000, 800);
	KT1_CHECK(w.place->x == 0 && w.place->y == 600);
	w.Resize(-500, 10, 1000, 800);
	KT1_CHECK(w.place->w == 150 && w.place->h == 210 && w.place->y == 590);
	w.expanded = true;
	w.Move(50, 0, 1000, 800);
	KT1_CHECK(w.place->x == 0);
}
KT1_CASE("HUD-PANELS-MAP-SHOWN", "owner 2026-12-31: the overview map is open from the start; an older profile opens once, then the choice stays") {
	for (const bool away: {true, false}) for (const auto& glass: {std::optional<bool>(), std::optional<bool>(true), std::optional<bool>(false)}) {
		MapWindow w;
		KT1_CHECK(w.LoadClosed(false, glass, away, false) && !w.closed);          // fresh or older: Glass open
		KT1_CHECK(w.LoadClosed(true, glass, away, false) && w.closed == away);    // Bulkhead: the player's own choice
		KT1_CHECK(!w.LoadClosed(false, glass, away, true) && w.closed == glass.value_or(false));   // later: kept
		KT1_CHECK(!w.LoadClosed(true, glass, away, true) && w.closed == away);
	}
}
KT1_CASE("HUD-PANELS-MAP-RESTORE", "18-054: a saved rectangle on a larger display keeps its drag strip reachable") {
	MapWindow w;
	w.place = MapWindow::Place{1400, 870, 480, 320};
	const auto small = w.Shown(1280, 720);      // a smaller window shows it inside, and forgets nothing
	KT1_CHECK(small && small->x == 800 && small->y == 400 && small->w == 480 && w.place->x == 1400 && w.place->y == 870);
	w.Keep(800, 600, 24);
	KT1_CHECK(w.place->x == 320 && w.place->y == 280);
	w.place = MapWindow::Place{-5, -8, 1250, 720};
	w.Keep(800, 600, 24);
	KT1_CHECK(w.place->x == 0 && w.place->y == 24 && w.place->w == 800 && w.place->h == 576);
	w.Keep(0, 0, 24);
	KT1_CHECK(w.place->w == 800 && w.place->h == 576);
	w.Keep(120, 110, 24);
	KT1_CHECK(w.place->x == 0 && w.place->y == 24 && w.place->w == 120 && w.place->h == 86);
}
KT1_CASE("HUD-PANELS-MAP-CUE", "18-055: only a real change of visibility while the HUD is shown requests a cue") {
	MapWindow w;
	KT1_CHECK(!w.SetClosed(true, true) && !w.closed);
	KT1_CHECK(w.SetClosed(true, false) && w.closed);
	KT1_CHECK(!w.SetClosed(true, false) && !w.SetClosed(false, true) && w.closed);
	KT1_CHECK(w.SetClosed(false, false) && !w.closed);
}
KT1_CASE("HUD-PANELS-PING-BUTTON", "18-062: one target, right-click consumes the cancel, no input stolen when unavailable") {
	PingButton button;
	button.Toggle("alert", false);
	KT1_CHECK(!button.Press(1, true));
	button.Toggle("alert", true);
	button.Toggle("move", true);
	KT1_CHECK(!button.Press(2, true) && button.Armed());
	KT1_CHECK(button.Press(1, true) == "move" && !button.Press(1, true));
	button.Toggle("attack", true);
	KT1_CHECK(button.Press(3, true) == "" && !button.Press(3, true));
	button.Toggle("marker", true);
	button.Toggle("marker", true);
	KT1_CHECK(!button.Press(1, true));
	button.Toggle("marker", true);
	KT1_CHECK(!button.Press(1, false) && !button.Armed());
	button.Toggle("marker", true);
	button.Cancel();
	KT1_CHECK(!button.Press(1, true));
}
KT1_CASE("HUD-PANELS-TEAM-COLOURS", "18-063: self precedes alliance, palette changes and role overrides take effect in relation mode") {
	KT1_CHECK(TeamRole(2, 2, true) == "self" && TeamRole(1, 2, false) == "enemy");
	KT1_CHECK(TeamRole(1, 2, true) == "ally" && TeamRole(1, 1, true) == "self");
	const TeamRgb first{0.2f, 0.5f, 0.7f}, changed{0.8f, 0.1f, 0.3f}, white{0.95f, 0.95f, 0.95f}, blue{0.25f, 0.5f, 0.95f};
	KT1_CHECK(RoleColour(first, "default", "palette") == first && RoleColour(changed, "default", "palette") == changed);
	KT1_CHECK(NextChoice("", false) == "green" && NextChoice("default", true) == "white");
	KT1_CHECK(NextChoice("white", false) == "default" && NextChoice("blue", true) == "green");
	KT1_CHECK(RoleColour(first, "default", "blue") == blue && RoleColour(changed, "white", "blue") == white);
}
KT1_CASE("HUD-PANELS-ROLE-SLOTS", "20-093: civilian armies share neutral, allies and enemies count separately after diplomacy changes") {
	RoleSlots slots;
	KT1_CHECK(TeamRole(2, 2, true, true) == "self");
	KT1_CHECK(TeamRole(1, 2, true, true) == "neutral" && TeamRole(1, 2, false, true) == "neutral");
	KT1_CHECK(slots.Next("self") == 0 && slots.Next("ally") == 1 && slots.Next("neutral") == 0);
	KT1_CHECK(slots.Next("enemy") == 1 && slots.Next("ally") == 2 && slots.Next("enemy") == 2);
	slots = {};
	KT1_CHECK(slots.Next(TeamRole(0, 2, false)) == 1 && slots.Next(TeamRole(1, 2, false)) == 2);
	KT1_CHECK(RoleKey("neutral") == "relcol_neutral" && RoleKey("ally", 2) == "relcol_ally2");
	KT1_CHECK(RoleKey("enemy", 2) != RoleKey("enemy", 1) && RoleKey("enemy") != RoleKey("enemy", 1));
	const TeamRgb palette{0.1f, 0.4f, 0.7f};
	KT1_CHECK(RoleColour(palette, "blue", "green", "red") == RoleColour(palette, "red", "palette"));
	KT1_CHECK(RoleColour(palette, "blue", "green", "default") == RoleColour(palette, "blue", "palette"));
	KT1_CHECK(RoleColour(palette, "default", "green", "default") == RoleColour(palette, "green", "palette"));
	KT1_CHECK(RoleColour(palette, "default", "palette", "default") == palette);
}
KT1_CASE("HUD-PANELS-PING-ROUTING", "18-088/091/092: only allied pings, a timed overview pulse and short drags without deletion") {
	KT1_CHECK(!ScreenPing(40, 10, 110) && ScreenPing(41, 10, 110));
	KT1_CHECK(!ScreenPing(20, 10, 10));
	KT1_CHECK(ReceivesPing(false, false, true, false, false));
	KT1_CHECK(ReceivesPing(false, false, false, true, true));
	KT1_CHECK(!ReceivesPing(false, false, false, true, false) && !ReceivesPing(false, false, false, false, true));
	KT1_CHECK(!ReceivesPing(true, false, true, true, true) && ReceivesPing(true, true, false, true, true));
	KT1_CHECK(!ReceivesPing(true, true, false, false, false));
	KT1_CHECK(ReceivesPing(false, false, false, true, true, true));
	KT1_CHECK(!ReceivesPing(false, false, false, true, false, true));
	KT1_CHECK(!ReceivesPing(true, true, false, true, true, true));
	KT1_CHECK(!ReceivesPing(false, true, true, true, true, true));
	KT1_CHECK(MarkerClick(0, 0) && MarkerClick(2, -2) && !MarkerClick(6, 0) && !MarkerClick(-12, 9));
	KT1_CHECK(PingLife("alert") == 6.0f && PingLife("attack") == 6.0f && PingLife("marker") == 5.0f && PingLife("launch") == 10.0f);
	KT1_CHECK(PingColour("move")[2] == 1.0f && PingColour("attack")[0] == 1.0f && PingColour("attack")[2] < 0.2f);
	KT1_CHECK(PingColour("alert") == PingColour("marker") && PingColour("alert")[1] > 0.8f && PingColour("alert")[2] < 0.2f);
	KT1_CHECK(ScoreFlash("alert") && ScoreFlash("launch") && !ScoreFlash("marker"));
	KT1_CHECK(ScoreFlashOn(0.0f) && ScoreFlashOn(0.25f) && !ScoreFlashOn(0.5f) && ScoreFlashOn(0.9f) && !ScoreFlashOn(SCORE_FLASH_S) && !ScoreFlashOn(-1.0f));
}
KT1_CASE("HUD-PANELS-PING-FULLVIEW", "DS-000214: a replay's full view follows no army and shows no pings or markers") {
	KT1_CHECK(!ReceivesPing(true, true, true, true, true, false, true) && !ReceivesPing(true, true, false, true, true, false, true));
	KT1_CHECK(ReceivesPing(true, true, true, false, false, false, false));
	KT1_CHECK(ReceivesPing(false, false, true, false, false, false, true));   // a player's own, whatever the view
	KT1_CHECK(PingFocus(2, true, true) == -1 && PingFocus(2, true, false) == 2 && PingFocus(2, false, true) == 2);
}
KT1_CASE("HUD-PANELS-PINGS", "one ping a place, at most 24, the oldest first out; the arrow at the edge, turned behind the camera") {
	std::vector<EdgePing> list;
	for (int i = 0; i < 100; ++i) AddEdgePing(list, {500, 0, 500, i * 0.05f, {}});
	KT1_CHECK(list.size() == 1 && list[0].at > 4.9f);
	for (int i = 1; i <= 200; ++i) AddEdgePing(list, {i * 1000.0f, 0, 0, 6.0f, {}});
	KT1_CHECK(list.size() == 24 && list.front().x == 177000.0f && list.back().x == 200000.0f);
	const auto right = AtEdge(2000, 300, false, 800, 600, 28), behind = AtEdge(2000, 300, true, 800, 600, 28);
	KT1_CHECK(right.x == 772.0f && right.y == 300.0f && right.angle == 0.0f && behind.x == 28.0f);
	KT1_CHECK(TextPx(11, 1, "normal") == 12.0f && TextPx(20, 1, "large") == 23.0f && TextPx(20, 2, "larger") == 52.0f && ReclaimFont(1e9f, 10.0f) == 30.0f);
}
KT1_CASE("HUD-PANELS-MARKER-EDGE", "a moved or deleted marker updates only its own indicator, preserving expiry") {
	std::vector<EdgePing> list;
	ChangeEdgeMarker(list, "add", {100, 0, 200, 3, "a", 1, 4});
	ChangeEdgeMarker(list, "add", {100, 0, 200, 3, "b", 2, 4});
	AddEdgePing(list, {100, 0, 200, 3, "alert", 1});
	ChangeEdgeMarker(list, "move", {900, 0, 200, 5, "changed", 1, 4});
	KT1_CHECK(list.size() == 3 && list[0].x == 900 && list[0].at == 3 && list[1].x == 100);
	ChangeEdgeMarker(list, "del", {0, 0, 0, 6, "", 1, 4});
	ChangeEdgeMarker(list, "renew", {900, 0, 200, 7, "changed", 1, 4});
	KT1_CHECK(list.size() == 2 && list[0].team == 2 && list[1].label == "alert");
	const auto right = AtEdge(2000, 300, false, 800, 600, 28);
	const auto inset = ClearPanels(right, 800, 600, 28, {{620, 270, 60, 80}, {700, 250, 100, 100}});
	KT1_CHECK(inset.x == 592 && inset.y == 300 && inset.angle == right.angle);
	KT1_CHECK(AtEdge(400, 300, true, 800, 600, 28).y == 28);
}
KT1_CASE("HUD-PANELS-RECLAIM", "18-094/097: toggle, Ctrl+Shift or armed Reclaim, with value, text and interface scaling") {
	KT1_CHECK(!ReclaimRequested(false, false, false, false));
	KT1_CHECK(!ReclaimRequested(false, true, false, false) && !ReclaimRequested(false, false, true, false));
	KT1_CHECK(ReclaimRequested(false, true, true, false));
	KT1_CHECK(ReclaimRequested(true, false, false, false) && ReclaimRequested(false, false, false, true));
	const float small = ReclaimFont(10, 10), large = ReclaimFont(40000, 10);
	KT1_CHECK(TextPx(small, 1, "normal") < TextPx(large, 1, "normal"));
	KT1_CHECK(TextPx(large, 1, "larger") > TextPx(large, 1, "large") && TextPx(large, 2, "normal") > TextPx(large, 1, "larger"));
}
KT1_CASE("HUD-PANELS-RECLAIM-CLIP", "18-095/096: map, playable rectangle and lifted screen anchor all restrict eligibility") {
	const float whole[4]{}, part[4]{100, 200, 300, 400}, oversized[4]{-10, -10, 600, 600};
	KT1_CHECK(InReclaimArea(0, 500, 500, 500, whole) && !InReclaimArea(0, 501, 500, 500, whole));
	KT1_CHECK(InReclaimArea(100, 400, 500, 500, part) && !InReclaimArea(99, 400, 500, 500, part));
	KT1_CHECK(!InReclaimArea(-1, 200, 500, 500, oversized) && !InReclaimArea(200, 501, 500, 500, oversized));
	KT1_CHECK(ReclaimAnchorVisible(0, 599, 0.5f, 800, 600) && !ReclaimAnchorVisible(0, 600, 0.5f, 800, 600));
	KT1_CHECK(!ReclaimAnchorVisible(-1, 20, 0.5f, 800, 600) && !ReclaimAnchorVisible(1, 20, 1, 800, 600));
}
KT1_CASE("HUD-PANELS-RECLAIM-BATCH", "18-093/096: weighted centre, inclusive merge distance, stable equal seeds and cap after summing") {
	std::vector<ReclaimLabel> labels{{6, 8, 10}, {0, 0, 30}, {30, 0, 35}};
	BatchReclaim(labels, 10);
	KT1_CHECK(labels.size() == 2 && labels[0].metal == 40 && labels[0].x == 1.5f && labels[0].y == 2 && labels[1].metal == 35);
	labels = {{5, 5, 10}, {5, 5, 10}};
	BatchReclaim(labels, 0);
	KT1_CHECK(labels.size() == 2);
	labels = {{20, 0, 20}, {0, 0, 20}, {10, 0, 10}};
	BatchReclaim(labels, 10);
	KT1_CHECK(labels.size() == 2 && labels[0].x < 5 && labels[0].metal == 30 && labels[1].x == 20);
	labels.clear();
	for (int i = 1; i <= 1000; ++i) labels.push_back({3.0f * i, 0, 15});
	labels.push_back({0, 0, 10});
	labels.push_back({1, 0, 10});
	BatchReclaim(labels, 1);
	KT1_CHECK(labels.size() == 1000 && labels[0].metal == 20 && labels[0].x == 0.5f);
}
KT1_CASE("RND-003-K", "of 1530 labelled props in view the largest by metal keep a label: 790 at the case's cap, 1000 at ours") {
	KT1_CHECK_EQ(RECLAIM_LABELS, std::size_t(1000));   // PARITY: reclaim.lua 38
	constexpr int PROPS = 1530, STEP = 7;              // 7 and 1530 share no factor: every metal value 1..1530 once, unsorted
	std::vector<ReclaimLabel> props;
	for (int i = 0; i < PROPS; ++i) props.push_back({40.0f * (i % 45), 40.0f * (i / 45), 1.0f + (i * STEP) % PROPS});
	for (const std::size_t most: {std::size_t(790), RECLAIM_LABELS}) {
		for (const float reach: {0.0f, 14.0f}) {   // the props stand farther apart than the merge distance
			auto labels = props;
			BatchReclaim(labels, reach, most);
			KT1_CHECK_EQ(labels.size(), most);
			for (std::size_t i = 0; i < labels.size(); ++i) KT1_CHECK(labels[i].metal == static_cast<float>(PROPS - i));
		}
	}
	props.resize(900);
	BatchReclaim(props, 0.0f);
	KT1_CHECK_EQ(props.size(), std::size_t(900));      // fewer than the cap: all of them
}
KT1_CASE("HUD-PANELS-RECLAIM-CELLS", "18-093: large views keep moving centroids indexed and prefer the earliest matching seed") {
	std::vector<ReclaimLabel> small{
		{9, 5, 40}, {15, 5, 30}, {21, 5, 20},          // after the first merge the next point is two cells from the seed
		{39, 39, 50}, {45, 45, 20}, {50, 42, 15},      // the centre crosses both cell boundaries
		{90, 5, 37}, {75, 5, 32}, {82, 5, 20},         // cell 7 is visited before 9, but the seed at 90 wins
	};
	auto large = small;
	for (int i = 0; i < 200; ++i) large.push_back({200.0f + 11.0f * i, 100, 10});
	BatchReclaim(small, 10);
	BatchReclaim(large, 10);
	KT1_CHECK(small.size() == 4 && small[0].metal == 90 && small[1].metal == 85 && small[2].metal == 57 && small[3].metal == 32);
	KT1_CHECK(large.size() == small.size() + 200);
	for (std::size_t i = 0; i < small.size() && i < large.size(); ++i)
		KT1_CHECK(large[i].metal == small[i].metal && large[i].x == small[i].x && large[i].y == small[i].y);
}
KT1_CASE("HUD-PANELS-CURSOR-SHARE", "24-081/082: live observers follow the selected army and ignore off-map or malformed samples") {
	KT1_CHECK(CanFollow(true, false, true, 2, 3) && CanFollow(true, false, false, 2, 2));
	KT1_CHECK(!CanFollow(true, true, true, 2, 3) && !CanFollow(false, false, true, 2, 3));
	KT1_CHECK(!CanFollow(true, false, false, 2, 3));
	const auto cursor = ParseCursor("kt1cur:34:999", 2, 1000, 1000, 4);
	KT1_CHECK(cursor && cursor->player == 2 && cursor->cx == 34 && cursor->cz == 999 && cursor->at == 4);
	for (const auto* bad: {"kt1cur:1:1000", "kt1cur:-1:2", "kt1cur:1:2:3", "kt1cur:1:2abc", "kt1cur::0"})
		KT1_CHECK(!ParseCursor(bad, 2, 1000, 1000, 4));
}
KT1_CASE("HUD-PANELS-CAMSHARE", "camera sends due when moved and as a heartbeat, unseen cameras drop, the drawn focus glides, off-view points are outside, the message round-trips") {
	KT1_CHECK(!Due(0.20f, 0.0f, true) && Due(0.21f, 0.0f, true));
	KT1_CHECK(!Due(2.04f, 0.0f, false) && Due(2.05f, 0.0f, false));
	KT1_CHECK(Live(3.04f, 0.0f) && !Live(3.06f, 0.0f));
	const auto stepped = StepToward(10, 20, 110, 220);
	KT1_CHECK(stepped.first > 20.99f && stepped.first < 21.01f && stepped.second > 41.99f && stepped.second < 42.01f);
	CamView drawn{1, 110.0f, 220.0f, 850.0f, 0.0f, 10.0f, 20.0f};
	StepToward(drawn);
	KT1_CHECK(drawn.cx > 20.99f && drawn.cx < 21.01f && drawn.cz > 41.99f && drawn.cz < 42.01f);
	KT1_CHECK(!Outside(400, 300, 0, 800, 600) && Outside(900, 300, 0, 800, 600) && Outside(400, 300, 1.5f, 800, 600));
	const auto parsed = ParseCam(FormatCam(1200, 3400, 850));
	KT1_CHECK(parsed && parsed->x == 1200 && parsed->z == 3400 && parsed->dist == 850);
	KT1_CHECK(!ParseCam("kt1cam:1:2") && !ParseCam("kt1cur:1:2:3") && !ParseCam("kt1cam:a:b:c"));
	KT1_CHECK(CAM_SEND_EVERY == 0.21f && CAM_HEARTBEAT == 2.05f && CAM_LIVE_FOR == 3.05f && CAM_SMOOTH == 0.11f && CAM_LABEL_LIFT == 30.5f && CAM_LABEL_FONT == 12.5f && CAM_EDGE_MARGIN == 28.5f && CAM_ARROW_TIP == 16.5f && CAM_CLICK_REACH == 20.5f && CAM_GLIDE == 0.31f && CAM_MAP_RING == 150.5f);
}
KT1_CASE("HUD-PANELS-TUTORIAL", "keys in the words, lines of a width, overlapping places") {
	KT1_CHECK(KeyWords("shift+f1") == "Shift+F1");
	KT1_CHECK(FillKeys("Press {key:fight} now {key:", [](const std::string& id) { return "<" + id + ">"; }) == "Press <fight> now {key:");
	const auto lines = WrapWords("one two  three", 7, [](const std::string& s) { return static_cast<float>(s.size()); });
	KT1_CHECK(lines == std::vector<std::string>({"one two", "three"}));
	KT1_CHECK(Overlap({0, 0, 10, 10}, {9, 9, 5, 5}) && !Overlap({0, 0, 10, 10}, {10, 0, 5, 5}));
}

KT1_CASE("HUD-PING-PARITY", "ping rings use the original's colours (alert yellow, move blue, attack red) and lifetimes") {
	const auto alert = PingColour("alert"), move = PingColour("move"), attack = PingColour("attack"), marker = PingColour("marker");
	KT1_CHECK(alert[0] > 0.9f && alert[1] > 0.7f && alert[2] < 0.4f);
	KT1_CHECK(move[2] > 0.9f && move[0] < 0.5f);
	KT1_CHECK(attack[0] > 0.9f && attack[1] < 0.4f && attack[2] < 0.4f);
	KT1_CHECK(marker[0] == alert[0] && marker[1] == alert[1] && marker[2] == alert[2]);
	KT1_CHECK(PingLife("alert") == 6.0f && PingLife("move") == 6.0f && PingLife("attack") == 6.0f);
	KT1_CHECK(PingLife("marker") == 5.0f && PingLife("launch") == 10.0f);
}

KT1_CASE("HUD-PING-CUES", "each ping kind plays its own cue (overlay-ping-sounds)") {
	KT1_CHECK(std::string(PingCue("move")) == "ui_ping_move" && std::string(PingCue("attack")) == "ui_ping_attack");
	KT1_CHECK(std::string(PingCue("marker")) == "ui_ping_marker");
	KT1_CHECK(std::string(PingCue("alert")) == "ui_ping" && std::string(PingCue("launch")) == "ui_ping_attack");
}

KT1_CASE("HUD-PANELS-FOLD", "UI24: a collapse arrow hides the bar with the close cue and brings it back with the open cue; the arrow points the way the bar goes") {
	KT1::Core::HudPanels::Fold f;
	KT1_CHECK(!f.folded && std::string(f.Arrow(false)) == "&lt;" && std::string(f.Arrow(true)) == "&gt;");
	KT1_CHECK(std::string(f.Toggle()) == "close" && f.folded && std::string(f.Arrow(false)) == "&gt;" && std::string(f.Arrow(true)) == "&lt;");
	KT1_CHECK(std::string(f.Toggle()) == "open" && !f.folded);
	KT1_CHECK(KT1::Core::HudPanels::Fold::SLIDE == 1000.0f);
}

KT1_CASE("HUD-PANELS-FOLD-SLIDE", "UI24: with the interface animations on the bar slides out and back at 1000 px/s and hides once all the way out; off, it jumps (lua.nx2:lua/ui/game/controlgroups.lua:171-214)") {
	using KT1::Core::HudPanels::Fold;
	const auto about = [](float a, float b) { return a > b - 0.01f && a < b + 0.01f; };
	Fold f;
	f.Measure(250.0f);
	KT1_CHECK(f.span == 250.0f && !f.Moving() && !f.Gone() && f.Px(false) == 0.0f);
	f.Toggle();
	KT1_CHECK(!f.Step(0.0f, true) && f.Moving() && !f.Gone());           // the click: the arrow turns, the bar has not moved
	KT1_CHECK(f.Step(0.1f, true) && about(f.Px(false), -100.0f) && about(f.Px(true), 100.0f) && !f.Gone());
	f.Measure(40.0f);
	KT1_CHECK(f.span == 250.0f);                                         // a moving bar keeps its width
	KT1_CHECK(f.Step(0.1f, true) && about(f.Px(false), -200.0f));
	KT1_CHECK(f.Step(0.1f, true) && f.Gone() && !f.Moving() && about(f.Px(false), -250.0f));   // 0.25 s for 250 px, then hidden
	KT1_CHECK(!f.Step(0.1f, true) && f.Gone());
	f.Toggle();
	KT1_CHECK(!f.Gone() && f.Moving() && about(f.Px(false), -250.0f));    // back: shown at once, from all the way out
	KT1_CHECK(f.Step(0.05f, true) && about(f.Px(false), -200.0f));
	f.Toggle();                                                           // a click mid-slide turns it where it is
	KT1_CHECK(f.Step(0.05f, true) && about(f.Px(false), -250.0f) && f.Gone());
	Fold off;
	off.Measure(250.0f);
	off.Toggle();
	KT1_CHECK(off.Step(0.0f, false) && off.Gone() && !off.Moving());     // animations off: hidden at the click
	off.Toggle();
	KT1_CHECK(off.Step(0.0f, false) && !off.Gone() && off.Px(false) == 0.0f);
	Fold unmeasured;
	unmeasured.Toggle();
	KT1_CHECK(unmeasured.Step(0.0f, true) && unmeasured.Gone());          // no width yet: it jumps
}

KT1_CASE("HUD-PING-ORIGINAL", "UI17: rings in pairs every 1.2 s for the life in cycles, an arrow a ping by kind, the 6.4 s score flash, the nuke ping red with the attack cue, the original's marker gestures (lua.nx2:lua/ui/controls/worldview.lua:1032-1186)") {
	KT1_CHECK(PingShown("alert") > 7.19f && PingShown("alert") < 7.21f && PingShown("launch") > 11.99f && PingShown("launch") < 12.01f);
	const auto start = PingRings(0.0f, 7.2f), both = PingRings(0.5f, 7.2f), late = PingRings(1.1f, 7.2f), next = PingRings(1.3f, 7.2f);
	KT1_CHECK(start.size() == 1 && start[0].reach == 0.0f && start[0].alpha == 1.0f);
	KT1_CHECK(both.size() == 2 && both[0].reach > both[1].reach && both[0].reach == 0.125f && both[0].alpha == 0.5f);
	KT1_CHECK(late.size() == 1 && late[0].reach > 0.2f && next.size() == 1 && next[0].reach < 0.03f);
	KT1_CHECK(PingRings(7.3f, 7.2f).empty() && PingRings(-0.1f, 7.2f).empty() && RING_REACH == 0.25f);
	KT1_CHECK(SCORE_FLASH_S > 6.39f && SCORE_FLASH_S < 6.41f && SCORE_FLASHES == 8);
	KT1_CHECK(PingColour("launch") == PingColour("attack"));
	std::vector<EdgePing> list;
	AddEdgePing(list, {500, 0, 500, 1, "Ping: alert", 2, -1, "alert"});
	AddEdgePing(list, {510, 0, 500, 2, "Ping: alert", 2, -1, "alert"});
	AddEdgePing(list, {520, 0, 500, 3, "raid", 2});
	AddEdgePing(list, {530, 0, 500, 4, "raid", 2});
	KT1_CHECK(list.size() == 3 && list[0].kind == "alert" && list[1].kind == "alert" && list[2].at == 4);   // pings each, alerts merged
	KT1_CHECK(MarkerDeletes(3, true) && !MarkerDeletes(1, true) && !MarkerDeletes(3, false));
	KT1_CHECK(MarkerDrags(1) && !MarkerDrags(3));
}

KT1_CASE("HUD-PING-SIGNS", "UI17, PNG-007: a sign per kind for the ping's own life, scale 0.2 to 0.6 at 3 rad/s, still with reduced motion, none for a marker (lua.nx2:lua/SimPing.lua:13-31, 92-104)") {
	const auto about = [](float a, float b) { return a > b - 0.01f && a < b + 0.01f; };
	KT1_CHECK(std::string(PingSign("alert", 5.9f)) != "" && std::string(PingSign("alert", 6.1f)).empty());
	KT1_CHECK(std::string(PingSign("marker", 1.0f)).empty() && std::string(PingSign("alert", -1.0f)).empty());
	const std::string signs[] = {PingSign("alert", 1), PingSign("move", 1), PingSign("attack", 1)};
	for (int i = 0; i < 3; ++i) for (int j = 0; j < i; ++j) KT1_CHECK(signs[i] != signs[j]);
	KT1_CHECK(about(SignHalf(0.0f, false), 4.52f) && about(SignHalf(0.5236f, false), 6.78f) && about(SignHalf(1.5708f, false), 2.26f));
	KT1_CHECK(about(SignHalf(0.5236f, true), 4.52f));
}

KT1_CASE("HUD-RECLAIM-ICON", "UI16, PNG-058: the icon at the left of a 25 px label centred on the place, the number 16 px in (lua.nx2:lua/ui/game/reclaim.lua WorldLabel)") {
	KT1_CHECK(RECLAIM_ICON == 14.0f && RECLAIM_LEFT == -12.5f && RECLAIM_TEXT == 3.5f && RECLAIM_DOWN == 1.0f);
}

KT1_CASE("HUD-RECLAIM-ORIGINAL", "UI16: the original's label size by the root of mass and the scale option, merging only past the batching distance within 0.02 of it at the weighted centre, green to red by value (lua.nx2:lua/ui/game/reclaim.lua)") {
	KT1_CHECK(ReclaimFont(5, 10) == 10.0f && ReclaimFont(1010, 10) == 11.0f && ReclaimFont(10010, 10) == 15.0f && ReclaimFont(1e9f, 10) == 30.0f);
	KT1_CHECK(ReclaimFont(10010, 0) == 10.0f && ReclaimFont(10010, 100) == 30.0f);
	KT1_CHECK(ReclaimReach(1000, 1200, true) == 0.0f && ReclaimReach(1200, 1200, true) == 24.0f && ReclaimReach(5000, 1200, false) == 0.0f);
	std::vector<ReclaimLabel> pieces{{0, 0, 30}, {10, 0, 10}, {500, 0, 5}};
	BatchReclaim(pieces, 24.0f);
	KT1_CHECK(pieces.size() == 2 && pieces[0].metal == 40.0f && pieces[0].x == 2.5f && pieces[0].largest == 30.0f && pieces[1].largest == 0.0f);
	const auto faded = ReclaimColour(10, 0), low = ReclaimColour(20, 0), high = ReclaimColour(1e6f, 0), mixed = ReclaimColour(1e6f, 1e5f);
	KT1_CHECK(faded[3] == 0.5f && low[3] == 1.0f && low[1] == 1.0f && low[0] < 0.9f);   // green
	KT1_CHECK(high[0] == 1.0f && high[1] < 0.1f && high[2] < 0.1f);                        // red
	KT1_CHECK(mixed[0] == 1.0f && mixed[1] > high[1] && mixed[2] > high[2]);               // a merged heap is paler
}

KT1_CASE("HUD-STRATEGIC-VIEW", "PAN-141: the strategic view window has the original's rows, main view then minimap, no split; unset keys show the options' defaults (lua.nx2:lua/ui/game/multifunction.lua:355-552)") {
	std::string rows;
	for (const auto& r: VIEW_ROWS) rows += std::string(r.group) + "/" + r.label + ";";
	KT1_CHECK(rows == "Main view/Cartographic;Main view/Resources;Overview map/Enabled;Overview map/Resources;Overview map/Hide models;");
	KT1_CHECK(!ViewRowOn(VIEW_ROWS[0], std::nullopt) && ViewRowOn(VIEW_ROWS[0], true));
	KT1_CHECK(ViewRowOn(VIEW_ROWS[1], std::nullopt) && !ViewRowOn(VIEW_ROWS[1], false));
	KT1_CHECK(ViewRowOn(VIEW_ROWS[2], std::nullopt) && !ViewRowOn(VIEW_ROWS[2], true) && ViewRowOn(VIEW_ROWS[2], false));   // minimapHidden
	KT1_CHECK(!ViewRowOn(VIEW_ROWS[3], std::nullopt) && ViewRowOn(VIEW_ROWS[4], std::nullopt));
}
