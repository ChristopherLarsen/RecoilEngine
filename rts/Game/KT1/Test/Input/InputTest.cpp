/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudKit/Strings.h"
#include "Game/KT1/Core/HudMarks/ZoomCap.h"
#include "Game/KT1/Core/IconLexicon/IconConfig.h"
#include "Game/KT1/Core/Input/ReticleMesh.h"
#include "Game/KT1/Core/Input/ActionList.h"
#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Core/Input/CameraPan.h"
#include "Game/KT1/Core/Input/Cursor.h"
#include "Game/KT1/Core/Input/Edge.h"
#include "Game/KT1/Core/Input/Formation.h"
#include "Game/KT1/Core/Input/KeptOutline.h"
#include "Game/KT1/Core/Input/MapDrawing.h"
#include "Game/KT1/Core/Input/Minimap.h"
#include "Game/KT1/Core/Input/PressTarget.h"
#include "Game/KT1/Core/Input/PropPick.h"
#include "Game/KT1/Core/Input/GuardDrag.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Core/Input/Ringing.h"
#include "Game/KT1/Rules/Wrecks/WreckNames.h"
#include "Game/KT1/Core/Input/Rings.h"
#include "Game/KT1/Core/Input/Split.h"
#include "Game/KT1/Core/Input/StockDrag.h"
#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/HudMarks/MapLayers.h"
#include "Game/KT1/Core/MinimapTerrain/Cartographic.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::Input;

KT1_CASE("INPUT-LOOK-GATE", "DS-000072: over the spin gate the look key leaves the pointer free, below it the pointer is pinned") {
	KT1::Core::Input::LookPin pin{100, 100};
	KT1_CHECK(!pin.Move(100, 100, true) && !pin.Moved());
	KT1_CHECK(pin.Move(110, 95, true) && pin.dx == 10 && pin.dy == -5 && pin.x == 100 && pin.y == 100);
	KT1_CHECK(!pin.Move(140, 100, false) && pin.Moved() && pin.x == 140 && pin.y == 100);
	KT1_CHECK(!pin.Move(140, 100, true) && !pin.Moved());      // the gate opens: no jump by the way moved over it
	KT1_CHECK(pin.Move(141, 100, true) && pin.dx == 1);
}

KT1_CASE("INPUT-QUEUE-KEY-AT-PRESS", "DS-000006: append or replace is the Shift state at the press, not at the release (FAF)") {
	KT1_CHECK(QueueKeyFromPress(true, true, false));    // Shift at press, let go before release: appends
	KT1_CHECK(!QueueKeyFromPress(true, false, true));   // Shift only at release: replaces
	KT1_CHECK(QueueKeyFromPress(false, false, true));   // no press held (keyboard order): live Shift
}

KT1_CASE("INPUT-COORDINATE-CLICKS", "port 17-074: a double click on a queued attack the selection does not have links the attacks") {
	KT1_CHECK(CoordinateOffered(true, true, false, true));
	KT1_CHECK(!CoordinateOffered(false, true, false, true));    // not an attack
	KT1_CHECK(!CoordinateOffered(true, false, false, true));    // nothing selected
	KT1_CHECK(!CoordinateOffered(true, true, true, true));      // a selected unit has it already
	KT1_CHECK(!CoordinateOffered(true, true, false, false));    // a click there would not attack

	constexpr float GAP = 0.2f, PX = 6.0f;
	CoordinateClicks c;
	KT1_CHECK(!c.Second(3, 1.0f, 50, 50, GAP, PX));             // no first click
	c.First(3, 1.0f, 50, 50);
	KT1_CHECK(c.Second(3, 1.15f, 53, 48, GAP, PX));
	KT1_CHECK(!c.Second(3, 1.2f, 53, 48, GAP, PX));             // the pair is used up
	c.First(3, 2.0f, 50, 50);
	KT1_CHECK(!c.Second(3, 2.5f, 50, 50, GAP, PX));             // too late
	c.First(3, 3.0f, 50, 50);
	KT1_CHECK(!c.Second(1, 3.1f, 50, 50, GAP, PX));             // the other button
	KT1_CHECK(!c.Second(3, 3.15f, 50, 50, GAP, PX));            // and it ended the wait
	c.First(3, 4.0f, 50, 50);
	KT1_CHECK(!c.Second(3, 4.1f, 60, 50, GAP, PX));             // elsewhere
}

KT1_CASE("INPUT-ORDER-HOLD", "17-041: mode replacement and quick Shift releases follow UI-139") {
	OrderHold h;
	KT1_CHECK(!h.Sample(10, true) && !h.Sample(10, false));  // no order
	KT1_CHECK(h.Issued(10, false, false, true));
	KT1_CHECK(!h.Issued(0, true, true, true) && h.Sample(15, false));  // right click before arming
	KT1_CHECK(!h.Issued(10, true, true, true) && !h.Sample(15, false)); // replaced before next poll
	KT1_CHECK(!h.Sample(10, true) && !h.Issued(-5, true, true, true));
	KT1_CHECK(!h.Sample(-5, true) && h.Sample(-5, false)); // replacement queued before next poll
	KT1_CHECK(!h.Sample(-5, false) && !h.queued);
}

KT1_CASE("INPUT-ORDER-SOURCE", "skip escorts and unavailable upgrades in mixed selections") {
	const std::array<int, 4> units{5, 4, 2, 1};
	KT1_CHECK(OrderSource(units, [](int id) { return id <= 2; }) == 2);
	KT1_CHECK(!OrderSource(units, [](int) { return false; }));
}

KT1_CASE("INPUT-AIM-RINGS", "17-068, 17-071: each aimed order has its own ring; a mixed selection shows the largest; map units") {
	const AimRow boat{4, 4, 30, 40, 0}, launcher{0, 2, 0, 0, 0}, gun{6, 0, 0, 0, 0}, heavy{0, 0, 45, 35, 0}, commander{0, 2, 15, 25, 2.5f}, none;
	const auto of = [](AimMode mode, std::initializer_list<AimRow> rows) {
		AimRings rings;
		for (const auto& r: rows) rings.Include(mode, r);
		return rings;
	};
	KT1_CHECK_EQ(of(AimMode::Strategic, {boat, launcher}).inner, 240);
	KT1_CHECK_EQ(of(AimMode::Strategic, {boat, launcher}).outer, 320);
	KT1_CHECK_EQ(of(AimMode::Strategic, {boat, heavy}).inner, 360);     // each ring on its own
	KT1_CHECK_EQ(of(AimMode::Strategic, {boat, heavy}).outer, 320);
	KT1_CHECK_EQ(of(AimMode::Strategic, {launcher, gun}).outer, 0);
	KT1_CHECK_EQ(of(AimMode::Tactical, {launcher, gun, none}).outer, 16);
	KT1_CHECK_EQ(of(AimMode::Tactical, {launcher, boat}).outer, 32);
	KT1_CHECK_EQ(of(AimMode::Tactical, {boat}).inner, 0);
	KT1_CHECK_EQ(of(AimMode::Attack, {launcher, gun, boat}).outer, 48);
	KT1_CHECK_EQ(of(AimMode::Attack, {launcher, commander, none}).outer, 0);
	KT1_CHECK_EQ(of(AimMode::Overcharge, {commander, gun}).outer, 20);
	KT1_CHECK_EQ(of(AimMode::None, {boat}).outer, 0);
}

KT1_CASE("INPUT-AIM-MODE", "worldview.lua:378-405, 565-632: an armed order always has its ring; the option adds the unarmed attack pointer") {
	const AimIds ids{20, 21, 105, 39510, 39511};
	for (const bool option: {false, true}) {
		KT1_CHECK(AimModeOf(20, ids, false, option) == AimMode::Attack && AimModeOf(21, ids, false, option) == AimMode::Attack);
		KT1_CHECK(AimModeOf(105, ids, false, option) == AimMode::Overcharge);
		KT1_CHECK(AimModeOf(39510, ids, false, option) == AimMode::Tactical && AimModeOf(39511, ids, false, option) == AimMode::Strategic);
		KT1_CHECK(AimModeOf(10, ids, true, option) == AimMode::None && AimModeOf(-5, ids, false, option) == AimMode::None);
		KT1_CHECK(AimModeOf(0, ids, false, option) == AimMode::None);
	}
	KT1_CHECK(AimModeOf(0, ids, true, true) == AimMode::Attack);
	KT1_CHECK(AimModeOf(0, ids, true, false) == AimMode::None);
}

KT1_CASE("INPUT-AIM-LINE", "the line keeps its width on the screen, never fills a small ring, and follows the ground piece by piece") {
	KT1_CHECK_EQ(AimLineOf(320, 2, false).width, 5);
	KT1_CHECK(AimLineOf(320, 2, true).width > AimLineOf(320, 2, false).width);
	KT1_CHECK(std::abs(AimLineOf(16, 10, false).width - 3.2f) < 0.001f);
	KT1_CHECK(AimLineOf(16, 10, false).edge <= AimLineOf(16, 10, false).width);
	KT1_CHECK_EQ(AimLineOf(320, 0.1f, false).width, 0.8f);
	KT1_CHECK(AimSteps(8) == 48 && AimSteps(320) == 252 && AimSteps(5000) == 480);
}

KT1_CASE("INPUT-SHOT-CURSOR", "18-156: require enemy health and enough energy to issue the order, including fixed damage classes") {
	const ShotValues v{1000, 500, 0.8f, 7.5f, 1500, 18000, 9000};
	const auto predict = [&](float energy, ShotTarget target, float health) { return std::string(ShotCursor(&v, energy, target, health)); };
	KT1_CHECK(predict(9000, ShotTarget::None, 100) == "SpShotUnknown");
	KT1_CHECK(predict(9000, ShotTarget::Mobile, 0) == "SpShotUnknown");
	KT1_CHECK(predict(8999, ShotTarget::Mobile, 100) == "SpShotNokill");
	KT1_CHECK(predict(8999, ShotTarget::Structure, 100) == "SpShotNokill");
	KT1_CHECK(predict(9000, ShotTarget::Structure, 1000) == "SpShotKill");
	KT1_CHECK(predict(9000, ShotTarget::Command, 501) == "SpShotNokill");
	KT1_CHECK(predict(9000, ShotTarget::Mobile, 1500) == "SpShotKill");
	KT1_CHECK(predict(9000, ShotTarget::Mobile, 1501) == "SpShotNokill");
}

KT1_CASE("INPUT-RING-UNITS", "18-161: inner range follows the map scale while the native outer radius is already scaled") {
	RangeWeapon ring;
	ring.SetRadii(256.0f, 6.0f);
	KT1_CHECK(ring.range == 256.0f && ring.least == 48.0f);
	KT1_CHECK(!ring.AllowsCursor(true, 47.0f, 4.0f) && ring.AllowsCursor(true, 48.0f, 4.0f));
	KT1_CHECK(ring.AllowsCursor(true, 260.0f, 4.0f) && !ring.AllowsCursor(true, 261.0f, 4.0f));
	KT1_CHECK(ring.AllowsCursor(false, 47.0f, 4.0f) && ring.AllowsCursor(false, 500.0f, 4.0f));
	ring.SetRadii(0.0f, 0.0f);
	KT1_CHECK(!ring.AllowsCursor(false, 0.0f, 4.0f));
	ring.SetRadii(300.0f, 0.0f);
	KT1_CHECK(ring.range == 300.0f && ring.least == 0.0f);
}

KT1_CASE("INPUT-RING-PROFILE", "a unit has one ring a range category: the largest range, the smallest inner radius") {
	// category: the data's range_category, "" where it gives none; guess: the role worked out from targets and arc
	const auto weapon = [](const char* category, const char* guess, float range, float least) {
		RangeWeapon w;
		w.SetRadii(range, least);
		SetRole(w, category, guess);
		return w;
	};
	std::vector<RangeWeapon> all;
	AddRange(all, weapon("defence", "defence", 240, 10));   // XES0307: the anti-torpedo charge, 30 and 10 map units
	AddRange(all, weapon("direct", "direct", 800, 0));
	AddRange(all, weapon("defence", "defence", 248, 2));    // the Phalanx, 31 and 2
	AddRange(all, weapon("direct", "direct", 360, 0));
	KT1_CHECK(all.size() == 2 && all[0].range == 248.0f && all[0].least == 16.0f && all[0].interceptor);
	KT1_CHECK(all[1].range == 800.0f && !all[1].interceptor);
	all.clear();
	AddRange(all, weapon("indirect", "direct", 300, 5));    // each radius on its own, not both from one weapon
	AddRange(all, weapon("indirect", "direct", 200, 1));
	KT1_CHECK(all.size() == 1 && all[0].range == 300.0f && all[0].least == 8.0f && all[0].role == "indirect");
	all.clear();                                            // T2-NAV-CRUISER-A: the gun and the missile, both guessed "direct"
	AddRange(all, weapon("", "direct", 480, 0));
	AddRange(all, weapon("", "direct", 1200, 0));
	KT1_CHECK(all.size() == 2);                             // no category given: both stay
	AddRange(all, weapon("direct", "direct", 600, 0));
	KT1_CHECK(all.size() == 3);                             // a given one does not join a guess
	AddRange(all, weapon("", "defence", 240, 10));
	AddRange(all, weapon("", "defence", 248, 2));
	KT1_CHECK(all.size() == 4 && all[3].range == 248.0f);   // countermeasures are never guessed wrong
	KT1_CHECK(weapon("antiair", "direct", 1, 0).role == "antiair" && weapon("none", "direct", 1, 0).role == "none");
	KT1_CHECK(weapon("none", "defence", 1, 0).interceptor == false && weapon("UWRC_x", "direct", 1, 0).role == "direct");
}

KT1_CASE("INPUT-RING-COMBINED", "combine: one ring a unit over all its weapons, asked by the four profiles and by what is ticked") {
	const auto ring = [](const char* role, float range, float least) {
		RangeWeapon w;
		w.SetRadii(range, least);
		SetRole(w, role, "");
		return w;
	};
	const Filters all{" antiair antinaval defence direct indirect build +mil "}, four{" direct +mil "}, bare{" +mil "};
	CombinedReach cruiser;                                  // T2-NAV-CRUISER-A: missile, gun, anti-air, Phalanx, map units 20 and 2 inside
	cruiser.Add(1200, 20), cruiser.Add(480, 0), cruiser.Add(560, 0), cruiser.Add(480, 2);
	const std::vector<RangeWeapon> rings{ring("indirect", 1200, 20), ring("direct", 480, 0), ring("antiair", 560, 0), ring("defence", 480, 2)};
	KT1_CHECK(CombinedRing(all, rings, cruiser, false).range == 1200.0f && CombinedRing(all, rings, cruiser, false).least == 0.0f);   // the gun's 0 fills the hole
	KT1_CHECK(CombinedRing(bare, rings, cruiser, false).range == 1200.0f);   // the four count with their own filters off
	CombinedReach gun;
	gun.Add(800, 20), gun.Add(400, 5), gun.Add(0, 0);       // each radius on its own; a weapon without reach is none
	KT1_CHECK(CombinedRing(four, {ring("indirect", 800, 20)}, gun, false).least == 40.0f);
	CombinedReach abm;                                      // T2-ABM-Y: its gun, 24, has no category and counts here; the dummy's 20
	abm.Add(192, 0), abm.Add(160, 0);
	KT1_CHECK(CombinedRing(all, {ring("defence", 160, 0)}, abm, false).range == 192.0f);
	KT1_CHECK(CombinedRing(four, {ring("defence", 160, 0)}, abm, false).range == 0.0f);   // countermeasures not ticked
	KT1_CHECK(CombinedRing(all, {}, CombinedReach{}, true).range == 0.0f);   // a shield alone: asked, but it is no weapon
	KT1_CHECK(CombinedRing(all, {}, abm, true).range == 192.0f && CombinedRing(four, {}, abm, true).range == 0.0f);
	CombinedReach bomber;                                   // a bomb without a category: no profile asks it
	bomber.Add(320, 0);
	KT1_CHECK(CombinedRing(all, {}, bomber, false).range == 0.0f);
	bomber.profile = true;                                  // UAA0204: its torpedoes make it OVERLAYANTINAVY all the same
	KT1_CHECK(CombinedRing(bare, {}, bomber, false).range == 320.0f);
	CombinedReach commander;                                // OVERLAYMISC: the build range instead of the weapons
	commander.Add(176, 5);
	commander.build = 96;
	KT1_CHECK(CombinedRing(four, {ring("direct", 176, 5)}, commander, false).range == 96.0f && CombinedRing(four, {ring("direct", 176, 5)}, commander, false).least == 0.0f);
	CombinedReach launcher;                                 // UEB2108: 256 and 25 inside, and a death weapon
	launcher.Add(2048, 25);
	KT1_CHECK(CombinedRing(four, {ring("indirect", 2048, 25)}, launcher, false).least == 200.0f);
	launcher.filled = true;
	KT1_CHECK(CombinedRing(four, {ring("indirect", 2048, 25)}, launcher, false).range == 2048.0f && CombinedRing(four, {ring("indirect", 2048, 25)}, launcher, false).least == 0.0f);
	CombinedReach unarmed;                                  // a death weapon alone is no ring
	unarmed.filled = true;
	KT1_CHECK(CombinedRing(all, {}, unarmed, true).range == 0.0f);
	CombinedReach engineer;
	engineer.build = 56;
	KT1_CHECK(CombinedRing(all, {}, engineer, false).range == 56.0f && CombinedRing(four, {}, engineer, false).range == 0.0f);
}

KT1_CASE("INPUT-RETICLE", "20-063: preserve near stroke, keep a screen-space floor, avoid filling tiny brackets") {
	KT1_CHECK(ReticleStroke(10.0f, 0.1f) == 0.6f && ReticleStroke(100.0f, 0.1f) == 3.5f);
	KT1_CHECK(ReticleStroke(20.0f, 1.0f) == 1.5f && ReticleStroke(20.0f, 2.0f) == 3.0f);
	KT1_CHECK(ReticleStroke(6.0f, 10.0f) == 1.5f);
}

KT1_CASE("INPUT-RETICLE-CAP", "owner 2026-12-26: close up the reticle's arms and lines stop growing; its square still goes round the unit") {
	using KT1::Core::HudMarks::CapShare;
	KT1_CHECK(CapShare(0.5f, 1080) == 1.0f && std::abs(CapShare(1.0f / 36.0f, 1080) - 6.0f / 36.0f) < 1e-5f && CapShare(0.0f, 1080) == 1.0f);
	const auto far = ReticleBracket(10, 1, 1), close = ReticleBracket(10, 1, 1, 0.5f);
	KT1_CHECK(far[0].x == 5 && close[0].x == 7.5f && far[1].z == 10 && close[1].z == 10 && close[2].x == 10);
}

KT1_CASE("INPUT-RETICLE-CORNERS", "W017 geometry controls for mirrored corners and physical zoom cap") {
	using KT1::Core::HudMarks::CapShare;
	const auto closeTo = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
	for (float half: {6.0f, 18.0f, 36.8f}) {
		for (float height: {720.0f, 1080.0f}) {
			for (float span: {360.0f, 180.0f, 90.0f}) {
				const float pixel = span / height;
				const float share = CapShare(pixel, height);
				const float arm = half * 0.5f * share;
				const float width = ReticleStroke(half, pixel) * share;
				KT1_CHECK(closeTo(arm / pixel, half * 0.5f * height / std::max(span, 180.0f)));
				KT1_CHECK(width > 0 && width < arm);
				if (span < 180.0f)
					KT1_CHECK(closeTo(width / pixel, ReticleStroke(half, 180.0f / height) * height / 180.0f));
				for (float sx: {-1.0f, 1.0f}) for (float sz: {-1.0f, 1.0f}) {
					const auto b = ReticleBracket(half, sx, sz, share);
					const auto m = MitreOffsets(b);
					KT1_CHECK(closeTo(sx * b[0].x, half - arm) && closeTo(sz * b[3].z, half - arm));
					KT1_CHECK(closeTo(sz * b[0].z, half) && closeTo(sx * b[3].x, half));
					KT1_CHECK(closeTo(sx * b[1].x, sz * b[2].z) && closeTo(sz * b[1].z, half) && closeTo(sx * b[2].x, half));
					for (size_t i = 0; i + 1 < b.size(); ++i) {
						const float dx = b[i+1].x - b[i].x, dz = b[i+1].z - b[i].z;
						const float len = std::hypot(dx, dz);
						KT1_CHECK(len > 0 && sx * dx >= 0 && sz * dz <= 0);
						for (const auto& v: {m[i], m[i+1]})
							KT1_CHECK(closeTo(dx * v.z - dz * v.x, len));
					}
				}
			}
		}
	}
}

