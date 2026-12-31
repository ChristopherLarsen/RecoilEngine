/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxGuard Core, engine-free. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only FXG-

#include "../KT1Test.h"

#include "Game/KT1/Core/Front/Presets.h"
#include "Game/KT1/Core/FxGuard/Guard.h"

#include <map>

using namespace KT1::Core::FxGuard;

namespace {

void Feed(Guard& g, float fps, float seconds) {
	for (int i = 0; i < static_cast<int>(fps * seconds); ++i) g.Frame(1.0f / fps);
}

struct Fake {
	std::map<std::string, std::string> set;
	std::vector<std::string> commands;
	SettingsIo Io() {
		return {[this](const std::string& k) { const auto it = set.find(k); return it == set.end() ? std::string() : it->second; },
			[this](const std::string& k, const std::string& v) { set[k] = v; },
			[this](const std::string& c) {
				commands.push_back(c);
				if (c.rfind("water ", 0) == 0) set["Water"] = c.substr(6);
				else if (c == "shadows 0") set["Shadows"] = "0";
				else if (c.rfind("shadows ", 0) == 0) { set["Shadows"] = c.substr(8, 1); set["ShadowMapSize"] = c.substr(10); }
			}};
	}
};

} // namespace

KT1_CASE("FXG-GUARD", "the average limits below the threshold, resumes above, and holds a state") {
	GuardConfig quick;
	quick.Unsteady();
	Guard g(quick);
	KT1_CHECK(!g.Average().has_value());
	Feed(g, 50.0f, 2.0f);
	KT1_CHECK(g.Limiting());
	Feed(g, 61.0f, 8.0f);
	KT1_CHECK(g.Limiting());               // between the two figures: kept
	Feed(g, 80.0f, 8.0f);
	KT1_CHECK(!g.Limiting());
	KT1_CHECK_EQ(g.Changes(), 2);
	g.Force(30.0f);
	KT1_CHECK(g.Limiting());
	g.SetEnabled(false);
	KT1_CHECK(!g.Limiting());
	const GuardConfig c = ForDisplay({}, true, 60.0f);
	KT1_CHECK(c.threshold > 53.9f && c.threshold < 54.1f && c.resume > 56.3f && c.resume < 56.5f);
	KT1_CHECK(ForDisplay({}, true, 144.0f).threshold == 60.0f);
}

namespace {
// pictures a second: with everything, and while the guard limits, as in the match of 2026-12-26 (display at 60)
int Changes(GuardConfig c, float seconds, float full, float limited) {
	Guard g(ForDisplay(c, true, 60.0f));
	while (g.Clock() < seconds) g.Frame(1.0f / (g.Limiting() ? limited : full));
	return g.Changes();
}
} // namespace

KT1_CASE("FXG-GUARD-STEADY", "what the limit saves does not bring the effects straight back: a match that switched every 5 s switches a few times") {
	GuardConfig before;
	before.Unsteady();
	KT1_CHECK(Changes(before, 1200.0f, 40.0f, 58.5f) > 100);
	KT1_CHECK(Changes({}, 1200.0f, 40.0f, 58.5f) <= 5);
	KT1_CHECK_EQ(Changes({}, 1200.0f, 40.0f, 50.0f), 1);     // slow even without them: they stay away
	KT1_CHECK_EQ(Changes({}, 1200.0f, 58.5f, 58.5f), 0);
}

