/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Exercise the native profile codec in memory without reading a player's settings.

#include "../KT1Test.h"
#include "LayoutChecks.h"

#include "Game/KT1/Core/Front/Profile.h"
#include "Game/KT1/Core/HudPanels/MapWindow.h"
#include "Game/KT1/Core/HudPlaces/Places.h"

using namespace KT1::Core::HudPlaces;
using namespace HudPlacesTest;

KT1_CASE("HUDPLACES-PROFILE-FLAGS", "Glass and Bulkhead keep separate map choices after serialization") {
	using KT1::Core::Front::Profile;
	using KT1::Core::Front::Value;
	using KT1::Core::HudPanels::MapWindow;
	const auto flag = [](const Value& v) -> std::optional<bool> {
		if (v.kind == Value::Kind::Bool) return v.b;
		return std::nullopt;
	};
	// Owner 2026-12-31: open from the start. A profile of an older release opens Glass once, whatever it says, and then keeps the choice.
	for (const Value& old: {Value(), Value(false), Value(true), Value("false")})
	for (const Value& closed: {Value(), Value(false), Value(true), Value(0)})
	for (const Value& away: {Value(), Value(false), Value(true), Value("true")})
	for (bool table: {false, true}) for (bool toggle: {false, true}) {
		Profile p;
		if (table) {
			Value mm = Value::Table();
			mm.Set("x", 77);
			mm.Set("expanded", true);
			mm.Set("closed", closed);
			mm.Set("away", away);
			p.data.Set("mmwin", mm);
		}
		p.data.Set("minimapHidden", old);
		const bool bulk = table && away == Value(true);
		const auto visit = [&](bool isBulk, bool flip) {
			p.data.Set("hudlook", isBulk ? "bulkhead" : "glass");
			p = Profile::Read(p.Write());
			KT1_CHECK(!p.keep);
			auto mm = p.data.At("mmwin").IsTable() ? p.data.At("mmwin") : Value::Table();
			MapWindow w;
			if (w.LoadClosed(isBulk, flag(mm.At("closed")), flag(mm.At("away")).value_or(false), flag(mm.At("shown")).value_or(false))) {
				mm.Set("closed", false);
				mm.Set("shown", true);
			}
			if (flip) {
				w.SetClosed(!w.closed, false);
				mm.Set(isBulk ? "away" : "closed", w.closed);
			}
			p.data.Set("mmwin", mm);
			p.data.Set("minimapHidden", w.closed);
			return w.closed;
		};
		KT1_CHECK(!visit(false, false));
		KT1_CHECK(visit(false, toggle) == toggle);
		KT1_CHECK(visit(false, false) == toggle);                 // the next match keeps the choice
		KT1_CHECK(visit(true, toggle) == (bulk != toggle));
		KT1_CHECK(visit(false, false) == toggle);
		KT1_CHECK(visit(true, false) == (bulk != toggle));
		if (table) {
			KT1_CHECK(p.data.At("mmwin").At("x") == Value(77));
			KT1_CHECK(p.data.At("mmwin").At("expanded") == Value(true));
		}
	}
}

KT1_CASE("HUDPLACES-PROFILE-ROLE", "Reset and Undo round trip one play layout without touching replay, other sizes or unknown data") {
	using KT1::Core::Front::Profile;
	using KT1::Core::Front::Value;
	Layout replay(1280, 720, true, false), large(1920, 1080, false, false);
	KT1_CHECK_EQ(replay.Key(), std::string("replay-1280x720"));
	KT1_CHECK_EQ(large.Key(), std::string("play-1920x1080"));
	for (const bool explicitChat: {false, true}) {
		const std::string initial = std::string("bars:696,152;map:0,184,420") + (explicitChat ? ";chat:80,110" : "");
		auto p = Profile::Read(R"(return {_v=2, future={keep=17}, places={["replay-1280x720"]="unit:260,260",["play-1920x1080"]="clk:500,500"}})");
		const auto write = [&](const Layout& at) {
			auto places = p.data.At("places");
			places.Set(at.Key(), at.Save().empty() ? Value() : Value(at.Save()));
			p.data.Set("places", places);
			p = Profile::Read(p.Write());
			KT1_CHECK(!p.keep);
			KT1_CHECK(p.data.At("future").At("keep") == Value(17));
			KT1_CHECK(p.data.At("places").At(replay.Key()) == Value("unit:260,260"));
			KT1_CHECK(p.data.At("places").At(large.Key()) == Value("clk:500,500"));
			return p.data.At("places").At(at.Key());
		};
		Layout fresh(1280, 720, false, false), classic(1280, 720, false, true);
		KT1_CHECK_EQ(fresh.Key(), std::string("play-1280x720"));
		KT1_CHECK_EQ(fresh.Key(), classic.Key());
		fresh.Load(initial);
		const auto before = Boxes(fresh);
		const auto saved = write(fresh);
		KT1_CHECK(saved == Value(initial));
		classic.Load(saved.s);
		KT1_CHECK(Clear(classic) && classic.PlaceOf(Id::Chat) == (Place{184,134}));
		classic.Reset();
		KT1_CHECK(write(classic).IsNil() && classic.CanUndo());
		classic.Undo();
		const auto restored = write(classic);
		KT1_CHECK(restored == Value(initial));
		fresh.Load(restored.s);
		KT1_CHECK_EQ(Boxes(fresh), before);
	}
}

KT1_CASE("HUDPLACES-PROFILE-REFLOW", "returning a map or clock home must look the same before and after reload") {
	for (const bool resize: {false, true}) {
		Layout live(1280, 720, false, true), reload(1280, 720, false, true);
		live.Load("bars:696,152;map:0,184,420");
		KT1_CHECK(Clear(live) && live.PlaceOf(Id::Chat) == (Place{184,134}));
		if (resize) live.Drop(Id::Map, live.Resize(live.PlaceOf(Id::Map), -216, 216));
		else live.Home(Id::Map);
		KT1_CHECK_EQ(live.Save(), std::string("bars:696,152"));
		reload.Load(live.Save());
		KT1_CHECK(Clear(live) && Clear(reload));
		KT1_CHECK(reload.PlaceOf(Id::Chat) == (Place{8,326}));
		KT1_CHECK_EQ(Boxes(live), Boxes(reload));
	}
	Layout live(1280, 720, false, false), reload(1280, 720, false, false);
	live.Load("clk:232,200");
	KT1_CHECK(live.PlaceOf(Id::Bars) == (Place{380,112}));
	live.Home(Id::Clk);
	KT1_CHECK(live.Save().empty());
	reload.Load(live.Save());
	KT1_CHECK(reload.PlaceOf(Id::Bars) == (Place{232,112}));
	KT1_CHECK_EQ(Boxes(live), Boxes(reload));
}