KT1_CASE("CUR-HOVER-ORDERS", "an unarmed hover shows the cursor of the order a right-click would give") {
	KT1_CHECK(HoverOrderCursor(130, false) == "capture" && HoverOrderCursor(40, false) == "repair" && HoverOrderCursor(25, false) == "guard");
	KT1_CHECK(HoverOrderCursor(75, false) == "load" && HoverOrderCursor(76, false) == "load" && HoverOrderCursor(80, false) == "unload");
	KT1_CHECK(HoverOrderCursor(90, false) == "Reclaim" && HoverOrderCursor(90, true) == "SpReclaimUnavailable");
	KT1_CHECK(HoverOrderCursor(10, false).empty() && HoverOrderCursor(20, false).empty() && HoverOrderCursor(0, false).empty());
	for (const int cmd: {25, 40, 75, 76, 80, 130}) {   // playtest 12-31, bug 6: these had a name and no picture behind it
		const auto kind = HoverOrderCursor(cmd, false);
		KT1_CHECK(std::any_of(HOVER_KINDS.begin(), HOVER_KINDS.end(), [&](const char* k) { return kind == k; }));
	}
	CursorFacts s;
	s.hover = true;
	s.hoverOrder = HoverOrderCursor(130, false);
	KT1_CHECK(PickCursor(s) == "capture");
	s.hoverOrder = HoverOrderCursor(40, false);
	KT1_CHECK(PickCursor(s) == "repair");
	s.hoverOrder = HoverOrderCursor(25, false);
	KT1_CHECK(PickCursor(s) == "guard");
	s.hoverOrder = HoverOrderCursor(76, false);
	KT1_CHECK(PickCursor(s) == "load");
	s.hoverOrder = HoverOrderCursor(90, true);
	KT1_CHECK(PickCursor(s) == "SpReclaimUnavailable");
	s.hoverOrder = HoverOrderCursor(130, false);
	s.alt = s.altFight = true;
	KT1_CHECK(PickCursor(s) == "capture");   // PARITY: lua.nx2 lua/ui/controls/worldview.lua:397-404 the order there comes before Alt
	s.alt = s.altFight = false;
	s.hostile = true;
	s.valid = true;
	KT1_CHECK(PickCursor(s) == "Attack");
	s.hostile = false;
	s.active = 40;
	s.valid = true;
	s.actionKind = "Repair";
	KT1_CHECK(PickCursor(s) == "Repair");
}

KT1_CASE("CUR-OPEN-GROUND", "nothing armed: a move shows the plain pointer, Alt the attack cursor (lua.nx2 worldview.lua:397-405)") {
	CursorFacts s;
	KT1_CHECK(PickCursor(s).empty());        // no order there: left to the engine
	s.move = true;
	KT1_CHECK(PickCursor(s) == "Normal");
	s.alt = s.altFight = true;
	KT1_CHECK(PickCursor(s) == "Attack");
	s.ctrl = true;
	KT1_CHECK(PickCursor(s) == "Normal");
	s.ctrl = s.alt = s.altFight = false;
	s.active = 10;
	s.actionKind = "";
	KT1_CHECK(PickCursor(s).empty());        // Move armed: the engine's move cursor
}

KT1_CASE("CUR-ALT-NO-ORDER", "UI2a: Alt shows the attack cursor also where the right button gives no order (lua.nx2 worldview.lua:378-405)") {
	KT1_CHECK(AltCursor(true, false, true, true, false));    // units selected, no order there
	KT1_CHECK(AltCursor(true, false, true, false, true));    // open ground
	KT1_CHECK(!AltCursor(true, false, false, true, false));  // nothing selected
	KT1_CHECK(!AltCursor(false, false, true, true, true) && !AltCursor(true, true, true, true, true));
	KT1_CHECK(!AltCursor(true, false, true, false, false));  // another order there keeps its own cursor
	KT1_CHECK(NoOrder(std::nullopt) && NoOrder(0) && !NoOrder(10) && !NoOrder(25));   // a generator's default is Stop
	CursorFacts s;
	s.alt = true;
	s.altFight = AltCursor(true, false, true, true, false);
	KT1_CHECK(PickCursor(s) == "Attack");
	s.alt = s.altFight = false;
	KT1_CHECK(PickCursor(s).empty());
}

KT1_CASE("INPUT-DS219-FORCED-FIGHT", "DS-000219: with the option on, Alt is attack-move over units, wrecks and an armed order, which comes back after") {
	KT1_CHECK(ForcedFight(true, true, false, true));
	KT1_CHECK(!ForcedFight(false, true, false, true) && !ForcedFight(true, false, false, true));
	KT1_CHECK(!ForcedFight(true, true, true, true) && !ForcedFight(true, true, false, false));
	CursorFacts s;
	s.forceFight = true;
	s.active = 40;
	s.valid = false;
	s.wpHover = s.hover = s.hostile = true;
	KT1_CHECK(PickCursor(s) == "Fight");
	s.forceFight = false;
	KT1_CHECK(PickCursor(s) == "notallowed");
	using Act = ForcedHold::Act;
	ForcedHold h;
	KT1_CHECK(h.Step(false, 40) == Act::None && h.Step(true, 40) == Act::Clear);
	KT1_CHECK(h.Step(true, std::nullopt) == Act::None);
	KT1_CHECK(h.Step(false, std::nullopt) == Act::Restore && h.held == 40);
	KT1_CHECK(h.Step(false, std::nullopt) == Act::None);
	KT1_CHECK(h.Step(true, std::nullopt) == Act::None && h.Step(false, std::nullopt) == Act::None);
}

KT1_CASE("INPUT-RECLAIM-ZOOM", "reclaim becomes unavailable at exactly 150 MU for armed and context orders") {
	KT1_CHECK(!ReclaimTooFar(149.99f) && ReclaimTooFar(150.0f) && ReclaimTooFar(200.0f));
	KT1_CHECK(!ReclaimTooFar(99.0f, 100.0f) && ReclaimTooFar(100.0f, 100.0f) && !ReclaimTooFar(299.0f, 300.0f));   // the option's other distances
	KT1_CHECK(!ReclaimTooFar(5000.0f, 0.0f));                                                                     // and none
	CursorFacts s;
	s.reclaim = true;
	KT1_CHECK(PickCursor(s) == "Reclaim");
	s.reclaimFar = true;
	KT1_CHECK(PickCursor(s) == "SpReclaimUnavailable");
	s.active = 1;
	s.valid = true;
	KT1_CHECK(PickCursor(s) == "SpReclaimUnavailable");
}

namespace {

Member At(int id, float x, float z, int def = 1) {
	Member m;
	m.id = id;
	m.x = x;
	m.z = z;
	m.kind.def = def;
	return m;
}
bool Near(float a, float b, float by = 0.001f) { return std::abs(a - b) <= by; }

} // namespace

KT1_CASE("INPUT-MAP-DRAWING", "18-084/086: expiry removes the exact received line even after erasing and redrawing in the same cell") {
	KT1_CHECK(DrawingAllowed("", false, false) && !DrawingAllowed("", true, true));
	KT1_CHECK(!DrawingAllowed("off", false, true) && !DrawingAllowed("spectators", false, false));
	KT1_CHECK(DrawingAllowed("observing", false, true) && !DrawingAllowed("observing", false, false));
	KT1_CHECK(BrushHit(100, 3, 0, 0, 200, 0, 3) && !BrushHit(100, 4, 0, 0, 200, 0, 3));
	KT1_CHECK(BrushHit(4, 6, 4, 5, 4, 5, 1) && !BrushHit(-5, 0, 0, 0, 100, 0, 4));
	LineLifetime life;
	KT1_CHECK(!life.Active() && life.Track(1, 0) == 0);
	life.Set(10);
	const auto old = life.Track(3, 0), erased = life.Track(4, 1), recent = life.Track(3, 2), redraw = life.Track(4, 3);
	KT1_CHECK(old != 0 && recent != old && erased != redraw);
	std::vector<unsigned> cell3{old, recent}, cell4{redraw};
	const auto remove = [&](int quad, unsigned id) { std::erase(quad == 3 ? cell3 : cell4, id); };
	life.Expire(9, remove);
	KT1_CHECK(cell3.size() == 2 && cell4.size() == 1);
	life.Expire(11, remove);
	KT1_CHECK(cell3.size() == 1 && cell3[0] == recent && cell4.size() == 1 && cell4[0] == redraw);
	life.Set(0);
	life.Set(4);
	life.Expire(50, remove);
	KT1_CHECK(cell3.size() == 1 && cell4.size() == 1);
}

KT1_CASE("INP-SPLIT-RALLY", "C-MIXED: a selected factory takes Move and Patrol as its rally, never attack-move") {
	using namespace QueueDetail;
	KT1_CHECK(RallyOrder(MOVE) && RallyOrder(PATROL));
	KT1_CHECK(!RallyOrder(FIGHT) && !RallyOrder(ATTACK) && !RallyOrder(AMOVE) && !RallyOrder(GUARD));
}
KT1_CASE("INP-FORMATION-WAYPOINT", "Q1-H1: a formation order at another unit's offset point is the grabbed marker's order too") {
	const Queue grabbed = {{10, 1, {0, 0, 0}}, {10, 2, {100, 0, 100}}, {10, 3, {200, 0, 200}}};
	const Queue offset = {{10, 4, {8, 0, 0}}, {10, 5, {108, 0, 100}}, {10, 6, {208, 0, 200}}};
	KT1::Core::OrderGeom::FormationCentres centres;
	const auto pick = [&](const Queue& q, size_t i) { return PointKey(q, i, 1, centres, 0); };
	KT1_CHECK(!SharedWaypoint(offset, 2, pick({}, 1), centres, 0));
	KT1_CHECK(!SharedWaypoint(offset, 2, pick(grabbed, 1), centres, 0));   // same prefix alone
	centres.Note(1, 100, 100, 104, 100, false);
	centres.Note(2, 108, 100, 104, 100, false);
	const auto key = pick(grabbed, 1);
	const auto held = SharedWaypoint(offset, 2, key, centres, 0);
	KT1_CHECK(held && held->index == 1 && held->tag == 5);
	const auto last = SharedWaypoint(grabbed, 1, pick(grabbed, 2), centres, 0);
	KT1_CHECK(last && last->index == 2);
	const Queue other = {{20, 7, {8, 0, 0}}, {10, 8, {108, 0, 100}}};
	KT1_CHECK(!SharedWaypoint(other, 3, key, centres, 0));   // this unit has no recorded slot
	KT1_CHECK(!SharedWaypoint({{10, 9, {8, 0, 0}}}, 2, key, centres, 0));
	centres.Note(3, 108, 100, 800, 100, false);
	KT1_CHECK(!SharedWaypoint(other, 3, key, centres, 0));   // different formation
	const auto ahead = SharedWaypoint({offset[1], offset[2]}, 2, key, centres, 0);
	KT1_CHECK(ahead && ahead->index == 0 && ahead->tag == 5);
	// Q1-H2: a queue visiting one point twice; the second visit's marker edits the second order
	const Queue twice = {{10, 1, {0, 0, 0}}, {10, 2, {100, 0, 100}}, {10, 3, {0, 0, 0}}};
	const auto second = SharedWaypoint(twice, 1, pick(twice, 2), centres, 0);
	const auto first = SharedWaypoint(twice, 1, pick(twice, 0), centres, 0);
	KT1_CHECK(second && second->index == 2);
	KT1_CHECK(first && first->index == 0);
	KT1_CHECK(!SharedWaypoint({twice[2]}, 1, pick(twice, 0), centres, 0));
}

KT1_CASE("INP-WAYPOINT-HOLDERS", "only queued point holders at press may move or lose the tagged order at release") {
	const KT1::Core::OrderGeom::FormationCentres centres;
	constexpr unsigned internal = 8;
	const Queue a = {{10, 1, {100, 0, 100}}}, b = {{10, 2, {900, 0, 900}}};
	const auto key = PointKey(a, 0, 1, centres, internal);
	KT1_CHECK(!SharedWaypoint(b, 2, key, centres, internal));
	KT1_CHECK(!SharedWaypoint({{10, 3, {100, 0, 100}, internal}}, 2, key, centres, internal));
	KT1_CHECK(!SharedWaypoint({{15, 4, {100, 0, 100}}}, 2, key, centres, internal));
	const Queue other = {{10, 6, {900, 0, 900}}, {10, 7, {100, 0, 100}}};
	const auto held = SharedWaypoint(other, 2, key, centres, internal);
	KT1_CHECK(held && held->index == 1 && held->tag == 7);
	if (!held) return;
	KT1_CHECK(held->Find({other[1]}, 10) == std::optional<size_t>(0));
	KT1_CHECK(!held->Find({}, 10));
	KT1_CHECK(!held->Find({other[0], {10, 8, {100, 0, 100}}}, 10));   // same place, new tag
	KT1_CHECK(!held->Find({{10, 7, {500, 0, 500}}}, 10));             // stale slot
	const Queue build = {{-42, 8, {100, 0, 100, 1}}};
	const auto site = PointKey(build, 0, 1, centres, internal);
	KT1_CHECK(!SharedWaypoint({{-42, 9, {900, 0, 900, 1}}}, 2, site, centres, internal));
	KT1_CHECK(!SharedWaypoint({{-43, 9, {100, 0, 100, 1}}}, 2, site, centres, internal));
}
KT1_CASE("INPUT-ATTACK-GROUND-SPLIT", "C-ATTACK: mobile units on return fire attack-move; static or hold/ground units attack the ground") {
	const auto [fight, ground] = GroundAttackSplit({{1, true, true}, {2, false, true}, {3, true, false}, {4, true, true}});
	KT1_CHECK(fight == (Units{1, 4}));
	KT1_CHECK(ground == (Units{2, 3}));
	KT1_CHECK(GroundAttackSplit({}).first.empty());
}
KT1_CASE("INPUT-SPLIT", "a group splits about its centre, by type with the larger first, and into quarters") {
	const Members row = {At(4, 30, 0), At(1, 0, 0), At(3, 20, 5), At(2, 10, 5)};
	KT1_CHECK(PartsOf(Mode::Long, row) == (Parts{{1, 2}, {3, 4}}));
	KT1_CHECK(PartsOf(Mode::Two, row) == PartsOf(Mode::Long, row));
	KT1_CHECK(PartsOf(Mode::Short, row) == (Parts{{1, 4}, {2, 3}}));
	KT1_CHECK(PartsOf(Mode::Four, row).size() == 4);
	KT1_CHECK(PartsOf(Mode::Next, {At(5, 0, 0, 9), At(6, 0, 0, 2), At(7, 0, 0, 9)}) == (Parts{{5, 7}, {6}}));
	KT1_CHECK(PartsOf(Mode::Tier, row).empty());
}

KT1_CASE("INPUT-SPLIT-NEXT", "step through a split and restore the original selection, including non-builders") {
	Members row = {At(1, 0, 0), At(2, 10, 0), At(3, 10, 0)};
	row[1].kind.tier = 3;
	row[2].kind.engineer = true;
	KT1_CHECK(PartsOf(Mode::Tier, row) == Parts{{3}});
	KT1_CHECK(PartsOf(Mode::Grid, row, {10, 0}) == (Parts{{2, 3}, {1}}));
	KT1_CHECK(PartsOf(Mode::Mouse, row, {0, -1}) == (Parts{{1}, {2, 3}}));           // PARITY:selection.lua:717-731 either side of the line to the pointer
	KT1_CHECK(PartsOf(Mode::Perpendicular, row, {1, 0}) == (Parts{{2, 3}, {1}}));    // PARITY:selection.lua:734-747 the pointer's side first
	KT1_CHECK(PartsOf(Mode::Long, {row[0]}) == Parts{{1}});
	Splitter s;
	KT1_CHECK(s.Press(Mode::Tech, row) == Units{2});                                  // PARITY:selection.lua:790-826 the highest tier first
	KT1_CHECK(s.Press(Mode::Next, {row[1]}) == (Units{1, 3}));
	KT1_CHECK(s.Press(Mode::Next, {row[0], row[2]}) == (Units{1, 2, 3}));
}

KT1_CASE("INPUT-SPLIT-LOST", "17-197: skip a lost part and restore only surviving units after a split") {
	Members row = {At(1, 0, 0), At(2, 10, 0), At(3, 20, 0), At(4, 30, 0)};
	for (auto& u: row) u.kind.tier = 5 - u.id;       // tiers 4, 3, 2, 1: a part each
	Splitter s;
	KT1_CHECK(s.Press(Mode::Tech, row) == Units{1});
	KT1_CHECK(s.Press(Mode::Next, {row[0]}) == Units{2});
	s.Prune([](int id) { return id != 1 && id != 3; });
	s.Selected({2});
	KT1_CHECK(s.Press(Mode::Next, {row[1]}) == Units{4});
	KT1_CHECK(s.Press(Mode::Next, {row[3]}) == Units({2, 4}));
}

KT1_CASE("INPUT-SPLIT-SIDES", "OR5d: a split in two goes by the side of the centre, so the parts may be unequal; a slanting group too") {
	const Members far = {At(1, 0, 0), At(2, 1, 0), At(3, 2, 0), At(4, 3, 0), At(5, 4, 0), At(6, 200, 0)};
	KT1_CHECK(PartsOf(Mode::Long, far) == (Parts{{1, 2, 3, 4, 5}, {6}}));        // PARITY:selection.lua:670-692
	KT1_CHECK(PartsOf(Mode::Two, far) == (Parts{{1, 2, 3}, {4, 5, 6}}));         // DESIGN: ours cuts equal parts
	const Members slant = {At(1, 0, 0), At(2, 100, 100), At(3, 45, 55), At(4, 55, 45)};
	const auto across = PartsOf(Mode::Short, slant);                             // 3 and 4 stand on either side of the line
	KT1_CHECK(across.size() == 2 && std::count(across[0].begin(), across[0].end(), 3) != std::count(across[0].begin(), across[0].end(), 4));
	const auto along = PartsOf(Mode::Long, slant);
	KT1_CHECK(along.size() == 2 && along[0].front() == 1);                       // 1 and 2 stand at its two ends
	KT1_CHECK(std::find(along[1].begin(), along[1].end(), 2) != along[1].end());
}

KT1_CASE("INPUT-SPLIT-ORDER", "OR5d: experimentals, support commanders, tier 3 to 1; land, naval, air") {
	Members m = {At(1, 0, 0), At(2, 0, 0), At(3, 0, 0), At(4, 0, 0), At(5, 0, 0), At(6, 0, 0)};
	for (auto& u: m) u.kind.engineer = u.id != 6;
	m[1].kind.tier = 3;
	m[2].kind.tier = 3, m[2].kind.support = true;
	m[3].kind.tier = 4;
	m[4].kind.tier = 2;
	m[5].kind.command = true;
	KT1_CHECK(PartsOf(Mode::Tier, m) == (Parts{{4}, {3}, {2}, {5}, {1}}));       // PARITY:selection.lua:750-787
	KT1_CHECK(PartsOf(Mode::Tech, m) == (Parts{{4}, {3}, {2}, {5}, {1}}));       // PARITY:selection.lua:790-826, no commander
	m[0].kind.layer = Layer::Air;
	m[1].kind.layer = Layer::Naval;
	KT1_CHECK(PartsOf(Mode::Layer, m) == (Parts{{3, 4, 5, 6}, {2}, {1}}));       // PARITY:selection.lua:829-855
}

KT1_CASE("INPUT-SPLIT-GROUPS", "OR5d: each press takes the N units nearest the pointer as it is then, from what is left; then the old selection") {
	Members m;
	for (int i = 0; i < 12; ++i) m.push_back(At(i + 1, (i % 4) * 100.0f, (i / 4) * 100.0f));   // rows 1-4, 5-8, 9-12
	const auto of = [&](const Units& ids) {
		Members out;
		for (const int id: ids) out.push_back(m[id - 1]);
		return out;
	};
	Splitter s;                                                                  // PARITY:selection.lua:859-896
	const auto first = s.Press(Mode::Groups, m, {0, 0, 4, 0, 0});
	KT1_CHECK(first && SameUnits(*first, {1, 2, 5, 6}));
	const auto second = s.Press(Mode::Next, of(*first), {0, 0, 2, 300, 200});    // the pointer went to the other corner
	KT1_CHECK(second && SameUnits(*second, {12, 11, 8, 7}));
	s.Prune([](int id) { return id != 9; });
	const auto third = s.Press(Mode::Next, of(*second), {0, 0, 2, 300, 200});
	KT1_CHECK(third && SameUnits(*third, {3, 4, 10}));
	const auto old = s.Press(Mode::Next, of(*third), {});
	KT1_CHECK(old && old->size() == 11);
	KT1_CHECK(PartsOf(Mode::Groups, m, {0, 0, 5, 0, 0}).size() == 3 && PartsOf(Mode::Groups, {At(1, 5, 5)}, {0, 0, 1, 0, 0}) == Parts{{1}});
}