KT1_CASE("FXG-GUARD-CALM", "a hitch cuts nothing, a slow stretch does; back after an unbroken minute, four times later when that was too early") {
	Guard g(ForDisplay({}, true, 60.0f));
	Feed(g, 60.0f, 20.0f);
	g.Frame(1.0f);                         // a hitch of a second
	Feed(g, 60.0f, 20.0f);
	KT1_CHECK_EQ(g.Changes(), 0);
	Feed(g, 40.0f, 12.0f);
	KT1_CHECK(g.Limiting());
	Feed(g, 60.0f, 50.0f);
	Feed(g, 50.0f, 5.0f);                  // the minute is broken: it starts anew
	Feed(g, 60.0f, 50.0f);
	KT1_CHECK(g.Limiting());
	Feed(g, 60.0f, 20.0f);
	KT1_CHECK(!g.Limiting());
	KT1_CHECK_EQ(g.Calm(), 60.0f);
	Feed(g, 40.0f, 12.0f);
	KT1_CHECK(g.Limiting());
	KT1_CHECK_EQ(g.Calm(), 240.0f);
	Feed(g, 60.0f, 200.0f);
	KT1_CHECK(g.Limiting());
	Feed(g, 60.0f, 60.0f);
	KT1_CHECK(!g.Limiting());
	Feed(g, 60.0f, 200.0f);                // this return lasted
	Feed(g, 40.0f, 12.0f);
	KT1_CHECK(g.Limiting());
	KT1_CHECK_EQ(g.Calm(), 60.0f);
}

KT1_CASE("FXG-OVERLAY", "lowers and gives back the player's values") {
	Fake f;
	f.set["KardashevTrackScale"] = "2";
	Overlay o;
	o.Apply(true, true, f.Io());
	KT1_CHECK_EQ(f.set["KardashevDecalScale"], "0");
	KT1_CHECK_EQ(f.set["KardashevFxScale"], "0.5");
	f.set["KardashevTrackScale"] = "1.5";   // saved in Options meanwhile
	o.Apply(false, true, f.Io());
	KT1_CHECK_EQ(f.set["KardashevTrackScale"], "0");
	o.Apply(false, false, f.Io());
	KT1_CHECK_EQ(f.set["KardashevFxScale"], "1");
	KT1_CHECK_EQ(f.set["KardashevDecalScale"], "0");
	o.Release(f.Io());
	KT1_CHECK_EQ(f.set["KardashevDecalScale"], "1");
	KT1_CHECK_EQ(f.set["KardashevTrackScale"], "1.5");
}

KT1_CASE("FXG-OVERLAY-MARKS", "where the marks fade by themselves, the limit leaves their values alone and gives back what it held") {
	Fake f;
	Overlay o;
	o.Apply(true, true, f.Io(), false);
	KT1_CHECK(f.set["KardashevDecalScale"].empty() && f.set["KardashevTrackScale"].empty());
	KT1_CHECK_EQ(f.set["KardashevFxScale"], "0.5");
	o.Apply(true, true, f.Io());
	KT1_CHECK_EQ(f.set["KardashevTrackScale"], "0");
	o.Apply(true, true, f.Io(), false);
	KT1_CHECK_EQ(f.set["KardashevTrackScale"], "1");
	KT1_CHECK_EQ(f.set["KardashevFxScale"], "0.5");
	o.Apply(false, true, f.Io(), false);   // the player's decal switch still counts
	KT1_CHECK_EQ(f.set["KardashevTrackScale"], "0");
}

KT1_CASE("FXG-OVERLAY-PLAYER", "publishes the player's own value while it holds one, for once-per-match setup") {
	Fake f;
	f.set["KardashevDecalScale"] = "0.5";
	Overlay o;
	o.Apply(true, true, f.Io());
	KT1_CHECK_EQ(f.set["KardashevDecalScale"], "0");
	KT1_CHECK_EQ(f.set["KardashevDecalScalePlayer"], "0.5");
	o.Apply(false, true, f.Io());   // the player's decal switch off: their own 0
	KT1_CHECK_EQ(f.set["KardashevDecalScalePlayer"], "0");
	o.Release(f.Io());
	KT1_CHECK_EQ(f.set["KardashevDecalScale"], "0.5");
	KT1_CHECK_EQ(f.set["KardashevDecalScalePlayer"], "");
}

