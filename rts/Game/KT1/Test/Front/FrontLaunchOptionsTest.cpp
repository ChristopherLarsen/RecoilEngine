/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 26-036 display changes, 26-056 command line, 26-059 splash and intro.

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/CmdLine.h"
#include "Game/KT1/Core/Front/DisplayChange.h"
#include "Game/KT1/Core/Front/Splash.h"

using namespace KT1::Core::Front;

KT1_CASE("DISPCHG-AA", "26-036: anti-aliasing takes the largest step the card offers and the player asked for") {
	KT1_CHECK_EQ(AaStep(16, 8), 8);
	KT1_CHECK_EQ(AaStep(6, 16), 4);
	KT1_CHECK_EQ(AaStep(1, 16), 0);
	KT1_CHECK_EQ(AaStep(4, 0), 0);
}

KT1_CASE("DISPCHG-APPLIES", "26-036: size, mode and vsync apply at once; anti-aliasing at once only when the draw side can") {
	DisplayValues now{"windowed", 1, 1280, 720, true, 2};
	DisplayValues next = now;
	KT1_CHECK(AppliesAs(now, next, true) == Applies::Nothing);
	next.w = 1920;
	next.h = 1080;
	next.vsync = false;
	KT1_CHECK(AppliesAs(now, next, false) == Applies::Live);
	next.aa = 8;
	KT1_CHECK(AppliesAs(now, next, false) == Applies::Restart);
	KT1_CHECK(AppliesAs(now, next, true) == Applies::Live);
	KT1_CHECK_EQ(LiveValues(now, next, false).aa, 2);
	KT1_CHECK_EQ(LiveValues(now, next, false).w, 1920);
	KT1_CHECK_EQ(LiveValues(now, next, true).aa, 8);
}

KT1_CASE("DISPCHG-TRIAL", "26-036: a change not kept in time reverts once; a kept one stays") {
	const DisplayValues was{"fullscreen", 1, 1920, 1080, true, 4};
	Trial t;
	KT1_CHECK(!t.Step(100.0f));
	t.Begin(was);
	KT1_CHECK(!t.Step(Trial::SECONDS - 1.0f));
	KT1_CHECK(t.Step(2.0f));
	KT1_CHECK(t.before == was && !t.open);
	KT1_CHECK(!t.Step(1.0f));
	t.Begin(was);
	t.Keep();
	KT1_CHECK(!t.Step(100.0f));
}

KT1_CASE("CMDLINE-STARTS", "26-056: the switches give a map, host, join, replay or load start") {
	CmdLine c = ParseCmdLine({"--map", "Sunken Meadow"});
	KT1_CHECK(c.kind == StartKind::Map && c.map == "Sunken Meadow" && c.error.empty());
	c = ParseCmdLine({"--host", "--map=Sunken Meadow"});
	KT1_CHECK(c.kind == StartKind::Host && c.map == "Sunken Meadow" && c.error.empty());
	c = ParseCmdLine({"/join", "10.0.0.5:8452"});
	KT1_CHECK(c.kind == StartKind::Join && c.target == "10.0.0.5:8452");
	c = ParseCmdLine({"--replay", "a.kdr"});
	KT1_CHECK(c.kind == StartKind::Replay && c.target == "a.kdr");
	c = ParseCmdLine({"--load=slot1"});
	KT1_CHECK(c.kind == StartKind::Load && c.target == "slot1");
	KT1_CHECK(ParseCmdLine({}).kind == StartKind::Menu);
}

KT1_CASE("CMDLINE-WINDOW", "26-056: windowed and a size; a lone width gives 16:9; bad values are named") {
	CmdLine c = ParseCmdLine({"--windowed", "--width", "1600"});
	KT1_CHECK(c.windowed && c.width == 1600 && c.HeightOrDefault() == 900 && c.error.empty());
	c = ParseCmdLine({"--width", "1280", "--height", "800"});
	KT1_CHECK_EQ(c.HeightOrDefault(), 800);
	KT1_CHECK(ParseCmdLine({"--width", "wide"}).error == "cmdline.bad_number:width");
	KT1_CHECK(ParseCmdLine({"--height", "800"}).error == "cmdline.height_needs_width");
	KT1_CHECK(ParseCmdLine({"--windowed", "--fullscreen"}).error == "cmdline.window_mode");
}

KT1_CASE("CMDLINE-STRICT", "26-056: two start kinds or a missing value fail; unknown switches are kept, never fatal") {
	KT1_CHECK(ParseCmdLine({"--join", "a", "--replay", "b"}).error == "cmdline.one_start");
	KT1_CHECK(ParseCmdLine({"--join"}).error == "cmdline.missing_value:join");
	const CmdLine c = ParseCmdLine({"--bogus", "--skip-intro", "stray"});
	KT1_CHECK(c.error.empty() && c.skipIntro && c.unknown.size() == 2);
}

namespace {
std::vector<SplashItem> Items() {
	return {{"logo", 2.0f, false, true}, {"intro", 10.0f, true, true}, {"notice", 3.0f, false, false}};
}
}

KT1_CASE("SPLASH-PLAN", "26-059: skipping intros drops the movies and keeps the splash screens") {
	KT1_CHECK_EQ(SplashPlan(Items(), false).size(), size_t(3));
	const auto plan = SplashPlan(Items(), true);
	KT1_CHECK(plan.size() == 2 && plan[0].name == "logo" && plan[1].name == "notice");
}

KT1_CASE("SPLASH-PLAY", "26-059: screens run their time; a movie skips at once, a splash after its hold, a fixed one never") {
	SplashPlayer p(SplashPlan(Items(), false));
	KT1_CHECK(!p.Skip());                       // the logo is held
	p.Step(SPLASH_HOLD + 0.1f);
	KT1_CHECK(p.Skip() && p.Current()->name == "intro");
	KT1_CHECK(p.Skip() && p.Current()->name == "notice");   // a movie skips at once
	KT1_CHECK(!p.Skip());
	p.Step(2.9f);
	KT1_CHECK(!p.Done());
	p.Step(0.2f);
	KT1_CHECK(p.Done() && p.Current() == nullptr && !p.Skip());
}