KT1_CASE("INPUT-SPLIT-STEP", "the same split again steps through its parts; another selection starts anew") {
	const Members row = {At(1, 0, 0), At(2, 10, 0)};
	Splitter s;
	KT1_CHECK(s.Press(Mode::Long, row) == Units{1});
	KT1_CHECK(s.Press(Mode::Long, {row[0]}) == Units{2});
	KT1_CHECK(s.Press(Mode::Long, {row[1]}) == Units{1});
	s.Selected({7});
	KT1_CHECK(s.Press(Mode::Long, {row[0]}) == Units{1});
	KT1_CHECK(!s.Press(Mode::Long, {}));
}

KT1_CASE("INPUT-CATEGORY", "role needs the same layer, tier the same mobility, engineers no reference") {
	Kind a, b;
	a.role = b.role = "raider";
	KT1_CHECK(Matches(Category::Role, &a, b));
	b.layer = Layer::Air;
	KT1_CHECK(!Matches(Category::Role, &a, b) && Matches(Category::Tier, &a, b));
	b.immobile = true;
	b.engineer = true;
	KT1_CHECK(!Matches(Category::Tier, &a, b) && Matches(Category::Engineers, nullptr, b) && !Matches(Category::Type, nullptr, b));
	b.engineer = false;
	KT1_CHECK(!Matches(Category::Engineers, nullptr, b));
	b.command = true;                     // the commander builds too: lua.nx2 keyactions.lua:206
	KT1_CHECK(Matches(Category::Engineers, nullptr, b));
}

KT1_CASE("INPUT-EDGE", "the edge band is the wanted pixels on the longer axis") {
	for (const float w: {1280.0f, 1920.0f, 5120.0f}) {
		const float share = BandShare(w, 720.0f);
		KT1_CHECK(Border(w, 720.0f, share).x == 1);                     // parity plan 2 C-10: the exact edge pixel
		KT1_CHECK(InBand(w - 1, 300, w, 720, share) && !InBand(w - 2, 300, w, 720, share));
		KT1_CHECK(InBand(0, 300, w, 720, share) && !InBand(w / 2, 300, w, 720, share));
	}
}

KT1_CASE("INPUT-STOP-LAUNCHER", "OR3a: Stop clears a launcher's orders and pauses its missile; a second Stop only clears") {
	const Queue orders{{10, 4, {50, 0, 35}}, {20, 6, {7}}};
	const auto first = StopLauncher(orders, true);
	KT1_CHECK(first.pause && first.tags == (std::vector<float>{4, 6}));
	KT1_CHECK(StopLauncher(Queue{}, true).pause && StopLauncher(Queue{}, true).tags.empty());
	const auto again = StopLauncher(Queue{{5, 1, {}}, {10, 2, {}}}, true);
	KT1_CHECK(!again.pause && again.tags == std::vector<float>{2});
	KT1_CHECK(!StopLauncher(orders, false).pause);          // the store is full, or the switch is off
}

KT1_CASE("INPUT-SOFT-STOP", "a factory keeps only started work, ignoring waits and movement for product counting") {
	const Queue orders{{5, 1, {}}, {-42, 2, {}}, {-42, 3, {}}, {10, 4, {50, 0, 35}}};
	KT1_CHECK(SoftStopTags(orders, true) == std::vector<float>{3});
	KT1_CHECK(SoftStopTags(orders, false) == (std::vector<float>{2, 3}));
	KT1_CHECK(SoftStopTags(Queue{{-42, 5, {}}}, false) == std::vector<float>{5});
}

KT1_CASE("INPUT-DOCK-HEALTH", "only aircraft below ninety percent health need damaged-unit docking") {
	KT1_CHECK(NeedsDock(89, 100) && NeedsDock(899, 1000));
	KT1_CHECK(!NeedsDock(90, 100) && !NeedsDock(100, 100) && !NeedsDock(0, 0));
}

KT1_CASE("INPUT-SHARED-MARKER", "a queued order at another point does not count as the dragged marker") {
	const Queue q{{20, 1, {5, 0, 6}}, {20, 2, {7}}};
	KT1_CHECK(SharesWaypoint(q, 20, {5, 0, 6}, {}) && !SharesWaypoint(q, 20, {50, 0, 60}, {}));
	KT1_CHECK(SharesWaypoint(q, 20, {}, 7) && !SharesWaypoint(q, 20, {}, 8));
}
KT1_CASE("INPUT-UPGRADE-PAUSE", "pause newly accepted upgrades once, ignoring denied, already-paused or replaced work") {
	using Step = UpgradePause::Step;
	const UpgradePause p{34, 100};
	KT1_CHECK(p.Next(100, 30, 34, true, false) == Step::Pending);
	KT1_CHECK(p.Next(101, 30, 34, false, false) == Step::Pending);
	KT1_CHECK(p.Next(102, 30, 34, true, false) == Step::Pause);
	KT1_CHECK(p.Next(102, 30, 34, true, true) == Step::Drop && p.Next(102, 30, 35, true, false) == Step::Drop);
	KT1_CHECK(p.Next(125, 10, 34, false, false) == Step::Drop);
	UpgradePause queued{34, 100, true, {}};
	KT1_CHECK(queued.Observe(101, 30, 34, false, false, 20) == Step::Pending);
	KT1_CHECK(queued.Observe(601, 30, 34, false, false, 20) == Step::Pending);
	KT1_CHECK(queued.Observe(602, 30, 34, false, false, 21) == Step::Drop);
	KT1_CHECK(queued.Observe(602, 30, 34, false, false, {}) == Step::Drop);
	KT1_CHECK(queued.Observe(602, 30, 34, true, false, {}) == Step::Pause);
}

KT1_CASE("INPUT-UPGRADE-TARGETS", "an eligible hovered structure takes priority, otherwise use enabled selected structures") {
	const auto enabled = [](int u) { return u == 1 || u == 3; };
	KT1_CHECK(UpgradeTargets(3, {1, 2}, enabled) == std::vector<int>{3});
	KT1_CHECK(UpgradeTargets(2, {1, 2, 3}, enabled) == (std::vector<int>{1, 3}));
	KT1_CHECK(UpgradeTargets(-1, {2}, enabled).empty());
}

KT1_CASE("INPUT-PATROL-DROP", "only an eligible move drag previews patrol before release, and an eligible marker under the pointer before a click") {
	CursorFacts s;
	s.wpHover = true;
	KT1_CHECK(PickCursor(s) == "waypoint_hover");
	s.wpDrag = true;
	KT1_CHECK(PickCursor(s) == "waypoint_drag");
	s.wpPatrol = true;
	KT1_CHECK(PickCursor(s) == "Patrol");
	s.wpDrag = false;
	KT1_CHECK(PickCursor(s) == "Patrol");          // 17-160 (PARITY:worldview.lua OnCursorCommandHover)
	s.wpHover = false;
	s.active = 10;                                 // Move armed: the left click will patrol
	KT1_CHECK(PickCursor(s) == "Patrol");
	s.left = true;
	KT1_CHECK(PickCursor(s) != "Patrol");
	s.left = false;
	s.active.reset();
	s.wpHover = true;
	s.wpPatrol = false;
	KT1_CHECK(PickCursor(s) == "waypoint_hover");
}

KT1_CASE("INPUT-WAYPOINT-REINSERT", "moving a shared marker retains per-unit radii, facings and flags") {
	const Order reclaim{90, 1, {8, 0, 4, 64}, 32}, build{-71, 2, {8, 0, 4, 3}, 0};
	const Point to{24, 2, 20};
	KT1_CHECK(InsertAt(1, reclaim, MovedParams(reclaim, to)) == (std::vector<float>{1, 90, 32, 24, 2, 20, 64}));
	KT1_CHECK(InsertAt(0, build, MovedParams(build, to)) == (std::vector<float>{0, -71, 0, 24, 2, 20, 3}));
	KT1_CHECK(reclaim.params.front() == 8 && build.params.front() == 8);
}

KT1_CASE("INPUT-RETARGET", "a dropped order keeps to the targets it takes") {
	constexpr int MOVE = 10, ATTACK = 20, GUARD = 25, RECLAIM = 90;
	const Drop ground{Drop::Kind::Ground, 0, {1, 2, 3}, false}, own{Drop::Kind::Unit, 7, {}, true}, enemy{Drop::Kind::Unit, 8, {}, false}, rock{Drop::Kind::Feature, 5, {}, false};
	KT1_CHECK(Retarget(MOVE, ground, 100) == (std::vector<float>{1, 2, 3}) && !Retarget(MOVE, own, 100));
	KT1_CHECK(Retarget(ATTACK, enemy, 100) == std::vector<float>{8} && !Retarget(ATTACK, own, 100) && !Retarget(ATTACK, ground, 100));
	KT1_CHECK(Retarget(GUARD, own, 100) == std::vector<float>{7} && !Retarget(GUARD, enemy, 100));
	KT1_CHECK(Retarget(RECLAIM, rock, 100) == std::vector<float>{105} && Retarget(RECLAIM, enemy, 100) == std::vector<float>{8});
	KT1_CHECK(Retarget(-12, ground, 100).has_value() && !Retarget(0, ground, 100));
	// DS-000088: a Reclaim dropped on a unit that cannot be reclaimed (commander, air pad) leaves the order where it was
	const Drop pad{Drop::Kind::Unit, 9, {}, true, false};
	KT1_CHECK(!Retarget(RECLAIM, pad, 100) && Retarget(GUARD, pad, 100) == std::vector<float>{9});
}

KT1_CASE("INPUT-ASSIST-OPTIONS", "assist respects pause preferences and only upgrades boosted T2 structures") {
	KT1_CHECK(!AssistResumes(true, true, true, false, false));
	KT1_CHECK(AssistResumes(true, true, true, false, true));
	KT1_CHECK(AssistResumes(true, true, true, true, false));
	KT1_CHECK(!AssistResumes(false, true, true, true, true));
	KT1_CHECK(!AssistResumes(true, true, false, true, true));
	KT1_CHECK(!AssistUpgrade(0, "off", true, false));
	KT1_CHECK(AssistUpgrade(0, "t1", false, false));
	KT1_CHECK(!AssistUpgrade(1, "t1", true, false));
	KT1_CHECK(!AssistUpgrade(1, "t2", false, false));
	KT1_CHECK(AssistUpgrade(1, "t2", true, false));
	KT1_CHECK(!AssistUpgrade(1, "t2", true, true));
}

KT1_CASE("INPUT-COPY-FLAGS", "copy and distribute keep source modifiers but recalculate Shift per recipient") {
	const Queue q{{10, 1, {1, 0, 2}, 64 | 32 | 8}, {10, 2, {2, 0, 3}, 128 | 16 | 4}};
	const auto replace = CopyPlan(q, {1}, false, false);
	KT1_CHECK(replace[0].orders[0].Options() == 64 && replace[0].orders[1].Options() == (128 | 32 | 16 | 4));
	const auto distribute = CopyPlan(q, {1, 2}, true, false);
	KT1_CHECK(distribute[0].orders[0].Options() == 64 && distribute[1].orders[0].Options() == (128 | 16 | 4));
	const auto append = CopyPlan(q, {1, 2}, true, true);
	KT1_CHECK(append[0].orders[0].Options() == (64 | 32) && append[1].orders[0].Options() == (128 | 32 | 16 | 4));
}

KT1_CASE("INPUT-COPY-TOGETHER", "units that get the same orders are named in one message") {
	const Queue q = {{10, 0, {1, 0, 1}}, {16, 0, {2, 0, 2}}};
	std::vector<int> army;
	for (int u = 1; u <= 200; ++u) army.push_back(u);
	const auto all = Together(CopyPlan(q, army, false, true));
	KT1_CHECK(all.size() == 1 && all[0].units == army && all[0].orders.size() == 2 && all[0].orders[0].shift);
	const auto spread = Together(CopyPlan({{10, 1, {1, 0, 1}}, {10, 2, {2, 0, 2}}}, {1, 2}, true, false));
	KT1_CHECK(spread.size() == 2 && spread[0].units == std::vector<int>{1} && spread[1].units == std::vector<int>{2});
	KT1_CHECK(Together({}).empty() && Together({{1, {}}}).empty());
}

KT1_CASE("INPUT-COPY", "a queue goes whole to every unit, or in turn; only the first order replaces") {
	const Queue q = {{10, 0, {1, 0, 1}}, {16, 0, {2, 0, 2}}, {20, 0, {9}}};
	const auto all = CopyPlan(q, {1, 2}, false, false);
	KT1_CHECK(all.size() == 2 && all[1].orders.size() == 3 && !all[1].orders[0].shift && all[1].orders[1].shift);
	const auto mixed = CopyPlan(q, {1, 2}, true, false);
	KT1_CHECK(mixed.size() == 2 && mixed[0].orders.size() == 3 && mixed[1].orders.size() == 3);
	KT1_CHECK(!mixed[1].orders[0].shift && mixed[1].orders[1].shift && mixed[1].orders[2].order.id == 20);
	const auto spread = CopyPlan({{10, 1, {}}, {10, 2, {}}, {10, 3, {}}}, {1, 2}, true, true);
	KT1_CHECK(spread.size() == 2 && spread[0].orders.size() == 2 && spread[1].orders.size() == 1 && spread[0].orders[0].shift);
	KT1_CHECK(CopyPlan(q, {1, 2, 3, 4}, true, false).size() == 4 && CopyPlan({}, {1}, false, false).empty());
	KT1_CHECK(WaypointIn(q, {3, 0, 3}) == std::optional<size_t>(0) && !WaypointIn(q, {30, 0, 30}));
	const Queue sameSpot = {{10, 1, {30, 0, 30}}, {-7, 2, {30, 0, 30, 1}}};
	KT1_CHECK(WaypointIn(sameSpot, {30, 0, 30}, -7) == std::optional<size_t>(1));
	KT1_CHECK(WaypointIn(sameSpot, {30, 0, 30}, 10) == std::optional<size_t>(0));
	KT1_CHECK(!WaypointIn(sameSpot, {30, 0, 30}, -8));
}

KT1_CASE("INPUT-COPY-BUILDS", "copy-queue.lua BuildMobile: an engineer's build orders go whole, in order, to every unit, each at its own place") {
	const Queue q = {{-7, 1, {100, 0, 200, 1}}, {10, 2, {5, 0, 5}}, {-9, 3, {300, 0, 400, 0}}};
	const auto all = CopyPlan(q, {4, 5}, false, false);
	KT1_CHECK(all.size() == 2);
	for (const auto& g: all) {
		KT1_CHECK(g.orders.size() == 3 && g.orders[0].order.id == -7 && g.orders[2].order.id == -9);
		KT1_CHECK(g.orders[0].order.params == (std::vector<float>{100, 0, 200, 1}) && g.orders[2].order.params[0] == 300);
		KT1_CHECK(!g.orders[0].shift && g.orders[1].shift && g.orders[2].shift);
	}
	const auto queued = CopyPlan(q, {4}, false, true);
	KT1_CHECK(queued[0].orders[0].shift);                           // Shift: added after the unit's own queue
}

KT1_CASE("INPUT-DISTRIBUTE", "11-110 each phase spreads across all units, in contiguous batches") {
	const Queue q = {{10, 1, {}}, {10, 2, {}}, {10, 3, {}}, {-10, 4, {}}, {-11, 5, {}}, {25, 6, {7}}, {25, 7, {7}}};
	const auto two = CopyPlan(q, {1, 2}, true, false);
	KT1_CHECK(two[0].orders.size() == 4 && two[1].orders.size() == 3);
	KT1_CHECK(two[0].orders[1].order.tag == 2 && two[1].orders[0].order.tag == 3);
	KT1_CHECK(two[0].orders[2].order.id == -10 && two[1].orders[1].order.id == -11);
	const auto five = CopyPlan(q, {1, 2, 3, 4, 5}, true, false);
	KT1_CHECK(five.size() == 5 && five[1].orders[0].order.tag == 1 && five[4].orders[0].order.tag == 3);
	KT1_CHECK(five[2].orders[1].order.id == -10 && five[3].orders[1].order.id == -11);
	const auto shared = CopyPlan({{40, 1, {7}}, {40, 2, {9}}, {15, 3, {}}, {15, 4, {}}}, {1, 2}, true, false);
	KT1_CHECK(shared[0].orders.size() == 4 && shared[1].orders.size() == 4);
	KT1_CHECK(shared[0].orders[0].order.tag == 2 && shared[1].orders[0].order.tag == 1);
	KT1_CHECK(CopyPlan(q, {}, true, false).empty());
}

KT1_CASE("INPUT-DISTRIBUTE-SEEN", "OR5a: another command on a target the phase has is left out and does not end it; a new phase forgets") {
	constexpr int ATTACK = 20, RECLAIM = 90;            // PARITY:distribute-queue.lua:84-122
	const auto one = CopyPlan({{ATTACK, 1, {7}}, {RECLAIM, 2, {7}}, {ATTACK, 3, {8}}}, {1}, true, false);
	KT1_CHECK(one[0].orders.size() == 2);               // one phase of two attacks: nothing is lost to the reclaim between
	for (const auto& o: one[0].orders) KT1_CHECK(o.order.id == ATTACK);
	const auto two = CopyPlan({{ATTACK, 1, {7}}, {RECLAIM, 2, {9}}, {RECLAIM, 3, {7}}, {RECLAIM, 4, {9}}}, {1}, true, false);
	KT1_CHECK(two[0].orders.size() == 3 && two[0].orders[1].order.tag == 2 && two[0].orders[2].order.tag == 3);
}

KT1_CASE("INPUT-DISTRIBUTE-TURNS", "DS-000200: teleports, unloads and missile orders go one to a unit, in turn") {
	for (const int cmd: {39260, 39510, 39511, 80}) {
		const Queue two = {{cmd, 1, {1, 0, 1}}, {cmd, 2, {2, 0, 2}}};
		const auto wide = CopyPlan(two, {1, 2, 3}, true, false);
		KT1_CHECK(wide[0].orders.size() == 1 && wide[1].orders.size() == 1 && wide[2].orders.size() == 1);
		KT1_CHECK(wide[0].orders[0].order.tag == 1 && wide[1].orders[0].order.tag == 2 && wide[2].orders[0].order.tag == 1);
		const Queue three = {{cmd, 1, {1, 0, 1}}, {cmd, 2, {2, 0, 2}}, {cmd, 3, {3, 0, 3}}};
		const auto few = CopyPlan(three, {1, 2}, true, false);
		KT1_CHECK(few[0].orders.size() == 1 && few[1].orders.size() == 1);
		KT1_CHECK(few[0].orders[0].order.tag == 1 && few[1].orders[0].order.tag == 2);
	}
}

KT1_CASE("INPUT-COPY-REISSUED", "DS-000200: a pause, a dive, a dock and a load are not copied; self-destruct and the rest are") {
	const auto kept = Reissued(Queue{{5, 1, {}}, {10, 2, {}}, {39403, 3, {}}, {39500, 4, {}}, {75, 5, {9}}, {76, 6, {9}}, {65, 7, {}}, {-3, 8, {}}});
	KT1_CHECK(kept.size() == 3 && kept[0].tag == 2 && kept[1].tag == 7 && kept[2].tag == 8);
	// PARITY:shared.lua:237-361 (OR5a): no ferry, no overcharge, no unload of one named passenger; an unload at a place is
	const auto more = Reissued(Queue{{39402, 1, {1, 0, 1}}, {105, 2, {9}}, {81, 3, {1, 0, 1, 9}}, {81, 4, {1, 0, 1}}, {80, 5, {1, 0, 1, 40}}});
	KT1_CHECK(more.size() == 2 && more[0].tag == 4 && more[1].tag == 5);
}