KT1_CASE("FXG-OVERLAY-OLD-KEY", "a scale saved under the old key is the player's own value") {
	Fake f;
	f.set["SplinterFxScale"] = "0.25";
	Overlay o;
	o.Apply(true, true, f.Io());
	KT1_CHECK_EQ(f.set["KardashevFxScale"], "0.25");   // never raised above the player's own
	o.Release(f.Io());
	KT1_CHECK_EQ(f.set["KardashevFxScale"], "0.25");
}

KT1_CASE("FXG-LADDER", "steps the shadows down in order, once each, never the water, and puts back what the player kept") {
	Fake f;
	f.set = {{"Water", "4"}, {"Shadows", "1"}, {"ShadowMapSize", "8192"}};
	Ladder l;
	std::string got;
	for (int t = 0; t < 60; ++t) {
		const std::string s = l.Update(1.0f, 40.0f, static_cast<float>(t), f.Io());
		if (!s.empty()) got += s + ";";
	}
	KT1_CHECK_EQ(got, "shadow_size;shadows_off;");
	KT1_CHECK_EQ(f.set["Water"], "4");       // owner 2026-12-30: the water is never cut
	for (const std::string& c: f.commands) KT1_CHECK(c.rfind("water", 0) != 0);
	KT1_CHECK_EQ(f.set["KardashevGfxLadderRestore"], "Water:4,Shadows:1,ShadowMapSize:8192");
	f.set["Water"] = "2";                    // the player's, since
	KT1_CHECK_EQ(static_cast<int>(l.Restore(f.Io())), 2);
	KT1_CHECK_EQ(f.set["Water"], "2");
	KT1_CHECK_EQ(f.set["ShadowMapSize"], "8192");
	KT1_CHECK_EQ(f.set["KardashevGfxLadderRestore"], "");
	f.set["KardashevGfxLadderRestore"] = "Water:3,Shadows:0,ShadowMapSize:1024";
	KT1_CHECK(Ladder::Recover(f.Io()));
	KT1_CHECK(f.set["Water"] == "3" && f.set["Shadows"] == "0");
	KT1_CHECK(!Ladder::Recover(f.Io()));
	KT1_CHECK_EQ(LowerPreset("High"), "medium");
	KT1_CHECK_EQ(LowerPreset("low"), "");
	Ladder late;
	for (int t = 0; t < 30; ++t) KT1_CHECK(late.Update(1.0f, 40.0f, 181.0f, f.Io()).empty());
}

KT1_CASE("FXG-ULTRA", "Ultra retains the player's shadow choice under sustained load") {
	for (const std::string shadows: {"0", "1"}) {
		Fake f;
		f.set = {{"Water", "4"}, {"Shadows", shadows}, {"ShadowMapSize", "8192"}, {"KardashevGfxPreset", "ultra"}};
		Ladder l;
		for (int t = 0; t < 60; ++t) {
			l.Update(1.0f, 40.0f, static_cast<float>(t), f.Io());
			KT1_CHECK_EQ(f.set["Shadows"], shadows);
		}
		KT1_CHECK_EQ(f.set["Water"], "4");
		KT1_CHECK_EQ(f.set["ShadowMapSize"], shadows == "1" ? "2048" : "8192");
		l.Restore(f.Io());
		KT1_CHECK_EQ(f.set["Shadows"], shadows);
		KT1_CHECK_EQ(f.set["Water"], "4");
	}
}

KT1_CASE("FXG-MARKS-DEFAULT", "the fading ground marks are off unless a player switches them on, in the settings too") {
	KT1_CHECK(!AUTO_MARKS_DEFAULT);
	bool found = false;
	for (const auto& effect: KT1::Core::Front::EFFECTS) if (std::string(effect.key) == "KardashevAutoMarks") {
		found = true;
		KT1_CHECK(!KT1::Core::Front::EffectOn("", effect.def) && KT1::Core::Front::EffectOn("1", effect.def));
	}
	KT1_CHECK(found);
}