KT1_CASE("INPUT-DISTRIBUTE-LOAD", "DS-000200: the last run of load orders is boarded first, only the orders after it are spread") {
	const auto load = LoadFirst({{76, 1, {4}}, {10, 2, {}}, {76, 3, {7}}, {76, 4, {8}}, {76, 5, {7}}, {10, 6, {}}, {80, 7, {}}});
	KT1_CHECK(load && load->transports == (std::vector<int>{8, 7}));
	KT1_CHECK(load && load->rest.size() == 2 && load->rest[0].tag == 6 && load->rest[1].tag == 7);
	KT1_CHECK(!LoadFirst({{10, 1, {}}, {80, 2, {}}}));
	KT1_CHECK(LoadFirst({{76, 1, {7}}})->rest.empty());
}

KT1_CASE("INP-RALLY-STALE", "drag and delete require the original rally list including any guarding prefix") {
	const Order guard{25, 0, {18}}, a{10, 0, {100, 0, 200}}, b{10, 0, {300, 0, 400}};
	const HeldRally press{7, 1, {guard, a, b}};
	KT1_CHECK(press.Unchanged({guard, a, b}));
	KT1_CHECK(!press.Unchanged({a, b}));                  // the former A slot now addresses B
	KT1_CHECK(!press.Unchanged({a, a, b}));               // equal length and same point in that slot
	KT1_CHECK(!press.Unchanged({guard, b, a}));
	KT1_CHECK(!press.Unchanged({guard, {15, 0, a.params}, b}));
	KT1_CHECK(!press.Unchanged({}));
	const HeldRally target{7, 0, {guard, a, b}}, past{7, 3, {guard, a, b}};
	KT1_CHECK(!target.Unchanged(target.orders) && !past.Unchanged(past.orders));
}

KT1_CASE("INPUT-RALLY-HOLDERS", "DS-000208: a rally edit reaches every factory and product with that order at that place, wherever it is in its list") {
	const Point at{100, 0, 200};
	const std::vector<std::pair<int, Queue>> lists = {
		{1, {{10, 0, {50, 0, 50}}, {10, 0, {100, 0, 200}}}},           // the other factory of the selection
		{2, {{10, 7, {101, 5, 199}}, {15, 8, {300, 0, 300}}}},         // a product, its first order done
		{3, {{15, 9, {100, 0, 200}}}},                                 // another order at the place
		{4, {{10, 3, {50, 0, 50}}, {10, 4, {400, 0, 200}}}},           // the same order kinds, another place
		{5, {{25, 0, {12}}}}, {6, {}}};                                // a guard rally, no orders
	const auto matches = [&](const Point& pos) {
		std::vector<HeldRally> found;
		for (const auto& [unit, orders]: lists)
			if (auto h = SharedRally(orders, unit, WaypointKey{10, pos})) found.push_back(std::move(*h));
		return found;
	};
	const auto held = matches(at);
	KT1_CHECK_EQ(held.size(), size_t(2));
	KT1_CHECK(held[0].unit == 1 && held[0].index == 1);
	KT1_CHECK(held[1].unit == 2 && held[1].index == 0);
	KT1_CHECK(matches({0, 0, 0}).empty());
}

KT1_CASE("INP-RALLY-RELEASE", "drag and delete skip a product that already finished the grabbed visit") {
	const KT1::Core::OrderGeom::FormationCentres centres;
	const Order a{10, 0, {100, 0, 200}}, b{10, 0, {300, 0, 400}};
	const Queue route{a, b, a}, product{{10, 8, a.params}, {10, 9, b.params}, {10, 10, a.params}};
	const auto first = PointKey(route, 0, 1, RallyPositions{}, 0);
	KT1_CHECK(first.after == 1);
	const auto held = SharedWaypoint(product, 2, first, centres, 8);
	KT1_CHECK(held && held->tag == 8 && held->later == 1);
	if (!held) return;
	const Queue advanced{product[1], product[2]};
	KT1_CHECK(!SharedWaypoint(advanced, 3, first, centres, 8));
	KT1_CHECK(!held->Find(advanced, 10));   // the first A completed during the drag
	KT1_CHECK(!SharedWaypoint({product[0], product[1], {10, 10, a.params, 8}}, 2, first, centres, 8));
	KT1_CHECK(EditsRallies(true, true) && EditsRallies(true, false));
	const auto peer = SharedRally({b, a, b, a}, 4, first);
	KT1_CHECK(peer && peer->index == 1 && peer->Unchanged({b, a, b, a}));
	KT1_CHECK(peer && !peer->Unchanged({b, a, b}));
	KT1_CHECK(!SharedRally({b, a}, 5, first));
}

KT1_CASE("INP-RALLY-REVERSE", "an inherited return visit drags the last rally visit but never deletes the rally") {
	const KT1::Core::OrderGeom::FormationCentres centres;
	const Order a{10, 0, {100, 0, 200}}, b{10, 0, {300, 0, 400}};
	const Queue product{{10, 9, b.params}, {10, 10, a.params}};
	const auto last = PointKey(product, 1, 2, centres, 8);
	const auto held = SharedRally({a, b, a}, 1, last);
	KT1_CHECK(EditsRallies(false, false) && held && held->index == 2);
	KT1_CHECK(!EditsRallies(false, true));
	KT1_CHECK(!SharedRally({{15, 0, a.params}}, 3, last));
	KT1_CHECK(!SharedRally({a, b, a}, 1, WaypointKey{10, last.mark, true}));
}

KT1_CASE("INPUT-CAMERA", "limits follow the view and the map; keys and the turn stay in range") {
	const CamValues v;
	const auto wide = LimitsOf(v, 1600, 900, 8192, 8192), tall = LimitsOf(v, 900, 1600, 8192, 8192);
	KT1_CHECK(wide.dMax > 0 && tall.fov > wide.fov && tall.margin < wide.margin);
	KT1_CHECK(KeyZoom(v, 100, 1000, 0, -1, true) == 100.0f && Near(KeyZoom(v, 100, 1000, 0, 1, false), 100.0f + 0.03f * 900.0f, 0.01f));
	KT1_CHECK(EaseTurn(1, 1.001f, 0.016f, 0.035f) == 1.001f && EaseTurn(0, 1, 0.016f, 0.035f) > 0 && EaseTurn(0, 1, 0.016f, 0.035f) < 1 && EaseTurn(0, 1, 0.016f, 0) == 1);
	KT1_CHECK(Near(WrapAngle(7), 7 - 2 * std::numbers::pi_v<float>) && Near(WrapAngle(-4), -4 + 2 * std::numbers::pi_v<float>));
	KT1_CHECK(IconAlpha(1000) == 0 && IconAlpha(1040) == 1 && FarShare(1500, 9000) == 0 && FarShare(9000, 9000) == 1);
	KT1_CHECK(RingAlpha(0) == 1 && RingAlpha(1) == 0.9f && RingWidth(2, 1) > RingWidth(2, 0));   // PARITY:UI19 far out: still there, and thicker
}

KT1_CASE("INPUT-NORTH-UP", "without the option the look key's turn goes back and the rotate keys' stays; with it both go back, free camera or not") {
	KT1_CHECK(TurnsBack(false, false, false) && !TurnsBack(false, false, true));
	KT1_CHECK(!TurnsBack(false, true, false) && !TurnsBack(false, true, true));
	KT1_CHECK(TurnsBack(true, false, true) && TurnsBack(true, true, false) && TurnsBack(true, true, true));
}

KT1_CASE("INPUT-OVERLAY-ZOOM", "floating labels and ping rings hide from the chosen width on, never at 0") {
	KT1_CHECK(!OverlaysHidden(149.9f, 150.0f) && OverlaysHidden(150.0f, 150.0f) && !OverlaysHidden(9000.0f, 0.0f));
}

KT1_CASE("INPUT-ICON-LOOK", "CAM-003: lines and ghosts take the far look at the icons' own view width, 130 map units, at every aspect") {
	const KT1::Core::IconLexicon::IconConfig icons;
	constexpr float ELMOS = 8.0f;
	KT1_CHECK_EQ(ICON_SWITCH, icons.view.switch_zoom * ELMOS);
	for (const float aspect : {0.75f, 1.0f, 16.0f / 9.0f, 32.0f / 9.0f}) {
		const float seen = std::min(1.0f, aspect);   // a tall view shows less than its zoom
		const auto look = [&](float width) { return IconAlpha(CameraZoom{width * ELMOS / seen, 60.0f, aspect}.Measure()); };
		KT1_CHECK(look(129.5f) == 0.0f && look(130.5f) == 1.0f);
	}
	// the eye distance is less than the width: at a width of 140 it is still below the switch
	const CameraZoom between{140.0f * ELMOS, 60.0f, 16.0f / 9.0f};
	KT1_CHECK(IconAlpha(between.Eye()) == 0.0f && IconAlpha(between.Measure()) == 1.0f);
	KT1_CHECK(IconAlpha(1200.0f, 1300.0f) == 0.0f && IconAlpha(1300.0f, 1300.0f) == 1.0f);   // a detail option that moves the switch
}

KT1_CASE("INPUT-CAMERA-SHOT", "camera follows visible samples only and drops cached positions when the viewer narrows") {
	CameraShot shot;
	shot.ChangeViewer(0, false);
	shot.Start(0, 22, 1.0f);
	KT1_CHECK(shot.Advance(22, true, 0.25f));
	KT1_CHECK(!shot.Advance(22, false, 0.5f) && shot.id == 0);
	KT1_CHECK(shot.Advance(22, true, 0.25f) && shot.hold == 1.0f);
	KT1_CHECK(!shot.Advance(23, true, 0.75f) && shot.id == 0);
	KT1_CHECK(!shot.Advance(23, true, 0.25f) && shot.id < 0);
	shot.Start(7, 25, 3.0f);
	KT1_CHECK(shot.ChangeViewer(1, false) && shot.id < 0);
	shot.ChangeViewer(1, true);
	shot.Start(7, 25, 3.0f);
	KT1_CHECK(shot.ChangeViewer(1, false) && shot.id < 0);
}

KT1_CASE("INPUT-CAMERA-OPTIONS", "migrate old multipliers without multiplying an absolute wheel setting twice") {
	KT1_CHECK(LegacyCameraValue(1.0f, 40, true) == 40 && LegacyCameraValue(2.0f, 40, true) == 80);
	KT1_CHECK(LegacyCameraValue(0.75f, 40, true) == 30 && LegacyCameraValue(75, 40, true) == 75);
	KT1_CHECK(LegacyCameraValue(2.0f, 90, false) == 180 && LegacyCameraValue(1.5f, 80, false) == 120);
}

KT1_CASE("INPUT-KEY-TURN", "normal speed, neutral Ctrl and acceleration cover the whole rotation menu") {
	const float turn = KeyboardTurnRate(90, 2, 1, 1, false);
	KT1_CHECK(Near(turn, std::numbers::pi_v<float> / 2));
	KT1_CHECK(Near(KeyboardTurnRate(90, 1.98f, 1, 0.5f, true), turn));
	KT1_CHECK(Near(KeyboardTurnRate(90, 2, 1, 1, true), turn * 2));
	KT1_CHECK(Near(KeyboardTurnRate(90, 2, 10, 5, true), turn * 100, 0.001f));
	KT1_CHECK(Near(KeyboardTurnRate(90, 2, 0.1f, 5, false), turn * 0.1f));
}

KT1_CASE("INPUT-ZOOMLOCK", "lock_zoom gates wheel notches only; keys pass and a second toggle restores the wheel") {
	ZoomLock lock;
	KT1_CHECK(!lock.on && lock.Gate(-1, true) == -1 && lock.Gate(1, true) == 1);   // 1: unlocked, the wheel passes
	lock.Toggle();
	KT1_CHECK(lock.on && lock.Gate(-2.5f, true) == 0.0f && lock.Gate(-2.5f, false) == -2.5f);   // 2: locked, wheel gated, key passes
	lock.Toggle();
	KT1_CHECK(!lock.on && lock.Gate(-2.5f, true) == -2.5f);   // 3: unlocked again, the wheel passes
}

KT1_CASE("INPUT-RIGHTCLICK-CAPTURE", "a right click on a finished capturable enemy takes Capture, never a nanoframe or a vetoed unit") {
	{   // PARITY:OR1e faf-re CWldSession.cpp:15578-15657
		FriendFacts f;
		f.canAssist = f.canRepair = f.canGuard = true;             // an engineer; canAssist: the target is going up
		f.beingBuilt = f.mobile = true;
		KT1_CHECK(RightClickFriend(f) == FriendClick::Repair);     // a tank going up
		f.mobile = false;
		KT1_CHECK(RightClickFriend(f) == FriendClick::Repair);     // a generator going up
		f.factoryOrSilo = true;
		KT1_CHECK(RightClickFriend(f) == FriendClick::Guard);      // a factory going up
		f.beingBuilt = f.canAssist = false;
		KT1_CHECK(RightClickFriend(f) == FriendClick::Guard);      // finished and damaged
		f.canLoad = true;
		KT1_CHECK(RightClickFriend(f) == FriendClick::Load);
		f.canLoad = f.canGuard = false;
		KT1_CHECK(RightClickFriend(f) == FriendClick::Repair);     // no guard to give
	}
	KT1_CHECK(RightClickCapture(true, true, false, false));
	KT1_CHECK(!RightClickCapture(false, true, false, false) && !RightClickCapture(true, false, false, false));
	KT1_CHECK(!RightClickCapture(true, true, true, false) && !RightClickCapture(true, true, false, true));
}

KT1_CASE("INPUT-MINIMAP-ARMED-UNIT", "an armed unit-target order on the overview map takes the unit under the click, by its side") {
	constexpr int MOVE = 10, ATTACK = 20, GUARD = 25, REPAIR = 40, RECLAIM = 90, CAPTURE = 130;
	KT1_CHECK(ArmedTakesUnit(CAPTURE, false) && !ArmedTakesUnit(CAPTURE, true));
	KT1_CHECK(!ArmedTakesUnit(ATTACK, false) && !ArmedTakesUnit(ATTACK, true));   // OR5b: always the ground
	KT1_CHECK(ArmedTakesUnit(REPAIR, true) && !ArmedTakesUnit(REPAIR, false));
	KT1_CHECK(ArmedTakesUnit(GUARD, true) && !ArmedTakesUnit(GUARD, false));
	KT1_CHECK(ArmedTakesUnit(RECLAIM, true) && ArmedTakesUnit(RECLAIM, false));
	KT1_CHECK(!ArmedTakesUnit(MOVE, false) && !ArmedTakesUnit(MOVE, true));   // a point order stays a point
}

KT1_CASE("INPUT-MINIMAP-SMART-UNIT", "DS-000177: an unarmed right click on the overview map gives the main view's order for the unit, else a move") {
	constexpr int STOP = 0, MOVE = 10, FIGHT = 16, ATTACK = 20, GUARD = 25, REPAIR = 40, LOAD_ONTO = 76, RECLAIM = 90, CAPTURE = 130;
	for (const int order: {ATTACK, GUARD, REPAIR, LOAD_ONTO, RECLAIM, CAPTURE}) {
		KT1_CHECK(MapSmartOrder(false, order) == order);
		KT1_CHECK(!MapSmartOrder(true, order));   // the lone selected unit under its own click moves
	}
	KT1_CHECK(!MapSmartOrder(false, MOVE) && !MapSmartOrder(false, FIGHT) && !MapSmartOrder(false, STOP));
	KT1_CHECK(!MapSmartOrder(false, std::nullopt));   // no order the selection can take on that unit
}

KT1_CASE("INPUT-CURSOR-LOAD-OWN", "team-sharing gap 5: the load order takes my own unit, not an ally's") {
	OrderIds c{20, 105, 130, 90, 40, 75};
	TargetFacts mine, ally;
	mine.kind = ally.kind = HoverKind::Unit;
	mine.allied = ally.allied = mine.hasDef = ally.hasDef = mine.canLoad = ally.canLoad = true;
	mine.own = true;
	KT1_CHECK(ValidTarget(c.load, c, mine, true) == true && ValidTarget(c.load, c, ally, true) == false);
}

KT1_CASE("INPUT-CURSOR", "what an armed order takes and which cursor shows") {
	OrderIds c{20, 105, 130, 90, 40, 75};
	TargetFacts ally, enemy, rock;
	ally.kind = enemy.kind = HoverKind::Unit;
	ally.allied = ally.hasDef = ally.repairable = ally.reclaimable = true;
	enemy.hasDef = enemy.capturable = true;
	rock.kind = HoverKind::Feature;
	rock.featureReclaimable = true;
	KT1_CHECK(ValidTarget(c.attack, c, enemy, true) == true && ValidTarget(c.attack, c, ally, true) == false && !ValidTarget(c.attack, c, rock, true));
	CursorFacts cursor;
	cursor.hover = true;
	KT1_CHECK(PickCursor(cursor).empty());
	cursor.hostile = true;
	cursor.valid = false;
	KT1_CHECK(PickCursor(cursor) == "notallowed");
	cursor.valid = true;
	KT1_CHECK(PickCursor(cursor) == "Attack");
	cursor.active = c.attack;
	cursor.valid = ValidTarget(c.attack, c, ally, true);
	KT1_CHECK(PickCursor(cursor) == "notallowed");
	KT1_CHECK(ValidTarget(c.repair, c, ally, true) == true && ValidTarget(c.repair, c, enemy, true) == false);
	KT1_CHECK(ValidTarget(c.reclaim, c, rock, true) == true && ValidTarget(c.capture, c, enemy, true) == true && ValidTarget(c.capture, c, ally, true) == false);
	TargetFacts flying = ally;                // DS-000163
	flying.airborne = true;
	KT1_CHECK(ValidTarget(c.reclaim, c, ally, true) == true && ValidTarget(c.reclaim, c, flying, true) == false);
	KT1_CHECK(Classify({.transported = true, .allied = true}) == HoverKind::None && Classify({.radar = true}) == HoverKind::Contact);
	KT1_CHECK(Classify({.los = true, .cloaked = true}) == HoverKind::None && Classify({.los = true}) == HoverKind::Unit);
	KT1_CHECK(CursorName("attack_ground_red") == "SpAttackGroundRed");
	KT1_CHECK(CursorSize(1080, 1) == 48 && CursorSize(600, 1) == 32 && CursorSize(2160, 1) == 64);
	KT1_CHECK(std::string(ShotCursor(nullptr, 1.0f, ShotTarget::Mobile, 1)) == "SpShotUnknown");
}

KT1_CASE("INPUT-MINIMAP-PIXEL", "Move, drag and wheel use the native top row and all four turns") {
	// L24926: a press at (143,385) in a moved 306px box starting at (9,165).
	const auto [x, y] = MapPixelFractions(143 - 9, 385 - 165, 306, 306);
	const auto [wx, wz] = MapFractions(x, y, 0);
	KT1_CHECK(std::abs(wx * 4096 - 1793.673f) < 0.01f && std::abs(wz * 4096 - 1137.778f) < 0.01f);
	KT1_CHECK(MapPixelFractions(0, 7, 16, 8) == std::make_pair(0.0f, 1.0f));
	KT1_CHECK(MapPixelFractions(15, 0, 16, 8) == std::make_pair(0.9375f, 0.125f));
	KT1_CHECK(MapPixelFractions(-1, 9, 16, 8) == std::make_pair(0.0f, 1.0f));
	KT1_CHECK(MapPixelFractions(16, -1, 16, 8) == std::make_pair(1.0f, 0.0f));
	const auto [a, b] = MapPixelFractions(4, 6, 16, 8);
	KT1_CHECK(MapFractions(a, b, 0) == std::make_pair(0.25f, 0.125f));
	KT1_CHECK(MapFractions(a, b, 1) == std::make_pair(0.875f, 0.25f));
	KT1_CHECK(MapFractions(a, b, 2) == std::make_pair(0.75f, 0.875f));
	KT1_CHECK(MapFractions(a, b, 3) == std::make_pair(0.125f, 0.75f));
}
KT1_CASE("INPUT-MINIMAP-ROTATION", "18-050 and 18-053: a click maps back to the same unit under all quarter turns") {
	const auto point = std::pair{0.25f, 0.125f};
	KT1_CHECK(MapFractions(0.25f, 0.875f, 0) == point);
	KT1_CHECK(MapFractions(0.125f, 0.25f, 1) == point);
	KT1_CHECK(MapFractions(0.75f, 0.125f, 2) == point);
	KT1_CHECK(MapFractions(0.875f, 0.75f, 3) == point);
	KT1_CHECK(MapFractions(1.5f, -0.2f, 1) == std::make_pair(0.0f, 1.0f));
}
KT1_CASE("INPUT-MINIMAP-DRAG", "18-050: capture through release, with no double click after a drag or a hide") {
	MapGesture gesture;
	KT1_CHECK(!gesture.Move(20, 20) && !gesture.Release(20, 20));
	KT1_CHECK(!gesture.Press(20, 20, 0, 6));
	KT1_CHECK(gesture.Move(-50, 200) && gesture.Move(20, 20));
	KT1_CHECK(gesture.Release(20, 20) && !gesture.Move(80, 80));
	KT1_CHECK(!gesture.Press(20, 20, 0.1f, 6));
	KT1_CHECK(gesture.Release(20, 20));
	KT1_CHECK(!gesture.Press(100, 100, 0.2f, 6));
	KT1_CHECK(gesture.Release(100, 100));
	KT1_CHECK(gesture.Press(102, 98, 0.3f, 6));
	KT1_CHECK(gesture.Move(120, 80) && gesture.Release(120, 80));
	KT1_CHECK(!gesture.Press(120, 80, 0.4f, 6));
	gesture.Cancel();
	KT1_CHECK(!gesture.Release(121, 81) && !gesture.Press(120, 80, 0.5f, 6));
	KT1_CHECK(gesture.Release(120, 80));
	KT1_CHECK(!gesture.Press(120, 80, 1.0f, 6));
}

KT1_CASE("INPUT-RING-SCOPE", "a selected or hovered unit shows its rings without the military overlay, which only adds other units") {
	const Filters on{" direct build radar -all "};
	const auto off = ScopeOf(on, false, false, true);
	KT1_CHECK(off.selected && off.hovered && off.preview && off.Any());
	KT1_CHECK(!off.overlay && !off.all && !off.intelAll);          // other units need the toggle
	const auto toggled = ScopeOf(on, true, false, true);
	KT1_CHECK(toggled.selected && toggled.hovered && toggled.preview && toggled.overlay && toggled.intelAll && !toggled.all);
	KT1_CHECK(ScopeOf(Filters{" direct "}, true, false, false).all && !ScopeOf(Filters{" direct "}, false, false, false).all);
	KT1_CHECK(!ScopeOf(Filters{}, true, false, false).all);        // no saved filters: the panel's default is off
	const auto noHover = ScopeOf(Filters{" direct -hovered "}, false, false, false);
	KT1_CHECK(noHover.selected && !noHover.hovered && noHover.preview);
	KT1_CHECK(!ScopeOf(on, false, true, true).Any());              // HudRingsOnSelect 0
	KT1_CHECK(ScopeOf(on, true, true, false).hovered);
}
KT1_CASE("INPUT-RINGS", "roles, filters and the outline of merged rings") {
	KT1_CHECK(WeaponRole("air", "", "", false) == "antiair" && WeaponRole("under water", "", "", false) == "antinaval");
	KT1_CHECK(WeaponRole("land,air", "high", "", false) == "indirect" && WeaponRole("land", "", "", false) == "direct");
	KT1_CHECK(OverlayRole("incoming rocket,incoming strategic rocket", "", "", false, false) == "defence");
	KT1_CHECK(OverlayRole("incoming torpedo", "", "", false, false) == "defence");
	KT1_CHECK(OverlayRole("", "", "", false, true) == "defence");
	KT1_CHECK(OverlayRole("air", "", "", false, false) == "antiair");
	KT1_CHECK(FilterOf("direct", true) == "defence" && FilterOf("jam", false) == "counter" && std::string(SectionOf("omni")) == "intel");
	const Filters f{" direct +mil -hovered "};
	KT1_CHECK(f.Shown("direct") && !f.Shown("radar") && f.Merged("direct") && !f.Merged("radar") && !f.When("hovered") && f.When("selected") && f.Any());
	KT1_CHECK(Filters{}.Shown("radar") && !Filters{" +mil "}.Any());
	KT1_CHECK(HoverRange(2, 2) && !HoverRange(2, 3) && !HoverRange(-1, -1));
	KT1_CHECK(RingsShown(true, false, true) && !RingsShown(false, false, true));   // the overlay off: only the selected and the hovered unit
	KT1_CHECK(RingsShown(true, true, false) && RingsShown(false, true, false));    // on: every own unit
	KT1_CHECK(!RingsShown(true, false, false));                                    // HudRingsOnSelect=0
	KT1_CHECK(OverlayRange(false, false) && !OverlayRange(false, true) && OverlayRange(true, true));   // RNG-11: a building site
	KT1_CHECK_EQ(InnerWidth(2.0f), 1.0f);
	const Rgb red = RgbOf(0xFF2C2C);                               // PARITY:UI19 rangeoverlayparams.lua: ff2c2c, ff5253, ff6363, within 2 of 255
	const auto near = [](float have, int want) { return std::abs(have * 255.0f - static_cast<float>(want)) <= 2.0f; };
	KT1_CHECK(Shade(red, RingStep::Overlay) == red);
	KT1_CHECK(Shade(red, RingStep::Selected)[0] == 1.0f && near(Shade(red, RingStep::Selected)[1], 0x53));
	KT1_CHECK(near(Shade(red, RingStep::Hovered)[2], 0x63));
	KT1::Core::HudKit::Def builder;
	builder.builder = builder.canMove = true;
	builder.speed = 1.0f;
	builder.options = 1;
	KT1_CHECK(BuildRing(builder) && !f.Shown("build") && Filters{" build "}.Shown(FilterOf("build", false)));
	// a T1 engineer: 5 map units of build distance, one square of its own, one of the target
	KT1_CHECK_EQ(BuildRingRadius(builder, 40.0f, 8.0f), 56.0f);   // UEL0105: 7 map units, footprint 1
	KT1_CHECK_EQ(BuildRingRadius(builder, 40.0f, 64.0f), 112.0f); // a long body counts its whole named footprint, as its reach does
	KT1_CHECK_EQ(BuildRingRadius(builder, 0.0f, 8.0f), 0.0f);
	builder.params["spc_unit_builder"] = "1";
	KT1_CHECK(!BuildRing(builder));
	KT1_CHECK_EQ(BuildRingRadius(builder, 40.0f, 8.0f), 0.0f);
	builder.params.clear();
	builder.immobile = true;
	KT1_CHECK(!BuildRing(builder));   // stock draws static builder ranges
	KT1_CHECK_EQ(BuildRingRadius(builder, 24.0f, 40.0f), 0.0f);    // a factory
	builder.params["spc_station_reach"] = "15";                   // an engineering station: its reach, from the centre
	KT1_CHECK_EQ(BuildRingRadius(builder, 120.0f, 16.0f), 120.0f);
	builder.params.clear();
	builder.params["spc_assist_range"] = "25";                    // one that works through drones: the range of its help
	KT1_CHECK_EQ(BuildRingRadius(builder, 64.0f, 16.0f), 200.0f);
	KT1::Core::HudKit::Def pad;                                    // T1-AIRPAD-A builds nothing: UEB5202_unit.bp:9
	KT1_CHECK_EQ(BuildRingRadius(pad, 0.0f, 0.0f), 0.0f);
	pad.params["ring_misc"] = "300";
	KT1_CHECK_EQ(BuildRingRadius(pad, 0.0f, 0.0f), 2400.0f);
	pad.builder = pad.canMove = true;                              // a carrier is a factory with a build distance of its own
	pad.factory = true;
	KT1_CHECK_EQ(BuildRingRadius(pad, 40.0f, 24.0f), 2400.0f);
	KT1::Core::HudKit::Def dome;
	KT1_CHECK_EQ(ShieldRingRadius(dome), 0.0f);
	dome.params = {{"shd_kind", "bubble"}, {"shd_radius", "13"}};   // UEB4202_unit.bp:51: ShieldSize 26
	KT1_CHECK_EQ(ShieldRingRadius(dome), 104.0f);
	dome.params["shd_by_upgrade"] = "1";                          // a commander's, from an upgrade
	KT1_CHECK_EQ(ShieldRingRadius(dome), 0.0f);
	std::vector<RangeRing> rings(3);
	rings[0].r = rings[1].r = 100;
	rings[1].x = 100;
	rings[2].r = 10;                          // inside the first
	const auto arcs = Outline({&rings[0], &rings[1], &rings[2]});
	float length = 0;
	for (const auto& a: arcs) length += (a.to - a.from) * a.r;
	KT1_CHECK(Near(length, 2 * 100 * 2 * std::numbers::pi_v<float> * 2 / 3, 1.0f));
	KT1_CHECK(Outline({&rings[0], &rings[0]}).size() == 1);
	std::vector<RingEdge> whole;
	for (size_t i = 0; i < rings.size(); ++i) WholeRingEdges(whole, i, rings[i]);
	KT1_CHECK(RingAt(rings, whole, 95, 0) == &rings[0] && RingAt(rings, whole, 0, 60) == nullptr);
}

KT1_CASE("INPUT-RING-LABEL-MERGE", "label visible arcs, including their joins, holes, whole hover and combined intel") {
	std::vector<RangeRing> rings(2);
	rings[0].r = rings[1].r = 100;
	rings[1].x = 60;
	auto edges = LayerEdges({{0, 0, 0, 100}, {60, 0, 0, 100}});
	const auto at = [&](float x, float z) { return RingAt(rings, edges, x, z); };
	KT1_CHECK(at(-100, 0) == &rings[0] && at(160, 0) == &rings[1]);
	KT1_CHECK(at(100, 0) == nullptr);
	KT1_CHECK(at(30, 85) != nullptr && at(30, -85) != nullptr);   // 10.394 from either join
	KT1_CHECK(at(30, 81) == nullptr && at(30, -81) == nullptr);   // 14.394
	KT1_CHECK(at(-114, 0) == &rings[0] && at(-115, 0) == nullptr);
	WholeRingEdges(edges, 0, rings[0]);   // additional whole ring on hover
	KT1_CHECK(at(100, 0) == &rings[0]);
	rings[1].inner = 70;
	edges = LayerEdges({{0, 0, 0, 100}, {60, 0, 70, 100}});
	KT1_CHECK(at(100, 0) == &rings[0] && at(130, 0) == &rings[1]);
	rings[1].inner = 0;
	edges.clear();
	KT1_CHECK(at(-100, 0) == nullptr);
	for (const auto& a: Outline({&rings[1], &rings[0]}))
		edges.push_back({1 - a.source, false, a.from, a.to});
	KT1_CHECK(at(100, 0) == nullptr && at(-100, 0) == &rings[0] && at(160, 0) == &rings[1]);
}

KT1_CASE("INPUT-RING-LABEL-ENDS", "the 14-elmo tolerance includes either clipped endpoint across the zero-angle seam") {
	std::vector<RangeRing> rings(1);
	rings[0].r = 100;
	for (const bool below: {false, true}) {
		const float z = below ? 14.0f : -14.0f;
		const float start = below ? Merge::TURN - 1.0f : 0.0f;
		const float end = below ? Merge::TURN : 1.0f;
		const std::vector<RingEdge> clipped{{0, false, start, end}};
		KT1_CHECK(RingAt(rings, clipped, 100, z) == &rings[0]);
		KT1_CHECK(RingAt(rings, clipped, 100, z * 1.001f) == nullptr);
	}
}

KT1_CASE("INPUT-RING-LABEL-SCOPE", "overlay, placement and hover label only edges submitted for the current view") {
	std::vector<RangeRing> rings(3);
	rings[0].r = 100;
	rings[1].r = 200;
	rings[2].r = 300;
	rings[2].inner = 150;
	const auto scope = ScopeOf(Filters{" direct "}, true, false, false);
	KT1_CHECK(scope.overlay && scope.preview && scope.hovered);
	// Only the ally contributed its overlay edge. The hostile trace must not supply a whole ring.
	auto edges = LayerEdges({{0, 0, 0, rings[0].r}});
	if (scope.hovered && HoverRange(2, 3)) WholeRingEdges(edges, 1, rings[1]);
	KT1_CHECK(RingAt(rings, edges, 100, 0) == &rings[0]);
	KT1_CHECK(RingAt(rings, edges, 200, 0) == nullptr);
	if (scope.preview) WholeRingEdges(edges, 2, rings[2]);
	KT1_CHECK(RingAt(rings, edges, 150, 0) == &rings[2] && RingAt(rings, edges, 300, 0) == &rings[2]);
	KT1_CHECK(RingAt(rings, edges, 200, 0) == nullptr);
	edges.clear();
	KT1_CHECK(RingAt(rings, edges, 100, 0) == nullptr && RingAt(rings, edges, 150, 0) == nullptr);
	// Equal-distance ties still prefer the last original source even if filters drew in reverse order.
	rings[1].r = 100;
	WholeRingEdges(edges, 1, rings[1]);
	WholeRingEdges(edges, 0, rings[0]);
	KT1_CHECK(RingAt(rings, edges, 100, 0) == &rings[1]);
}

KT1_CASE("INPUT-RINGS-MERGE", "PARITY (the original's range renderer): a layer's rings show only their joint outline; a minimum-range hole stays open") {
	constexpr float TURN = 2 * std::numbers::pi_v<float>;
	const auto length = [](const std::vector<RingBand>& b, const std::vector<RingEdge>& edges) {
		float sum = 0;
		for (const auto& e: edges) sum += (e.to - e.from) * (e.inner ? b[e.band].inner : b[e.band].outer);
		return sum;
	};
	std::vector<RingBand> two{{0, 0, 0, 100}, {100, 0, 0, 100}, {0, 0, 0, 10}};   // the small one is inside the first
	KT1_CHECK(Near(length(two, LayerEdges(two)), 2 * 100 * TURN * 2 / 3, 1.0f));
	const std::vector<RingBand> twins{{5, 5, 0, 50}, {5, 5, 0, 50}};
	const auto t = LayerEdges(twins);
	KT1_CHECK(t.size() == 1 && t[0].band == 0 && Near(length(twins, t), 50 * TURN, 0.01f));
	const std::vector<RingBand> hole{{0, 0, 50, 100}, {0, 0, 0, 20}, {75, 0, 0, 10}};   // the second sits in the hole, the third in the band
	KT1_CHECK(Near(length(hole, LayerEdges(hole)), (100 + 50 + 20) * TURN, 0.1f));
	const std::vector<RingBand> filled{{0, 0, 50, 100}, {0, 0, 0, 60}};   // the second fills the hole: only the outer edge is left
	const auto f = LayerEdges(filled);
	KT1_CHECK(f.size() == 1 && !f[0].inner && Near(length(filled, f), 100 * TURN, 0.1f));
	KT1_CHECK(LayerEdges({}).empty());
	// a blob: every edge drawn lies outside every other band, and every point of the union's boundary is drawn
	std::vector<RingBand> blob;
	unsigned seed = 7;
	const auto next = [&seed]() { seed = seed * 1103515245u + 12345u; return static_cast<float>((seed >> 8) & 0xFFFF) / 65535.0f; };
	for (int i = 0; i < 300; ++i) blob.push_back({next() * 600, next() * 600, i % 5 == 0 ? 20 + next() * 20 : 0.0f, 60 + next() * 90});
	const auto inside = [&](size_t self, float x, float z) {
		for (size_t j = 0; j < blob.size(); ++j) {
			if (j == self) continue;
			const float d = std::hypot(x - blob[j].x, z - blob[j].z);
			if (d < blob[j].outer - 0.01f && d > blob[j].inner + 0.01f) return true;
		}
		return false;
	};
	const auto edges = LayerEdges(blob);
	bool outside = true;
	for (const auto& e: edges) {
		const auto& b = blob[e.band];
		const float r = e.inner ? b.inner : b.outer, a = (e.from + e.to) / 2;
		if (e.to - e.from > 1e-3f && inside(e.band, b.x + std::cos(a) * r, b.z + std::sin(a) * r)) outside = false;
	}
	KT1_CHECK(outside);
	size_t open = 0, found = 0;
	for (size_t i = 0; i < blob.size(); ++i)
		for (int k = 0; k < 64; ++k) {
			const float a = (k + 0.5f) * TURN / 64;
			const float px = blob[i].x + std::cos(a) * blob[i].outer;
			const float pz = blob[i].z + std::sin(a) * blob[i].outer;
			if (inside(i, px, pz)) continue;
			++open;
			for (const auto& e: edges) if (e.band == i && !e.inner && a >= e.from && a <= e.to) { ++found; break; }
		}
	KT1_CHECK(open > 0 && found == open);
	std::vector<RingBand> big;                    // 2,000 units in one place: the outline is short
	for (int i = 0; i < 2000; ++i) big.push_back(RingBand{float(next() * 400), float(next() * 400), 0.0f, 120.0f});
	KT1_CHECK(LayerEdges(big).size() < 200);
}

KT1_CASE("INPUT-RINGS-KEPT", "DESIGN: a layer's outline worked out a few times a second; the arcs go with their units in between") {
	constexpr float EVERY = 0.25f;
	const auto same = [](const std::vector<RingEdge>& a, const std::vector<RingEdge>& b) {
		return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const RingEdge& p, const RingEdge& q) {
			return p.band == q.band && p.inner == q.inner && p.from == q.from && p.to == q.to;
		});
	};
	KeptOutline kept;
	std::vector<RingBand> bands{{0, 0, 0, 100}, {100, 0, 50, 100}, {400, 0, 0, 100}};
	std::vector<int> units{3, 7, 9};
	const auto first = LayerEdges(bands);
	KT1_CHECK(same(kept.Edges(bands, units, 10.0f, EVERY, true), first));
	bands[1].x = 120;                        // on the move: the old angles, round the place of now
	KT1_CHECK(same(kept.Edges(bands, units, 10.2f, EVERY, true), first));
	KT1_CHECK(same(kept.Edges(bands, units, 10.3f, EVERY, true), LayerEdges(bands)));   // the time is up
	KT1_CHECK(same(kept.Edges(bands, units, 99.0f, EVERY, true), LayerEdges(bands)));   // nothing moved since
	KT1_CHECK(!same(first, LayerEdges(bands)));
	// the first unit dies and a new one comes that may wait: the dead one's arcs go, the others keep theirs at their new numbers
	bands[1].x = 121;
	KT1_CHECK(same(kept.Edges(bands, units, 99.4f, EVERY, true), LayerEdges(bands)));
	const auto full = LayerEdges(bands);
	const std::vector<RingBand> later{bands[1], bands[2], {900, 0, 0, 100}};
	auto edges = kept.Edges(later, {7, 9, 11}, 99.5f, EVERY, false);
	std::vector<RingEdge> want;
	for (auto e: full) if (e.band > 0) {
		--e.band;
		want.push_back(e);
	}
	KT1_CHECK(!want.empty() && same(edges, want));
	KT1_CHECK(same(kept.Edges(later, {7, 9, 11}, 99.5f, EVERY, true), LayerEdges(later)));   // one just selected shows at once
	// two rings of one unit keep apart
	const std::vector<RingBand> pair{{0, 0, 0, 100}, {0, 0, 0, 200}, {900, 0, 0, 50}};
	KT1_CHECK(same(kept.Edges(pair, {4, 4, 5}, 200.0f, EVERY, true), LayerEdges(pair)));
	edges = kept.Edges({pair[2], pair[0], pair[1]}, {5, 4, 4}, 200.1f, EVERY, true);
	KT1_CHECK(edges.size() == 2 && edges[0].band == 2 && edges[1].band == 0);
	KT1_CHECK(same(kept.Edges(pair, {4, 4, 5}, 1.0f, EVERY, true), LayerEdges(pair)));       // a clock set back
}

KT1_CASE("INPUT-FORMATION", "a click spreads a group to slots (MOV-PAR M-2); carried units are left out, a unit with no place stays in the order") {
	std::vector<FormationUnit> units(3);
	for (int i = 0; i < 3; ++i) {
		units[i].member.id = 3 - i;
		units[i].mobile = true;
	}
	units[0].transported = true;              // unit 3
	Release d;
	d.press = {10, 0, 20};
	d.order = 10;
	const auto out = Decide(d, units, [](int unit, float, float) { return unit != 2; }, {});
	// two mobile units: a formation. Unit 2 cannot stand in its place: MO3b, the rule finds it the nearest free one
	// (PARITY:faf-re ai/CAiFormationInstance.cpp:4052-4101)
	KT1_CHECK(out.orders.size() == 1 && out.orders[0].units == (std::vector<int>{1, 2}) && out.orders[0].cmd == CMD_FORMATION);
	KT1_CHECK(out.orders[0].params.size() == 8 && Near(out.orders[0].params[0], 10) && Near(out.orders[0].params[2], 20));
	KT1_CHECK(out.orders[0].params[6] == 0.0f && out.orders[0].params[7] == 10.0f && out.dropped.empty() && out.plan);
	units[0].transported = false;
	const auto one = Decide(d, {units[1]}, [](int, float, float) { return true; }, {});   // one unit: the plain order at the point
	KT1_CHECK(one.orders.size() == 1 && one.orders[0].cmd == 10 && one.orders[0].params == (std::vector<float>{10, 0, 20}) && !one.plan);
	units[0].transported = true;
	for (auto& u: units) u.mobile = false;
	d.release = Point{500, 0, 20};
	KT1_CHECK(Decide(d, units, [](int, float, float) { return false; }, {}).orders.front().units == (std::vector<int>{1, 2}));
}

KT1_CASE("INPUT-HUD-TOGGLE-BIND", "bind script switches to HUD handlers, while custom unit commands stay engine actions") {
	ActionParts parts;
	parts.specials = {{"toggle_intel", "Intel", true}, {"shielddischarge", "Discharge"}};
	parts.specialKeys = {{"toggle_intel", {"i"}}, {"shielddischarge", {"d"}}};
	KT1::Core::HudActions::KeyMap map;
	map.actions = ActionList(parts);
	map.Build();
	KT1_CHECK(map.Pressed('i', {}, 0) == Specs{"toggle_intel"} && map.Pressed('d', {}, 0).empty());
	map.SetKeys("toggle_intel", {"j"});
	map.Build();
	KT1_CHECK(map.Pressed('i', {}, 0).empty() && map.Pressed('j', {}, 0) == Specs{"toggle_intel"});
}

KT1_CASE("INPUT-ACTIONS", "the action list: the table, the build groups with their Shift and Alt keys, the special orders' slots") {
	ActionParts parts;
	parts.table = {{"dock", "Orders", "dock", "Dock", {"k"}}};
	parts.groups = {{"power", "l", "Power", ""}, {"command", "c", "Command", "cmdselect"}};
	parts.specials = {{"dock", "Dock"}, {"dive", "Dive"}, {"silobuild", "Build missiles"}};
	parts.specialKeys = {{"dive", {"d"}}};
	const auto list = ActionList(parts);
	KT1_CHECK(list.size() == 5 && list[0].id == "dock" && list[0].keys == Specs({"k"}));
	KT1_CHECK(list[1].id == "buildgrp_power" && list[1].keys == Specs({"l", "shift+l"}) && list[1].desc == "Build: Power" && list[1].engine.empty());
	KT1_CHECK(list[2].id == "buildgrp_power_back" && list[2].keys == Specs({"alt+l"}) && list[2].desc == "Build: Power, previous");
	KT1_CHECK(list[3].id == "dive" && list[3].keys == Specs({"d"}) && list[3].engine == "dive" && list[3].cat == "Special orders");
	KT1_CHECK(list[4].id == "silobuild" && list[4].keys.empty());
}

KT1_CASE("INPUT-HELPER-SHIFT", "UI-604: order helpers also take their key with Shift held, and yield it to an action bound there") {
	ActionParts parts;
	for (const auto* id: {"ringstorage", "ringfab", "ringpower", "assisthighest", "menu"}) parts.table.push_back({id, "Orders", "", id, {}});
	KT1::Core::HudActions::KeyMap map;
	map.actions = ActionList(parts);
	map.SetKeys("ringstorage", {"x"});
	map.Build();
	KT1_CHECK(map.Pressed('x', {}, 27) == Specs({"ringstorage"}) && map.Pressed('x', {false, true, false}, 27) == Specs({"ringstorage"}));
	map.SetKeys("menu", {"shift+x"});
	map.Build();
	KT1_CHECK(map.Pressed('x', {false, true, false}, 27) == Specs({"menu"}));
	KT1_CHECK(map.TwinConflicts().size() == 1 && map.TwinConflicts().front().twinOf == "ringstorage");
	map.SetKeys("ringstorage", {});
	map.SetKeys("menu", {"x"});
	map.Build();
	KT1_CHECK(map.Pressed('x', {}, 27) == Specs({"menu"}) && map.Pressed('x', {false, true, false}, 27).empty());
}

KT1_CASE("INPUT-ACTIONS-UNBOUND", "keys the original gives to another action come off the build keys; the rest stay") {
	ActionParts parts;
	parts.groups = {{"power", "l", "Power", ""}, {"factory", "o", "Factories", ""}};
	parts.unboundKeys = {{"buildgrp_power_back", {"alt+l"}}, {"buildgrp_factory", {"o", "shift+o"}}};
	const auto list = ActionList(parts);
	KT1_CHECK(list.size() == 4 && list[0].keys == Specs({"l", "shift+l"}) && list[1].id == "buildgrp_power_back" && list[1].keys.empty());
	KT1_CHECK(list[2].id == "buildgrp_factory" && list[2].keys.empty() && list[3].id == "buildgrp_factory_back" && list[3].keys == Specs({"alt+o"}));
}

KT1_CASE("INPUT-PANEL-ACTIONS", "native panel shortcuts can be assigned without displacing a data binding") {
	ActionParts parts;
	parts.table = {{"rename_unit", "Selection", "", "Name", {"ctrl+r"}}};
	IncludePanelActions(parts);
	IncludePanelActions(parts);
	const auto list = ActionList(parts);
	KT1_CHECK(list.size() == 4 && list.front().keys == Specs{"ctrl+r"});
	for (const auto& action: list) KT1_CHECK(action.engine.empty());
	KT1_CHECK(list[1].id == "select_drones" && list[2].id == "context_template" && list[3].id == "chatcam");
}

KT1_CASE("INPUT-ORDER-KEYS", "every special order has a key slot that reaches its button by the button's own name") {
	ActionParts parts;
	parts.specials = SpecialOrders({});
	KT1::Core::HudActions::KeyMap map;
	map.actions = ActionList(parts);
	for (const char* id: {"shielddischarge", "loadunits", "unloadunits", "stay_in_water", "remoteview"})
		KT1_CHECK(map.Find(id) != nullptr && map.Find(id)->engine == id && map.Keys(id).empty());
	KT1_CHECK(map.Find("autosurface") != nullptr && map.Find("autosurface")->engine == "auto_surface" && map.Keys("autosurface").empty());
	for (const char* id: {"toggle_shield", "cycle_firestate", "upgradehover_pause"})
		KT1_CHECK(map.Find(id) != nullptr && map.Find(id)->engine.empty());
	map.SetKeys("stay_in_water", {"j"});
	map.SetKeys("autosurface", {"o"});
	const auto commands = map.Build();
	const auto bound = [&](const char* command) { return std::find(commands.begin(), commands.end(), command) != commands.end(); };
	KT1_CHECK(bound("bind j stay_in_water") && bound("bind o auto_surface") && !bound("bind o autosurface"));
}

KT1_CASE("INPUT-TEXTS", "the localised lookup: plural forms, named and ordered arguments, the English text, a missing key") {
	using namespace KT1::Core::HudKit;
	const TextTable english{{"cap", {"{1} of {2} used", "", {}}}, {"count", {"", "", {{"one", "{n} unit"}, {"other", "{n} units"}}}}, {"pct", {"100%{x}", "", {}}}};
	const TextTable russian{{"count", {"", "", {{"one", "{n}a"}, {"few", "{n}b"}, {"many", "{n}c"}}}}};
	const Strings en("en", english, english, false), ru("ru", russian, english, true);
	KT1_CHECK(en.T("cap", {{"1", "3"}, {"2", "10"}}) == "3 of 10 used" && en.T("pct", {{"x", "!"}}) == "100%!");
	KT1_CHECK(en.T("count", {{"n", "1"}}) == "1 unit" && en.T("count", {{"n", "0"}}) == "0 units");
	KT1_CHECK(ru.T("count", {{"n", "21"}}) == "21a" && ru.T("count", {{"n", "3"}}) == "3b" && ru.T("count", {{"n", "11"}}) == "11c" && ru.T("count", {{"n", "112"}}) == "112c");
	KT1_CHECK(ru.T("cap", {{"1", "3"}, {"2", "10"}}) == "3 of 10 used" && ru.T("none") == "[!none]" && en.T("none") == "none");
}

KT1_CASE("CAM-004-PAN", "pan speed follows the zoom, the drag grabs the ground and the focus stays inside its inset") {
	KT1_CHECK(Near(PanRate(1.43f, 70, 1, 1), 100.1f));                  // R2
	KT1_CHECK(Near(PanRate(1.43f, 70, 1, 4), 400.4f));                  // R3
	const auto step = GrabDrag(300, 0, 90, 2400, 1);                    // R5, case F: zoom / W per pixel, opposite
	KT1_CHECK(Near(step.right, -11.25f) && Near(step.forward, 0));
	KT1_CHECK(Near(GrabDrag(0, 200, 113, 3840, 1).forward, 200.0f * 113 / 3840));   // R12, C-10: down moves the focus up, no stretch
	KT1_CHECK(GrabDrag(300, 0, 90, 2400, -1).right > 0);                // R5: inverted
	// C-10: keys at 89 x 60 view pixels a second cover 2.78 widths a second at 1920, whatever the frame rate
	KT1_CHECK(Near(PanRatePx(89.0f * 60.0f, 1000, 1920, 1, 1) / 1000, 2.78f, 0.01f));
	KT1_CHECK(Near(PanRatePx(89.0f * 60.0f, 1000, 1920, 1, 4), 4 * PanRatePx(89.0f * 60.0f, 1000, 1920, 1, 1)));
	KT1_CHECK(Near(InsetClamp(-1000, 0, 300, 14, false), 14));          // R7, case G at zoom 70
	KT1_CHECK(Near(InsetClamp(1000, 0, 300, 40, false), 260));          // zoom 200
	KT1_CHECK(Near(InsetClamp(20, 0, 300, 200, false), 150));           // the insets meet
	KT1_CHECK(Near(InsetClamp(20, 0, 300, 100, true), 150));            // case H: farthest zoom
}

KT1_CASE("CAM-004-PANTOGGLE", "edge and arrow pan are on unless explicitly off, independently; an off channel zeroes the step") {
	KT1_CHECK(PanChannelOn(std::nullopt) && PanChannelOn(true));        // absent and on are on
	KT1_CHECK(!PanChannelOn(false));                                    // explicitly off is off
	const bool edge = PanChannelOn(false), arrow = PanChannelOn(std::nullopt);
	KT1_CHECK(!edge && arrow);                                          // the channels are independent
	KT1_CHECK(GatePan({3.0f, -2.0f}, false) == (PanStep{0.0f, 0.0f}));
	KT1_CHECK(PanRuns(true, false) && !PanRuns(true, true) && !PanRuns(false, false));   // RR-20: Alt holds both
	const auto kept = GatePan({3.0f, -2.0f}, true);
	KT1_CHECK(kept == (PanStep{3.0f, -2.0f}));
}

// parity plan 2 (camera and zoom): the zoom as a width, its range, fov, glide, turn back and focus limit
namespace {
constexpr float W_MIN = 5.1f, FOV_NEAR = 64.5f, FOV_FAR = 60.5f;   // the parity data's numbers (map units, degrees)
float FovAt(float w, float wMax) { return Lerp(FOV_NEAR, FOV_FAR, ZoomShare(w, W_MIN, wMax)); }
// seconds a glide of `octaves` takes at frame time dt
float GlideTime(float octaves, float dt) {
	float now = 0.0f, t = 0.0f;
	while (now != octaves && t < 10.0f) {
		now = GlideLog2(now, octaves, dt, 5.05f, 0.49f);
		t += dt;
	}
	return t;
}
} // namespace

KT1_CASE("CAM-PARITY-C1", "width -> eye distance -> width round-trips at every fov of the range") {
	const float wMax = MaxZoomWidth(1024, 1024, 16.0f / 9.0f, 1.41f, 5.2f);
	for (float w = W_MIN; w <= wMax; w *= 1.37f) {
		const float eye = EyeOfWidth(w, FovAt(w, wMax));
		const float back = WidthAtEye(eye, [&](float x) { return FovAt(x, wMax); });
		KT1_CHECK_MSG(std::abs(back / w - 1.0f) < 0.001f, "width " + std::to_string(w) + " came back as " + std::to_string(back));
		KT1_CHECK(Near(WidthOfEye(EyeOfWidth(w, 61.0f), 61.0f), w, w * 1e-5f));
	}
}

KT1_CASE("CAM-PARITY-C2", "the furthest zoom fits the playable area on each axis") {
	const float aspect = 16.0f / 9.0f;
	// square map: the height limits; 1 / 1.41 of the screen height is the map plus its margin
	const float sq = MaxZoomWidth(1024, 1024, aspect, 1.41f, 5.2f);
	const float heightShare = 1024.0f / (sq / aspect);
	KT1_CHECK(heightShare > 0.70f && heightShare < 0.72f);
	// a 2:1 map: the width limits
	const float wide = MaxZoomWidth(2048, 1024, aspect, 1.41f, 5.2f);
	KT1_CHECK(Near(wide, (2048 + 5.2f) * 1.41f) && 2048.0f / wide > 0.70f && 2048.0f / wide < 0.72f);
	// a smaller playable rect is what fills the view
	KT1_CHECK(MaxZoomWidth(512, 512, aspect, 1.41f, 5.2f) < sq * 0.51f);
	// the fov runs from its near value to its far one in log zoom; the vertical one follows the aspect
	KT1_CHECK(Near(FovAt(W_MIN, sq), FOV_NEAR) && Near(FovAt(sq, sq), FOV_FAR));
	KT1_CHECK(Near(VFovOf(60.0f, aspect), 2.0f * std::atan(std::tan(30.0f * std::numbers::pi_v<float> / 180.0f) / aspect) * 180.0f / std::numbers::pi_v<float>));
	KT1_CHECK(Near(VFovOf(60.0f, 0.75f), 60.0f));
}

// The engine runs of 14 December (L18915) failed this case with 4.06 and 1111.31: the check read the eye's distance, which
// is not the zoom any more. The two limits below, held right, give exactly those distances.
KT1_CASE("CAM-001-F", "a zoom below zoom_min or above zoom_max is held at the limit, also when it is asked for as an eye distance") {
	constexpr float LO = 41.0f / 8.0f, HI = 1296.197f;               // map units: the data's minDist, L18915's zoom_max
	const auto eyeOf = [](float w) { return EyeOfWidth(w, Lerp(FOV_NEAR, FOV_FAR, ZoomShare(w, LO, HI))); };
	KT1_CHECK_EQ(HoldZoom(LO * 0.5f, LO, HI), LO);
	KT1_CHECK_EQ(HoldZoom(HI * 2.0f, LO, HI), HI);
	KT1_CHECK_EQ(HoldZoom(60.0f, LO, HI), 60.0f);
	KT1_CHECK(Near(eyeOf(LO), 4.06f, 0.005f) && Near(eyeOf(HI), 1111.31f, 0.05f));
	const auto widthAt = [](float eye) { return WidthAtEye(eye, [](float w) { return Lerp(FOV_NEAR, FOV_FAR, ZoomShare(w, LO, HI)); }); };
	KT1_CHECK_EQ(HoldZoom(widthAt(eyeOf(LO) * 0.5f), LO, HI), LO);
	KT1_CHECK_EQ(HoldZoom(widthAt(eyeOf(HI) * 2.0f), LO, HI), HI);
}

KT1_CASE("CAM-PARITY-C3", "the focus keeps (zoom / max) x half the area inside both borders") {
	KT1_CHECK(Near(ZoomClamp(0, 0, 8192, 500, 1000), 2048) && Near(ZoomClamp(8192, 0, 8192, 500, 1000), 6144));
	KT1_CHECK(Near(ZoomClamp(100, 0, 8192, 1000, 1000), 4096) && Near(ZoomClamp(3000, 0, 8192, 1000, 1000), 4096));
	KT1_CHECK(Near(ZoomClamp(10, 0, 8192, 0, 1000), 10));
}

KT1_CASE("CAM-PARITY-C5", "the glide lands one notch in about 0.32 s and ten in about 0.74 s, with no last jump") {
	for (const float dt: {1.0f / 60.0f, 1.0f / 144.0f}) {
		const float one = GlideTime(0.4f, dt), ten = GlideTime(4.0f, dt);
		KT1_CHECK_MSG(one >= 0.31f && one <= 0.33f, "one notch " + std::to_string(one) + " s at dt " + std::to_string(dt));
		// the continuous glide takes 0.741 s; a 60 Hz frame step lands about 3 % sooner
		KT1_CHECK_MSG(ten >= 0.70f && ten <= 0.76f, "ten notches " + std::to_string(ten) + " s at dt " + std::to_string(dt));
	}
	// the last frame's step is at most the floor's
	float now = 0.0f, last = 0.0f;
	while (now != 0.4f) { const float next = GlideLog2(now, 0.4f, 1.0f / 60.0f, 5.05f, 0.49f); last = next - now; now = next; }
	KT1_CHECK(last <= (5.05f * last + 0.49f) / 60.0f + 1e-6f && last <= 0.49f / 60.0f * 1.5f);
}

KT1_CASE("CAM-PARITY-C7", "a half turn turns back to north in 0.45-0.6 s") {
	float h = 3.1f, e = 0.9f, t = 0.0f;
	const float dt = 1.0f / 60.0f;
	while (!RevertStep(h, e, 1.0f, dt, 5.95f, 0.098f) && t < 5.0f) t += dt;
	t += dt;
	KT1_CHECK_MSG(t >= 0.45f && t <= 0.6f, "turned back in " + std::to_string(t) + " s");
	KT1_CHECK(h == 0.0f && e == 1.0f);
	// it takes the short way round: 3.5 rad is -2.78 the short way, which turns up toward 0
	float h2 = 3.5f, e2 = 1.0f;
	RevertStep(h2, e2, 1.0f, dt, 5.95f, 0.098f);
	KT1_CHECK(h2 > -2.79f && h2 < -2.6f);
}

KT1_CASE("INPUT-ASSIST-LEAD", "the selection's lead engineer is the highest tier, a tie the lowest id") {
	namespace I = KT1::Core::Input;
	const auto member = [](int id, int tier, bool engineer) {
		I::Member m;
		m.id = id;
		m.kind.tier = tier;
		m.kind.engineer = engineer;
		return m;
	};
	const auto none = I::FilterEngineers({member(1, 3, false)});
	KT1_CHECK(none.keep.empty() && none.assist.empty());
	const auto plan = I::FilterEngineers({member(5, 1, true), member(9, 2, true), member(7, 2, true), member(2, 3, false)});
	KT1_CHECK(plan.keep == I::Units({7, 9}) && plan.assist == I::Units({2, 5, 9}));
	KT1::Core::HudKit::Def engineer;
	engineer.builder = engineer.canMove = true;
	engineer.params["eco_code"] = "T3-ENG-A"; engineer.ident = Is("T3-LAND-ENG");
	auto factory = engineer;
	factory.factory = true;
	factory.params["eco_tier"] = "4";
	const auto top = I::FilterEngineers({member(9, 2, true), {7, 0, 0, I::KindOf(engineer, {true})}, {3, 0, 0, I::KindOf(factory, {true})}});
	KT1_CHECK(top.keep == I::Units({7}) && top.assist == I::Units({3, 9}));
}

KT1_CASE("INPUT-STATION-DRONE", "a station's drone builds, but is no engineer to the interface: it always has its station's work") {
	KT1::Core::HudKit::Def drone;
	drone.builder = drone.canMove = drone.canFly = true;
	KT1_CHECK(KindOf(drone, {true}).engineer);
	drone.params["spc_eng_drone"] = "1";
	KT1_CHECK(!KindOf(drone, {true}).engineer);
}

KT1_CASE("INPUT-ASSIST-FACTION", "UI-194: the top engineers of their majority faction stay selected, the rest but a command unit assist") {
	const auto unit = [](int id, const KT1::Core::Ident::Unit& is, bool command = false) {
		KT1::Core::HudKit::Def d;
		d.canMove = d.builder = true;
		d.ident = is;
		if (command) d.params["command_unit"] = "1";
		return Member{id, 0, 0, KindOf(d, {true})};
	};
	// only the top tier votes: two T3 Arachnids beat one T3 Human, whatever the T1 Humans say
	Members units{unit(1, Is("T3-LAND-ENG")), unit(5, Is("T3-LAND-DEPUTY", Race::Arachnid)), unit(4, Is("T3-LAND-ENG", Race::Arachnid)), unit(2, Is("T1-LAND-ENG")), unit(3, Is("T1-LAND-ENG"))};
	const auto majority = FilterEngineers(units);
	KT1_CHECK(majority.keep == Units({4, 5}) && majority.assist == Units({1, 2, 3, 5}));
	// a tie: the original's faction order, not the lowest id
	const auto human = FilterEngineers({unit(1, Is("T2-LAND-ENG", Race::Arachnid)), unit(2, Is("T2-LAND-ENG", Race::Grey)), unit(3, Is("T2-LAND-ENG"))});
	KT1_CHECK(human.keep == Units({3}) && human.assist == Units({1, 2}));
	KT1_CHECK(FilterEngineers({unit(1, Is("T2-LAND-ENG", Race::Hadean)), unit(2, Is("T2-LAND-ENG", Race::Arachnid)), unit(3, Is("T2-LAND-ENG", Race::Grey))}).keep == Units({3}));
	// a field engineer comes after T2 and before T1
	KT1_CHECK(FilterEngineers({unit(1, Is("T2-LAND-ENG-COMBAT")), unit(2, Is("T2-LAND-ENG", Race::Arachnid))}).keep == Units({2}));
	KT1_CHECK(FilterEngineers({unit(1, Is("T1-LAND-ENG", Race::Arachnid)), unit(2, Is("T2-LAND-ENG-COMBAT"))}).keep == Units({2}));
	// a command unit neither leads nor assists
	const auto command = FilterEngineers({unit(1, {}, true), unit(2, Is("T1-LAND-ENG")), unit(3, Is("T1-LAND-ENG"))});
	KT1_CHECK(command.keep == Units({2, 3}) && command.assist == Units({3}));
	KT1_CHECK(FilterEngineers({unit(1, {}, true)}).keep.empty());
}

KT1_CASE("INPUT-WRECK-BLUEPRINT", "a shared model cannot offer a different wreck rebuild to a lower-tier engineer") {
	using KT1::Wrecks::RebuildMatches;
	const float def = 17;
	KT1_CHECK(RebuildMatches(17, &def, false, false));
	KT1_CHECK(!RebuildMatches(15, &def, true, true));
	KT1_CHECK(RebuildMatches(15, nullptr, true, false));
	KT1_CHECK(RebuildMatches(15, nullptr, false, true));
	KT1_CHECK(!RebuildMatches(15, nullptr, false, false));
}

KT1_CASE("INPUT-WRECK-NAME", "port 10-081: a unit's own wreck is named after its model file") {
	KT1_CHECK(KT1::Wrecks::OwnWreckName("units/T1_Pgen.s3o") == "pmu_t1_pgen");
	KT1_CHECK(KT1::Wrecks::OwnWreckName("units/box.dae").empty());
	KT1_CHECK(KT1::Wrecks::OwnWreckName(".s3o").empty());
}

KT1_CASE("INPUT-RING", "port 10-013, 10-014: a ring's pieces touch the structure and each other without overlap") {
	namespace I = KT1::Core::Input;
	const auto apart = [](const std::vector<std::pair<float, float>>& spots, I::Half h) {
		for (size_t i = 0; i < spots.size(); ++i) {
			for (size_t j = i + 1; j < spots.size(); ++j) {
				if (std::abs(spots[i].first - spots[j].first) < 2 * h.x && std::abs(spots[i].second - spots[j].second) < 2 * h.z) return false;
			}
		}
		return true;
	};
	const I::Half mex{16, 16};
	I::CapTaps taps;
	taps.Press(1);
	KT1_CHECK(!taps.BasicRing(1, false, true) && !taps.BasicRing(1, true, true));
	KT1_CHECK(taps.BasicRing(2, false, false) && !taps.BasicRing(2, true, true));
	KT1_CHECK(taps.BasicRing(3, false, false));
	KT1_CHECK(!taps.Fabricators(3, false, true, "inner"));
	taps.Press(1);
	KT1_CHECK(taps.BasicRing(1, true, true) && taps.BasicRing(2, true, true));
	KT1_CHECK(!taps.BasicRing(1, true, false) && !taps.BasicRing(2, true, false));
	KT1_CHECK(taps.Fabricators(3, false, true, "inner") && !taps.Fabricators(3, false, true, "off"));
	KT1_CHECK(!taps.Fabricators(2, true, true, "all") && !taps.Fabricators(3, false, false, "inner"));
	taps.Press(1);
	KT1_CHECK(taps.Fabricators(2, true, true, "all") && !taps.Fabricators(2, false, true, "all"));
	taps.Press(5);
	KT1_CHECK(!taps.Fabricators(3, false, true, "all"));
	const auto inner = I::RingSpots(I::Ring::Corners, mex, mex);
	KT1_CHECK(inner.size() == 4 && inner.front().first < 0 && inner.front().second < 0);
	const auto sides = I::RingSpots(I::Ring::Sides, mex, mex);
	KT1_CHECK(sides.size() == 4 && sides[1].first == 32.0f && sides[1].second == 0.0f && apart(sides, mex));
	auto both = I::RingSpots(I::Ring::Second, mex, mex);
	KT1_CHECK(both.size() == 8);
	both.insert(both.end(), sides.begin(), sides.end());
	KT1_CHECK(apart(both, mex));
	const I::Half pgen{8, 8};
	const auto round = I::RingSpots(I::Ring::Perimeter, mex, pgen);
	KT1_CHECK(round.size() == 8 && apart(round, pgen));
}

KT1_CASE("INPUT-RING-POWER", "BP1d: T1 generators round radar, omni and T2 artillery, T3 round T3 artillery and T4-MEGA-A, four in all, none round T4-MEGA-Y") {
	namespace I = KT1::Core::Input;
	KT1_CHECK(I::PowerRingTier(Is("T1-BLD-RADAR"), 1) == 1 && I::PowerRingTier(Is("T3-BLD-OMNI", Race::Arachnid), 3) == 1 && I::PowerRingTier(Is("T2-BLD-ARTY", Race::Hadean), 2) == 1);
	KT1_CHECK(I::PowerRingTier(Is("T3-BLD-ARTY", Race::Grey), 3) == 3 && I::PowerRingTier(Is("T4-BLD-ARTY"), 4) == 3);
	KT1_CHECK(I::PowerRingTier(Is("T4-BLD-ARTY", Race::Grey), 4) == 0 && I::PowerRingTier(Is("T2-BLD-SHIELD"), 2) == 0 && I::PowerRingTier(Is("T1-BLD-SONAR"), 1) == 0);
	const auto big = I::RingSpots(I::Ring::Sides, {32, 32}, {32, 32});       // 8 map units to each side (ring-with-power-tech3.lua:27)
	KT1_CHECK(big.size() == 4 && big[0].second == -64.0f && big[1].first == 64.0f);
	const auto small = I::RingSpots(I::Ring::Sides, {8, 8}, {8, 8});         // 2 (ring-with-power-tech1.lua:27)
	KT1_CHECK(small.size() == 4 && small[1].first == 16.0f && small[2].second == 16.0f);
}

KT1_CASE("INPUT-RING-TEAM", "OR2e: the highest engineer decides; all of its faction build the ring, nearest place first; the rest guard it") {
	namespace I = KT1::Core::Input;
	constexpr int PIECE = 40, OTHER = 41;
	auto team = I::TeamForRing({{1, 1, "a", 0, 10, 0}, {2, 2, "x", OTHER, 5, 0}, {3, 3, "a", PIECE, 200, 0}, {4, 3, "a", PIECE, 0, 90}, {5, 3, "x", OTHER, 1, 0}});
	KT1_CHECK(team.piece == PIECE && team.build == std::vector<int>({3, 4}));
	KT1_CHECK(team.guard == std::vector<int>({1, 2, 5}));                    // one that cannot build it, and the other faction
	KT1_CHECK(team.nearest && team.nearest->first == 0.0f && team.nearest->second == 90.0f);
	auto spots = I::RingSpots(I::Ring::Sides, {8, 8}, {8, 8});
	I::NearestFirst(spots, 0, 90);
	KT1_CHECK(spots.front() == std::pair(0.0f, 16.0f) && spots.back() == std::pair(0.0f, -16.0f));
	KT1_CHECK(I::TeamForRing({{1, 1, "a", 0, 0, 0}}).piece == 0 && I::TeamForRing({}).build.empty());
}

KT1_CASE("INPUT-RING-SHORTCUT", "UI-195: a second storage press within half a second rings the extractor with fabricators; other quick repeats do nothing") {
	namespace I = KT1::Core::Input;
	using K = I::RingKind;
	constexpr float FPS = 30;
	I::RingPresses p;
	KT1_CHECK(p.Press(1, K::Storages, true, 0, FPS) == K::Storages);   // the match's first frame is no repeat
	KT1_CHECK(p.Press(1, K::Storages, true, 14, FPS) == K::Fabricators);
	KT1_CHECK(!p.Press(1, K::Storages, true, 20, FPS));
	KT1_CHECK(!p.Press(1, K::Storages, true, 34, FPS));                // the ignored press restarted both waits
	KT1_CHECK(p.Press(1, K::Storages, true, 49, FPS) == K::Storages);  // exactly half a second is a new press
	KT1_CHECK(p.Press(2, K::Storages, true, 50, FPS) == K::Storages);  // each structure has its own wait
	KT1_CHECK(p.Press(1, K::Storages, true, 51, FPS) == K::Fabricators);
	KT1_CHECK(!p.Press(1, K::Fabricators, true, 52, FPS));
	KT1_CHECK(p.Press(3, K::Power, false, 60, FPS) == K::Power);
	KT1_CHECK(!p.Press(3, K::Power, false, 74, FPS));
	KT1_CHECK(p.Press(3, K::Power, false, 75, FPS) == K::Power);       // here an ignored press does not restart the wait
	KT1_CHECK(p.Press(4, K::Storages, false, 80, FPS) == K::Storages);
	KT1_CHECK(!p.Press(4, K::Storages, false, 81, FPS));               // only extractors get the second ring
}

KT1_CASE("INPUT-AREA-RADIUS", "17-001, OR5b: 4 map units from the press on the ground make it an area; less is a click") {
	const Point c{100, 0, 200};
	KT1_CHECK(!AreaRadius(c, std::nullopt));
	KT1_CHECK(!AreaRadius(c, Point{116, 0, 200}));          // 2 map units
	KT1_CHECK(!AreaRadius(c, Point{131.9f, 0, 200}));
	KT1_CHECK(AreaRadius(c, Point{100, 0, 168}) == 32.0f);
	KT1_CHECK(AreaRadius(c, Point{100, 24, 232}) == 40.0f); // up a slope: measured in space
}

KT1_CASE("INPUT-DRAG-KEEPS-MOVES", "a drop of a move marker moves it and keeps the moves") {
	KT1_CHECK(WaypointDragEnd(true) == DragEnd::Moved);
	KT1_CHECK(WaypointDragEnd(false) == DragEnd::Kept);                  // dropped on nothing at all: it stays
	const Area area{0, 960, 4096, 4096};                                 // a map whose playable area starts at z 960
	const Point in = Inside({2000, 5, 832}, area), far = Inside({-40, 5, 5000}, area), same = Inside({100, 5, 2000}, area);
	KT1_CHECK(in.x == 2000 && in.z == 968 && far.x == 8 && far.z == 4088 && same.x == 100 && same.z == 2000);
	KT1_CHECK(Grabbable(std::nullopt, 100) && Grabbable(99.0f, 100));    // a point, a unit
	KT1_CHECK(!Grabbable(100.0f, 100) && !Grabbable(140.0f, 100));       // PARITY:commandgraph.lua:8-10 (OR4b) a map object
}

KT1_CASE("INPUT-DROP-NEAREST", "OR4b: a target marker dropped on open ground goes to the nearest unit of that army, not to the unit ordered") {
	struct At { int id; float x, z; };
	const std::vector<At> army = {{4, 0, 0}, {7, 240, 0}, {9, 200, 0}};
	KT1_CHECK(NearestOf(army, {230, 0, 8}, 1) == std::optional<int>(7));
	KT1_CHECK(NearestOf(army, {230, 0, 8}, 7) == std::optional<int>(9));       // a guard's own marker
	KT1_CHECK(!NearestOf(std::vector<At>{}, {0, 0, 0}, 1));
}

KT1_CASE("INPUT-PATROL-MARKS", "17-160: a queued move is found by the marker drawn for it: a formation's shared centre, and the right visit of a point") {
	const auto own = [](Point p) { return p; };
	const auto formation = [](Point p) { return Point{p.x + 40, p.y, p.z}; };   // this unit's slots stand 40 beside the centre
	const Point a{100, 0, 100}, b{300, 0, 100};
	const Queue twice{{10, 1, {100, 0, 100}}, {10, 2, {300, 0, 100}}, {10, 3, {100, 0, 100}}, {10, 4, {500, 0, 100}}};
	KT1_CHECK_EQ(MoveMarksAfter(twice, 0, a, own), 1);
	KT1_CHECK_EQ(MoveMarksAfter(twice, 2, a, own), 0);
	KT1_CHECK(MoveAtMark(twice, a, 1, own) == size_t{0} && MoveAtMark(twice, a, 0, own) == size_t{2} && !MoveAtMark(twice, a, 2, own));
	KT1_CHECK(RestartsAsPatrol(twice, a, 0, own) && RestartsAsPatrol(twice, a, 1, own));
	const Queue back(twice.begin(), twice.begin() + 3);                         // A, B, A
	KT1_CHECK(!RestartsAsPatrol(back, a, 0, own) && RestartsAsPatrol(back, a, 1, own));   // the last one has nowhere to go on to
	const Queue further(twice.begin() + 1, twice.end());                        // a unit that has done the first A
	KT1_CHECK(MoveAtMark(further, a, 0, own) == size_t{1} && !RestartsAsPatrol(further, a, 1, own));
	const Queue slots{{10, 1, {60, 0, 100}}, {10, 2, {260, 0, 100}}};
	KT1_CHECK(RestartsAsPatrol(slots, a, 0, formation) && !RestartsAsPatrol(slots, a, 0, own));
	KT1_CHECK(!RestartsAsPatrol(slots, b, 0, formation));                       // the last
	Queue stepped = slots;                                                      // the rules' route step on the way to the first slot
	stepped.insert(stepped.begin(), Order{39401, 9, {10, 0, 10}, 8});
	KT1_CHECK(RestartsAsPatrol(stepped, a, 0, formation));
	stepped.push_back({16, 10, {700, 0, 100}});                                 // an attack-move: not moves only
	KT1_CHECK(!RestartsAsPatrol(stepped, a, 0, formation));
}

KT1_CASE("INPUT-CONVERT-PATROL", "17-160, OR4b: a right click on a queued move that can restart as a patrol does it; never with Move armed") {
	constexpr int MOVE = 10, ATTACK = 20;   // the engine's order ids
	KT1_CHECK(PatrolOffered(0, MOVE, true));
	KT1_CHECK(!PatrolOffered(MOVE, MOVE, true));      // PARITY:changelog 2023-02-25-3751.lua:51-52
	KT1_CHECK(!PatrolOffered(MOVE, ATTACK, true));
	KT1_CHECK(!PatrolOffered(0, ATTACK, true));       // an enemy under the pointer: the click attacks
	KT1_CHECK(!PatrolOffered(ATTACK, MOVE, true));    // another order armed
	KT1_CHECK(!PatrolOffered(0, MOVE, false));        // the last marker, or not a queue of moves
}

KT1_CASE("INPUT-AREA-MESSAGES", "the spread's points go out in few messages: 200 units in one, and never past the limit of 8192 bytes") {
	constexpr int XYZ = 3;
	KT1_CHECK(OrdersPerMessage(200, XYZ) >= AREA_POINTS);
	for (const int units: {1, 200, 1000, 2000, 4000}) {
		const int orders = OrdersPerMessage(units, XYZ);
		KT1_CHECK(orders > 0 && 17 + 2 * units + orders * (7 + 4 * XYZ) <= 8192);
	}
	KT1_CHECK(OrdersPerMessage(5000, XYZ) == 0);
}

KT1_CASE("INPUT-AREA-SPREAD", "an area ground attack spreads one point per unit over the circle, the outer ring on the edge") {
	const Point c{100, 0, 200};
	KT1_CHECK(AreaSpread(c, 50, 0).empty());
	const auto one = AreaSpread(c, 50, 1);
	KT1_CHECK(one.size() == 1 && Near(std::hypot(one[0].x - c.x, one[0].z - c.z), 50));
	const auto many = AreaSpread(c, 50, 9);   // ring of round(2*3) = 6 on the edge, 3 inside
	KT1_CHECK(many.size() == 9);
	int edge = 0;
	for (const auto& p: many) {
		const float d = std::hypot(p.x - c.x, p.z - c.z);
		KT1_CHECK(d <= 50.001f);
		if (Near(d, 50)) ++edge;
	}
	KT1_CHECK(edge == 6);
	KT1_CHECK(Near(std::hypot(many[0].x - c.x, many[0].z - c.z), 50 * std::sqrt(0.5f / 5.5f)));
}

KT1_CASE("INPUT-STOP-FACTORY", "C-STOP: a plain Stop clears a factory's build queue; a shifted Stop does not (owner 2026-12-19)") {
	KT1_CHECK(FactoryStopClearsQueue(false, false));
	KT1_CHECK(!FactoryStopClearsQueue(true, false));
}

KT1_CASE("INPUT-STOP-FACTORY-GIFT", "ORD-012-D: the internal stop of an army change keeps a factory's build and queue") {
	KT1_CHECK(!FactoryStopClearsQueue(false, true));
	KT1_CHECK(!FactoryStopClearsQueue(true, true));
}

KT1_CASE("INPUT-FORM-ATTACK", "cmd-form-attack-unit: a right-press on an enemy; held, a group fights to the slots, then attacks; one unit's order stays the plain attack") {
	KT1_CHECK(FormAttackPress(3, false, true, true, false));
	KT1_CHECK(FormAttackPress(1, false, true, true, false));    // one unit: taken for its copy
	KT1_CHECK(!FormAttackPress(0, false, true, true, false));
	KT1_CHECK(!FormAttackPress(3, true, true, true, false));    // armed order: UI-140 right-click cancel stays
	KT1_CHECK(!FormAttackPress(3, false, false, true, false));  // default is not Attack
	KT1_CHECK(!FormAttackPress(3, false, true, false, false));  // ground
	KT1_CHECK(!FormAttackPress(3, false, true, true, true));    // allied unit
	const auto drag = PlanFormAttack(2, true, false), dragShift = PlanFormAttack(2, true, true);
	KT1_CHECK(drag.fight && !drag.fightShift && drag.attackShift);
	KT1_CHECK(dragShift.fight && dragShift.fightShift && dragShift.attackShift);
	const auto click = PlanFormAttack(2, false, false), clickShift = PlanFormAttack(2, false, true);
	KT1_CHECK(!click.fight && !click.attackShift && !clickShift.fight && clickShift.attackShift);
	const auto one = PlanFormAttack(1, true, false), oneShift = PlanFormAttack(1, true, true);   // PARITY:faf-re CWldSession.cpp:10149-10150
	KT1_CHECK(!one.fight && !one.attackShift && !oneShift.fight && oneShift.attackShift);
}

KT1_CASE("INPUT-DS52-MINIMAP-ALT-FIGHT", "DS-000052: Alt on an overview-map ground click or drag is attack-move, as the main view") {
	constexpr int MOVE = 10, FIGHT = 16;
	KT1_CHECK_EQ(GroundMoveCommand(true, MOVE, FIGHT), FIGHT);
	KT1_CHECK_EQ(GroundMoveCommand(false, MOVE, FIGHT), MOVE);
}


KT1_CASE("INPUT-RECLAIM-PROP-PICK", "C-RECLAIM: an armed Reclaim click near a tree picks it by footprint (original queues a reclaim)") {
	std::vector<PropSeen> v = {{30, 0, 8}, {5, 5, 4}, {3, 0, 4, false}};
	KT1_CHECK(PickProp(v.begin(), v.end()) == 1);          // thin tree 7 elmos off: min radius covers it; hidden one skipped
	v = {{20, 0, 8}};
	KT1_CHECK(PickProp(v.begin(), v.end()) == -1);         // outside its footprint: ground reclaim
	v = {{20, 0, 24}, {10, 0, 12}};
	KT1_CHECK(PickProp(v.begin(), v.end()) == 1);          // nearest wins
	v.clear();
	KT1_CHECK(PickProp(v.begin(), v.end()) == -1);
}

KT1_CASE("INPUT-GUARD-DRAG", "C-GUARD: an armed Guard's right-drag on the ground is a formation move; a press on a unit stays a guard; a ground click gives nothing") {
	constexpr int GUARD_ID = 25, MOVE_ID = 10;   // engine order ids
	const bool g = GuardDrag(true, true);
	KT1_CHECK(g);
	KT1_CHECK(ArmedDragStarts(false, g, true, true));            // Guard is no ground order, yet the ground drag starts
	KT1_CHECK(ArmedDragOrder(GUARD_ID, g, MOVE_ID) == MOVE_ID);  // and gives a formation move
	KT1_CHECK(!GuardDrag(true, false));                          // a press on a unit: no drag, it stays a guard
	KT1_CHECK(!ArmedDragStarts(false, false, true, true));
	KT1_CHECK(!GuardDrag(false, true));                          // other orders keep their own drag
	KT1_CHECK(ArmedDragOrder(GUARD_ID + 1, false, MOVE_ID) == GUARD_ID + 1);
	KT1_CHECK(!ArmedDragStarts(false, g, false, true));          // no selection: nothing
	KT1_CHECK(GuardClickKeepsArmed(g, false));                   // released as a click: nothing given, Guard stays armed
	KT1_CHECK(!GuardClickKeepsArmed(g, true));
}

KT1_CASE("INPUT-GUARD-GROUND", "an armed Guard's left press on no unit guards that spot; on a unit it is left to the unit's guard; point orders keep their own (CWldSession.cpp:9705-9736)") {
	constexpr int GUARD_ID = 25, SPOT_ID = 39415, MOVE_ID = 10, RECLAIM_ID = 90;   // order ids
	KT1_CHECK_EQ(ArmedPressOrder(GUARD_ID, false, GUARD_ID, SPOT_ID, false), SPOT_ID);
	KT1_CHECK_EQ(ArmedPressOrder(GUARD_ID, false, GUARD_ID, SPOT_ID, true), 0);
	KT1_CHECK_EQ(ArmedPressOrder(MOVE_ID, true, GUARD_ID, SPOT_ID, false), MOVE_ID);
	KT1_CHECK_EQ(ArmedPressOrder(MOVE_ID, true, GUARD_ID, SPOT_ID, true), MOVE_ID);
	KT1_CHECK_EQ(ArmedPressOrder(RECLAIM_ID, false, GUARD_ID, SPOT_ID, false), 0);
}


KT1_CASE("MINIMAP-AUDIT-COLOURS", "audit-minimap: camera outline yellow (red unfocused); ping colours are HUD-PING-PARITY") {
	const auto o = CameraOutlineColour(), u = CameraOutlineColour(false);
	KT1_CHECK(o.r == 1.0f && o.g == 1.0f && o.b == 0.0f);
	KT1_CHECK(u.r == 1.0f && u.g == 0.0f);
}

KT1_CASE("MINIMAP-TERRAIN", "the overview map's ground: water in the map's surface colour, 20 contour bands from the deep line") {
	namespace T = KT1::Core::MinimapTerrain;
	const T::Levels lv{-100.0f, 200.0f, 0.0f, true};
	KT1_CHECK(T::DeepLine(lv) == -20.0f);
	KT1_CHECK(T::Band(-20.0f, lv) == -1 && T::Band(-19.0f, lv) == 0 && T::Band(200.0f, lv) == T::BANDS - 1);   // shallows carry bands
	const T::Levels dry{10.0f, 110.0f, 0.0f, false};   // no water: the bands start at the lowest ground
	KT1_CHECK(T::Band(10.0f, dry) == 0 && T::Band(110.0f, dry) == T::BANDS - 1);
	const T::Colour surface{0.2f, 0.4f, 0.8f}, sand{0.4f, 0.3f, 0.2f};
	const float flat[4] = {10.0f, 10.0f, 10.0f, 10.0f};   // dry flat land: one colour, no contour edge
	const auto img = T::BuildImage({sand, sand, sand, sand}, 2, flat, 1, 1, 0.0f, surface);
	KT1_CHECK(img.size() == 16 && img[3] == 255 && img[0] == img[12] && img[1] == img[13] && img[0] > img[1] && img[1] > img[2]);
	const float step[4] = {-50.0f, 100.0f, -50.0f, 100.0f};
	const auto two = T::BuildImage({sand, sand, sand, sand}, 2, step, 1, 1, 0.0f, surface);
	KT1_CHECK(two[0] == 51 && two[1] == 102 && two[2] == 204 && two[4] > two[6]);   // deep water left, land right
	KT1_CHECK(T::BuildImage({sand}, 2, flat, 1, 1, 0.0f, surface) == std::vector<std::uint8_t>(16));   // not as many colours as texels
}

KT1_CASE("MINIMAP-TERRAIN-GROUND", "the overview map mixes the ground's layers by their masks and the top layer, as terrain_stack.frag does far away") {
	namespace T = KT1::Core::MinimapTerrain;
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
	const auto plain = [](int w, int h, std::array<std::uint8_t, 4> c) {
		T::Image i{w, h, {}};
		for (int n = 0; n < w * h; ++n) i.rgba.insert(i.rgba.end(), c.begin(), c.end());
		return i;
	};
	T::Ground g;
	g.sizeX = g.sizeZ = 4096.0f;
	g.layers = {{0.9f, 0.9f, 1.0f}, {0.2f, 0.1f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
	g.masks[0] = plain(8, 8, {0, 0, 0, 0});
	g.masks[1] = plain(8, 8, {0, 0, 0, 0});
	for (int z = 0; z < 8; ++z) for (int x = 4; x < 8; ++x) g.masks[0].rgba[(z * 8 + x) * 4] = 255;   // layer 1 on the right half
	auto c = T::MixGround(g, 4);
	KT1_CHECK(c.size() == 16 && near(c[0][0], 0.9f) && near(c[0][2], 1.0f) && near(c[3][0], 0.2f) && near(c[3][2], 0.0f));
	g.masks[1] = plain(8, 8, {255, 0, 0, 0});              // layer 5, the second mask's first channel, lies over all
	c = T::MixGround(g, 4);
	KT1_CHECK(near(c[0][1], 1.0f) && near(c[0][0], 0.0f) && near(c[15][1], 1.0f));
	g.masks[1] = {};
	g.top = plain(2, 2, {255, 128, 0, 128});
	g.topTile = 1024.0f;
	g.topStrength = 0.5f;
	c = T::MixGround(g, 4);
	KT1_CHECK(near(c[0][0], 1.35f) && near(c[0][1], 0.9f) && near(c[0][2], 0.5f));   // multiplied at half strength
	g.topBlends = true;
	c = T::MixGround(g, 4);
	KT1_CHECK(near(c[0][0], 0.925f) && near(c[0][2], 0.75f));                        // laid over by half its alpha
	KT1_CHECK(T::MixGround({}, 4).empty() && T::FromPicture({}, 4).empty());
	KT1_CHECK(near(T::FromPicture(plain(8, 8, {51, 102, 204, 255}), 4)[5][1], 0.4f));
}

KT1_CASE("MINIMAP-TERRAIN-READABLE", "snow stays under the ceiling so that units and marks stand out; black rock is lifted; the hue stays") {
	namespace T = KT1::Core::MinimapTerrain;
	const T::Colour snow{0.84f, 0.89f, 0.95f}, rock{0.17f, 0.14f, 0.12f}, lava{0.9f, 0.2f, 0.05f};
	const auto s = T::Expose(snow, T::Gain(std::vector<float>(100, T::Brightness(snow))));
	KT1_CHECK(T::Brightness(s) < T::CEILING && T::Brightness(s) > 0.45f && s[2] > s[0]);
	const auto r = T::Expose(rock, T::Gain(std::vector<float>(100, T::Brightness(rock))));
	KT1_CHECK(T::Brightness(r) > T::Brightness(rock) && T::Brightness(r) < T::Brightness(s));   // still darker than snow
	KT1_CHECK(std::abs(r[0] / r[2] - rock[0] / rock[2]) < 0.01f);
	KT1_CHECK(T::Brightness(T::Expose(snow, T::GAIN_MAX)) <= T::CEILING && T::Expose(lava, T::GAIN_MAX)[0] <= 1.0f);
	KT1_CHECK(T::Gain({}) == 1.0f && T::Gain({0.0f}) == T::GAIN_MAX && T::Gain({1.0f}) == T::GAIN_MIN);
}

KT1_CASE("MINIMAP-TERRAIN-SNOW", "snow reads as snow on the overview map, with the map's own light on it; the light never lifts it past white") {
	namespace T = KT1::Core::MinimapTerrain;
	const T::Colour surface{0.2f, 0.4f, 0.8f}, snow{0.76f, 0.79f, 0.89f};
	const float flat[4] = {10.0f, 10.0f, 10.0f, 10.0f};
	const float snowy = T::LevelLight({0.7f, 0.7f, 0.97f}, {0.973f, 0.909f, 0.742f}, 0.515f);   // a snow map's own light
	const float dim = T::LevelLight({0.3f, 0.3f, 0.3f}, {0.8f, 0.8f, 0.8f}, 0.5f);
	KT1_CHECK(snowy > 0.9f && snowy <= 1.0f && dim > 0.55f && dim < 0.6f);
	KT1_CHECK(T::LevelLight({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, -1.0f) == T::LIGHT_MIN);
	for (const float light: {snowy, dim}) {      // what the player sees: the picture times the light on level ground
		const auto img = T::BuildImage({snow, snow, snow, snow}, 2, flat, 1, 1, 0.0f, surface, light);
		const float seen = T::Brightness({img[0] * light, img[1] * light, img[2] * light});
		KT1_CHECK(seen > 145.0f && seen <= T::CEILING * 255.0f && img[2] >= img[0]);
	}
	const float under[4] = {-50.0f, -50.0f, -50.0f, -50.0f};     // water keeps its colour: the shading lights it in another way
	KT1_CHECK(T::BuildImage({snow, snow, snow, snow}, 2, under, 1, 1, 0.0f, surface, dim)[2] == 204);
}

KT1_CASE("MINIMAP-LINES-UNDER-ICONS", "the overview map's shore and contour lines are drawn before its models, fog and unit icons") {
	KT1_CHECK(KT1::Core::HudMarks::MAP_LINES_LAYER < KT1::Core::HudMarks::MAP_UNITS_LAYER);
}

KT1_CASE("INPUT-MINIMAP-WATER-SURFACE", "an overview map point over water stands on the surface, on land on the ground") {
	KT1_CHECK(MapPointHeight(-180.0f) == 0.0f);
	KT1_CHECK(MapPointHeight(0.0f) == 0.0f);
	KT1_CHECK(MapPointHeight(42.5f) == 42.5f);
}

KT1_CASE("INPUT-STOCK-DRAG", "with the HUD up a drag gives no engine shape but the ferry's, and Ctrl or Alt no group rule (RR-4)") {
	constexpr int FERRY = KT1::Core::Orders::CUSTOM_FERRY;
	for (const int order: {10, 16, 20, 21, 40, 75, 80, 90, 125, 130}) {   // move, fight, attack, area attack, repair, load, unload, reclaim, resurrect, capture
		KT1_CHECK(!KeepsStockDrag(true, order));
		KT1_CHECK(KeepsStockDrag(false, order));
	}
	KT1_CHECK(KeepsStockDrag(true, FERRY) && KeepsStockDrag(false, FERRY));
	constexpr unsigned char SHIFT = 1 << 5, RIGHT = 1 << 4, ALL = SHIFT | RIGHT | StockOrder::CTRL | StockOrder::ALT;
	for (const int ground: {10, 15, 16}) KT1_CHECK(MouseOptions(true, ground, ALL) == (SHIFT | RIGHT) && MouseOptions(false, ground, ALL) == ALL);
	KT1_CHECK(MouseOptions(true, 40, ALL) == ALL && MouseOptions(true, FERRY, ALL) == ALL);
}

KT1_CASE("INPUT-AT-PRESS", "an armed order goes out as the left button goes down; a site and the ferry wait for the release (RR-4b)") {
	constexpr int FERRY = KT1::Core::Orders::CUSTOM_FERRY;
	for (const int order: {10, 15, 16, 25, 40, 75, 80, 90, 130}) {   // move, patrol, fight, guard, repair, load, unload, reclaim, capture
		KT1_CHECK(GivesAtPress(true, true, false, order));
		KT1_CHECK(!GivesAtPress(false, true, false, order) && !GivesAtPress(true, false, false, order));
	}
	KT1_CHECK(!GivesAtPress(true, true, true, -5) && !GivesAtPress(true, true, false, -5) && !GivesAtPress(true, true, false, FERRY));
}

KT1_CASE("INPUT-PRESS-TARGET", "a right click orders on the unit or wreck of the press; a lost one becomes the ground order the original gives") {
	constexpr int MOVE = 10, REPAIR = 40, RECLAIM = 90, SPOT = KT1::Core::Orders::CUSTOM_GUARD_GROUND;
	const PressTarget::At at{100.0f, 5.0f, 300.0f};
	PressTarget none;
	KT1_CHECK(!none.Held() && none.Release(PressOrder::GUARD) == AtRelease::Trace);
	for (const int order: {PressOrder::ATTACK, PressOrder::GUARD, REPAIR, RECLAIM}) {
		PressTarget p;
		p.Take(order, 7, -1, at);
		p.Look(true);                              // it moved off, but lives and is seen: still the target
		KT1_CHECK(p.Held() && p.Unit() == 7 && p.Feature() == -1 && p.Release(order) == AtRelease::Target);
		KT1_CHECK(p.Release(MOVE) == AtRelease::Trace);   // the order changed under the click
		p.Look(false);
		p.Look(true);                              // seen again: it stays lost
		const bool ground = order == PressOrder::ATTACK || order == PressOrder::GUARD;
		KT1_CHECK(p.Release(order) == (ground ? AtRelease::Ground : AtRelease::Nothing));
		KT1_CHECK(p.SpotOrder() == (order == PressOrder::ATTACK ? PressOrder::FIGHT : order == PressOrder::GUARD ? SPOT : 0));
		KT1_CHECK(p.Spot() && p.Spot()->x == at.x && p.Spot()->z == at.z);
	}
	PressTarget wreck;
	wreck.Take(RECLAIM, -1, 0, at);                // feature 0 is a real one
	KT1_CHECK(wreck.Held() && wreck.Feature() == 0 && wreck.Release(RECLAIM) == AtRelease::Target);
	wreck.Look(false);
	KT1_CHECK(wreck.Release(RECLAIM) == AtRelease::Nothing);
	PressTarget sky;                               // no ground under the press
	sky.Take(PressOrder::ATTACK, 7, -1, std::nullopt);
	sky.Look(false);
	KT1_CHECK(sky.Release(PressOrder::ATTACK) == AtRelease::Nothing);
	sky.Take(MOVE, -1, -1, at);                    // plain ground: nothing to hold, and the old target is gone
	KT1_CHECK(!sky.Held() && sky.Release(MOVE) == AtRelease::Trace);
}

KT1_CASE("INPUT-SOFTSTOP-KINDS", "OR3a: soft stop clears a missile unit's orders, reduces a producer's or upgrading structure's queue, stops the rest") {
	KT1_CHECK(SoftStopOf(true, false, false) == Soft::ClearOrders);   // a launcher, or a commander with a silo
	KT1_CHECK(SoftStopOf(true, true, true) == Soft::ClearOrders);
	KT1_CHECK(SoftStopOf(false, true, false) == Soft::ReduceQueue);   // a factory
	KT1_CHECK(SoftStopOf(false, false, true) == Soft::ReduceQueue);   // an upgrading extractor or radar
	KT1_CHECK(SoftStopOf(false, false, false) == Soft::Stop);
}

KT1_CASE("INPUT-ARMED-SELECTION", "OR16: a new selection ends the armed order unless it only shrank and is not empty (faf-re CWldSession.cpp:10647-10657)") {
	using KT1::Core::Input::KeepArmed;
	KT1_CHECK(KeepArmed({1, 2, 3}, {1, 2, 3}) && KeepArmed({1, 2, 3}, {1, 3}) && KeepArmed({1, 2, 3}, {2}));
	KT1_CHECK(!KeepArmed({1, 2, 3}, {}) && !KeepArmed({1, 2}, {1, 2, 3}) && !KeepArmed({1, 2}, {1, 4}) && !KeepArmed({1, 2}, {3}));
	KT1_CHECK(KeepArmed({}, {}) && !KeepArmed({}, {5}));
}

KT1_CASE("INPUT-RETICLE-BATCH-DEFAULT", "the markers in one piece are off unless a player sets KT1ReticleBatch") {
	KT1_CHECK(!KT1::Core::Input::RETICLE_BATCH_DEFAULT);
}

KT1_CASE("INPUT-RETICLE-MESH", "KT1ReticleBatch: one strip with the points of every band drawn by itself, in the same order") {
	const auto height = [](float x, float z) { return std::sin(x * 0.05f) * 9.0f + z * 0.1f; };
	const ReticleStyle look{1.5f, 6.0f, 0.6f, {0.0f, 0.7f}, {0.0f, 0.0f}, {1.0f, 0.95f}};
	const std::vector<ReticleSite> sites{{100, 200, -50, 18, 0.9f, 1}, {150, 210, 30, 6, 0.6f, 1}, {-40, 900, 0, 70, 3.5f, 0.4f}};
	std::vector<ReticlePoint> plain;
	const auto band = [&](const ReticleSite& p, const Bracket& pts, float d1, float d2, ReticleTone a, ReticleTone b) {   // KT1InputReticle.cpp Band
		const auto off = MitreOffsets(pts);
		for (size_t i = 0; i + 1 < pts.size(); ++i) {
			const float sx = pts[i + 1].x - pts[i].x, sz = pts[i + 1].z - pts[i].z;
			const int steps = std::max(1, static_cast<int>(std::ceil(std::hypot(sx, sz) / look.step)));
			for (int j = i == 0 ? 0 : 1; j <= steps; ++j) {
				const float t = static_cast<float>(j) / static_cast<float>(steps);
				const float x = p.x + pts[i].x + sx * t, z = p.z + pts[i].z + sz * t;
				const float ox = off[i].x + (off[i + 1].x - off[i].x) * t, oz = off[i].z + (off[i + 1].z - off[i].z) * t;
				for (const auto& [d, tone]: {std::pair{d1, a}, std::pair{d2, b}})
					plain.push_back({x + ox * d, std::max(height(x + ox * d, z + oz * d), p.base) + look.lift, z + oz * d, tone.grey, tone.grey, tone.grey, tone.alpha});
			}
		}
	};
	constexpr std::array<Xz, 4> SIGNS{{{1.0f, 1.0f}, {-1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, -1.0f}}};
	for (const auto& p: sites) for (const auto& s: SIGNS) {
		const float h = p.stroke * 0.5f, glow = look.glow * p.share;
		const auto b = ReticleBracket(p.half, s.x, s.z, p.share);
		band(p, b, -h, h, look.edge, look.edge);
		band(p, b, h, h + glow, look.edge, look.out);
		band(p, b, -h, -h - glow, look.edge, look.out);
	}
	for (const auto& p: sites) for (const auto& s: SIGNS) band(p, ReticleBracket(p.half, s.x, s.z, p.share), -p.stroke * 0.5f, p.stroke * 0.5f, look.white, look.white);

	ReticleMesh mesh;
	mesh.Build(sites, look, height);
	const auto& strip = mesh.Build(sites, look, height);   // the second picture starts afresh
	// the triangles that have an area are those of the bands
	const auto same = [](const ReticlePoint& a, const ReticlePoint& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
	std::vector<ReticlePoint> kept;
	for (size_t i = 0; i < strip.size(); ++i) {
		if (i > 0 && same(strip[i], strip[i - 1]) && i + 2 < strip.size() && same(strip[i + 1], strip[i + 2])) { ++i; continue; }   // a join: two points
		kept.push_back(strip[i]);
	}
	KT1_CHECK_EQ(kept.size(), plain.size());
	bool equal = kept.size() == plain.size();
	for (size_t i = 0; equal && i < kept.size(); ++i) equal = kept[i] == plain[i];
	KT1_CHECK(equal);
	KT1_CHECK(mesh.Build({}, look, height).empty());
}
