/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudEconomy/Levels.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"
#include "Game/KT1/Core/HudEconomy/Sources.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

#include <algorithm>
#include <cmath>

using namespace KT1::Core::HudEconomy;

KT1_CASE("HUD-ECO-OVERLAY", "per-unit labels retain fractional rates and never give zero an income or expense sign") {
	KT1_CHECK(OverlayRate(0) == "0" && OverlayRate(-0.01f) == "0");
	KT1_CHECK(OverlayRate(-0.1f) == "-0.1" && OverlayRate(0.1f) == "+0.1");
	KT1_CHECK(OverlayRate(10) == "+10" && OverlayRate(-12345) == "-12345");
}

KT1_CASE("HUD-ECO-SHORTAGE", "the empty requested rate and limiting tooltip inputs are different from an unreadable store") {
	// DESIGN: fixture matches the two resource read paths in the original eco_readout.lua.
	Resource power;
	power.store = 0.0f;
	power.capacity = 1000.0f;
	power.income = 2.0f;
	power.request = 8.0f;
	power.granted = 2.0f;
	const auto row = Read(power, false, Level::Clear);
	KT1_CHECK(row.requested && row.limiting && *row.limiting == 0.25f);
	KT1_CHECK(row.status == Level::Alert && row.rateRole == RateRole::Alert && !row.showEta);
	KT1_CHECK(row.word == "STALLING" && WorkPercent(*row.limiting) == 25);
	KT1_CHECK_EQ(row.spend, 8.0f);
	KT1_CHECK_EQ(row.net, -6.0f);
	power.store = 0.25f;
	const auto low = Read(power, false, Level::Clear);
	KT1_CHECK(low.requested && low.rateRole == RateRole::Caution);
	Readout rate;
	rate.net = -0.3f;
	rate.rateRole = RateRole::Caution;
	KT1_CHECK(ShownRole(rate) == RateRole::Healthy);     // "+0" in the colour of a loss
	rate.net = -0.6f;
	KT1_CHECK(ShownRole(rate) == RateRole::Caution);     // "-1"
	rate.net = -0.3f;
	rate.rateRole = RateRole::Alert;
	KT1_CHECK(ShownRole(rate) == RateRole::Alert);       // an empty store stays red
	power.store.reset();
	KT1_CHECK(!Read(power, false, Level::Clear).limiting);
	power.store = 0.0f;
	power.granted = 0.0f;
	KT1_CHECK(Read(power, false, Level::Clear).limiting == 0.0f);
	power.granted = 7.99f;
	KT1_CHECK(!Read(power, false, Level::Clear).limiting);
}

KT1_CASE("HUD-ECO-LOW-FLASH", "falling Power below a fifth of the store flashes white and grey (lua.nx2 economy.lua:282-303)") {
	Resource r;
	r.capacity = 1000.0f;
	r.store = 199.0f;
	r.request = r.granted = 8.0f;
	KT1_CHECK(Read(r, false, Level::Clear).lowFlash && !Read(r, true, Level::Clear).lowFlash);   // Power only
	r.store = 200.0f;
	KT1_CHECK(!Read(r, false, Level::Clear).lowFlash);
	r.store = 0.0f;
	KT1_CHECK(!Read(r, false, Level::Clear).lowFlash);   // empty: steady red
	r.store = 100.0f;
	r.income = 9.0f;
	KT1_CHECK(!Read(r, false, Level::Clear).lowFlash);   // rising
	LowFlash f;
	KT1_CHECK(f.Next(false) == nullptr);
	KT1_CHECK(std::string(f.Next(true)) == "#ffffff" && std::string(f.Next(true)) == "#404040" && std::string(f.Next(true)) == "#ffffff");
	KT1_CHECK(f.Next(false) == nullptr);
}

KT1_CASE("HUD-ECO-FULL-FLASH", "ui-scan PAN-091: a full Material store flashes the rate while it is not falling, and gives up after 100 steps (lua.nx2 economy.lua:240-275)") {
	Resource r;
	r.capacity = 1000.0f;
	r.store = 1000.0f;
	r.income = 2.0f;
	KT1_CHECK(Read(r, true, Level::Clear).storeFull);
	r.store = 990.0f;
	KT1_CHECK(!Read(r, true, Level::Clear).storeFull);
	FullFlash f;
	KT1_CHECK(f.Next(false, false) == nullptr);
	KT1_CHECK(std::string(f.Next(true, false)) == "#ffffff" && std::string(f.Next(true, false)) == "#404040");
	KT1_CHECK(f.Next(true, true) == nullptr && f.steps == 2);   // falling: its own colour, the count stands
	for (int i = 2; i < 100; ++i) KT1_CHECK(std::string(f.Next(true, false)) == (i % 2 ? "#404040" : "#ffffff"));
	for (int i = 0; i < 3; ++i) KT1_CHECK(std::string(f.Next(true, false)) == "#ffffff");   // given up: steady
	KT1_CHECK(f.Next(false, false) == nullptr && f.steps == 0);   // no longer full: the count starts again
	KT1_CHECK(f.Next(true, false) != nullptr && f.steps == 1);
}

KT1_CASE("HUD-ECO-IDLE", "efficiency follows income up to one per second when there is no spending") {
	Resource row;
	KT1_CHECK_EQ(Read(row, false, Level::Clear).efficiency, 0.0f);
	row.income = 0.25f;
	KT1_CHECK_EQ(Read(row, false, Level::Clear).efficiency, 0.25f);
	row.reclaim = 2.0f;
	KT1_CHECK_EQ(Read(row, false, Level::Clear).efficiency, 1.0f);
}

KT1_CASE("HUD-ECO-WARNING", "full Material is wasting above the dead band; warnings follow the original's percent bands") {
	// DESIGN: fixtures exercise steady UI-306 warnings with the original Material thresholds.
	Resource material;
	material.capacity = 1000.0f;
	material.store = 1000.0f;
	material.income = 10.0f;
	material.request = 4.0f;
	material.granted = 4.0f;
	const auto full = Read(material, true, Level::Clear);
	KT1_CHECK(full.word == "WASTING 6/s" && full.status == Level::Alert && !full.showEta);
	KT1_CHECK(full.eta == "full" && full.rateRole == RateRole::Healthy);
	// PARITY economy.lua:339-366: whole-percent efficiency; at exactly 1 % the state is kept; no storage margin.
	material.store = 780.0f;
	KT1_CHECK(Read(material, true, Level::Alert).warning == Level::Clear);
	material.store = 900.0f;
	material.income = 0.04f;   // 1 % of 4
	KT1_CHECK(Read(material, true, Level::Alert).warning == Level::Alert);
	KT1_CHECK(Read(material, true, Level::Clear).warning == Level::Clear);
	material.income = 0.0f;
	KT1_CHECK(Read(material, true, Level::Alert).warning == Level::Clear);
	Resource power;
	power.capacity = 1000.0f;
	power.store = 100.0f;
	power.request = 4.0f;
	power.granted = 4.0f;
	KT1_CHECK(Read(power, false, Level::Clear).warning == Level::Alert);   // 0 %
	power.income = 4.0f;
	KT1_CHECK(Read(power, false, Level::Alert).warning == Level::Clear);   // 100 %
}

KT1_CASE("HUD-ECO-STORAGE", "18-021: fill stays within the available width across debit and capacity changes") {
	Resource store;
	store.capacity = 100;
	store.store = -0.25f;
	KT1_CHECK_EQ(Read(store, false, Level::Clear).fill, 0.0f);
	store.store = 25;
	KT1_CHECK_EQ(Read(store, true, Level::Clear).fill, 25.0f);
	store.capacity = 10;
	KT1_CHECK_EQ(Read(store, true, Level::Clear).fill, 100.0f);
	store.capacity = 0;
	KT1_CHECK_EQ(Read(store, false, Level::Clear).fill, 0.0f);
}

KT1_CASE("HUD-ECO-RECLAIM-ETA", "reclaim is included in balance and net and excluded from displayed production") {
	// DESIGN: explicit fixtures for UI-GAP-009, UI-GAP-021 and ECO-PANEL-04.
	Resource material;
	material.store = 500.0f;
	material.capacity = 1000.0f;
	material.income = 10.0f;
	material.reclaim = 4.0f;
	material.request = 8.0f;
	material.granted = 6.0f;
	const auto row = Read(material, true, Level::Clear);
	KT1_CHECK_EQ(row.income, 10.0f);
	KT1_CHECK_EQ(row.reclaim, 4.0f);
	KT1_CHECK_EQ(row.net, 8.0f);
	KT1_CHECK_EQ(row.fill, 50.0f);
	KT1_CHECK_EQ(row.balanceIn, 50.0f);
	KT1_CHECK(row.eta == "full in 1:02");
	KT1_CHECK(SignedNet(-0.2f) == "0" && SignedNet(row.net) == "+8" && PlainInt(9999999.0f) == "9999999");
	KT1_CHECK(Face(0.0f) == "0" && Face(-5.0f) == "0" && Face(999.4f) == "999" && Face(999.5f) == "1,000" && Face(1234567.0f) == "1,234,567");
	KT1_CHECK(Face(99999990.0f) == "99,999,992" && Face(1e8f) == "99,999,999" && Face(2e9f) == "99,999,999" && Face(1e30f) == "99,999,999");
	KT1_CHECK(FaceNet(0.0f) == "+0" && FaceNet(-0.3f) == "+0" && FaceNet(12500.0f) == "+12,500" && FaceNet(-999.0f) == "-999" && FaceNet(-1000.0f) == "-1,000" && FaceNet(-2e9f) == "-99,999,999" && FaceNet(NAN) == "+0");
	const auto size = [](bool bulkhead, float store, float capacity, float net) {
		return FaceSize(bulkhead, std::max({store, capacity, std::fabs(net)}), Face(store).size() + Face(capacity).size() + FaceNet(net).size(), 0);
	};
	KT1_CHECK(size(false, 9000, 9999, 50) == Size::Usual && size(false, 885600, 1152000, 10350) == Size::Dense && size(false, 9999999, 9999999, 1234567) == Size::Tight);
	KT1_CHECK(size(true, 885600, 1152000, 10350) == Size::Usual && size(true, 1152000, 1152000, 10350) == Size::Dense && size(true, 9999999, 9999999, 1234567) == Size::Dense);
	KT1_CHECK(size(false, 9999999, 9999999, 10000) == Size::Dense && size(false, 9999999, 9999999, 100000) == Size::Tight && size(true, 2e9f, 2e9f, 2e9f) == Size::Tight);
	KT1_CHECK(FaceSize(false, 0, 0, 25) == Size::Tight && FaceSize(true, 0, 0, 25) == Size::Usual);   // Bulkhead's low line is a panel wide
	KT1_CHECK(ReclaimFigures("0.0", "50.0", true) == "+0.0/s  total 50.0  \xC2\xB7 store full");
	KT1_CHECK(ReclaimFigures("25.0", "50.0", false) == "+25.0/s  total 50.0");
}

namespace {

struct Army {                            // DESIGN: a Material and a Power store of 1000
	Resource material, power;
	Army() {
		material.store = power.store = 500.0f;
		material.capacity = power.capacity = 1000.0f;
		material.request = material.granted = power.request = power.granted = 10.0f;
		material.income = power.income = 20.0f;
	}
	void Into(Levels& levels, bool flashes = true) const {
		levels.Read(Read(material, true, Level::Clear), Read(power, false, Level::Clear), flashes);
	}
};
bool Flashes(const Levels& levels, Alarm colour) { return levels.Flash() == Levels::STRONG && levels.FlashColour() == colour; }

} // namespace

KT1_CASE("HUD-ECO-SHARE", "build speed is the lower share of Material and Power, 100 % with any in store; the deficit is what Power lacks") {
	Army army;
	const auto speed = [&] { return BuildSpeed(Read(army.material, true, Level::Clear), Read(army.power, false, Level::Clear)); };
	const auto deficit = [&] { return Deficit(Read(army.power, false, Level::Clear)); };
	army.power.granted = 7.1f;               // short this moment, but there is some in store
	KT1_CHECK(speed() == 100 && deficit() == 0);
	army.power.store = 0.0f;
	KT1_CHECK(speed() == 71 && deficit() == 29);
	army.material.store = 0.0f;
	army.material.granted = 4.0f;
	KT1_CHECK(speed() == 40 && deficit() == 29);
	army.power.store = 1.0f;
	KT1_CHECK(speed() == 40 && deficit() == 0);
}

KT1_CASE("HUD-ECO-LEVELS", "one border colour at a time, Power first; only the start of a state flashes") {
	Army army;
	Levels levels;
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::None && levels.Flash() == 0.0f);
	army.power.store = 0.0f;                 // Power at 0
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::Low && Flashes(levels, Alarm::Low));
	levels.Pass(0.25f);
	KT1_CHECK(levels.Flash() == Levels::STRONG / 2);
	levels.Pass(1.0f);
	KT1_CHECK(levels.Flash() == 0.0f);
	army.material.store = 1000.0f;           // Material starts to overflow while Power is at 0
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::Low && levels.Flash() == 0.0f);
	army.power.store = 500.0f;               // Power comes back while Material overflows
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::Over && levels.Flash() == 0.0f);
	army.material.store = 500.0f;
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::None && levels.Flash() == 0.0f);
	army.material.store = 1000.0f;           // Material full and overflowing
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::Over && Flashes(levels, Alarm::Over));
	army.power.store = 0.0f;
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::Low && Flashes(levels, Alarm::Low));
}

KT1_CASE("HUD-ECO-LEVELS-AWAY", "a state ends once the level has moved 5 % of the store away; Material at 0, Power full and a full store that falls change nothing") {
	Army army;
	Levels levels;
	army.Into(levels);
	const auto at = [&](std::optional<float>& store, float value) { store = value; army.Into(levels); return levels.Border(); };
	at(army.power.store, 0.0f);
	levels.Pass(Levels::FLASH);
	KT1_CHECK(at(army.power.store, 49.0f) == Alarm::Low);
	KT1_CHECK(at(army.power.store, 0.0f) == Alarm::Low && levels.Flash() == 0.0f);
	KT1_CHECK(at(army.power.store, 51.0f) == Alarm::None);
	KT1_CHECK(at(army.power.store, 40.0f) == Alarm::None);
	KT1_CHECK(at(army.power.store, 1000.0f) == Alarm::None && at(army.material.store, 0.0f) == Alarm::None);
	army.material.income = 0.0f;
	KT1_CHECK(at(army.material.store, 1000.0f) == Alarm::None);
	army.material.income = 20.0f;
	KT1_CHECK(at(army.material.store, 1000.0f) == Alarm::Over);
	levels.Pass(Levels::FLASH);
	KT1_CHECK(at(army.material.store, 951.0f) == Alarm::Over && at(army.material.store, 1000.0f) == Alarm::Over && levels.Flash() == 0.0f);
	KT1_CHECK(at(army.material.store, 949.0f) == Alarm::None);
}

KT1_CASE("HUD-ECO-LEVELS-QUIET", "no flash for the first figures after a reset and none with the motion option on; the border shows all the same") {
	Army army;
	army.power.store = 0.0f;
	Levels levels;
	army.Into(levels);
	KT1_CHECK(levels.Border() == Alarm::Low && levels.Flash() == 0.0f);
	levels.Reset();
	KT1_CHECK(levels.Border() == Alarm::None);
	army.power.store = 500.0f;
	army.Into(levels, false);
	army.power.store = 0.0f;
	army.Into(levels, false);
	KT1_CHECK(levels.Border() == Alarm::Low && levels.Flash() == 0.0f);
}

KT1_CASE("HUD-ECO-SOURCES", "the lines of the box add up to the panel's income and spending; work is what upkeep leaves of the grant") {
	KT1_CHECK(KindOf(Is("T1-BLD-MEX"), false, false, false) == Kind::Extractor && KindOf(Is("T2-BLD-MFAB", Race::Arachnid), true, false, false) == Kind::Converter);
	KT1_CHECK(KindOf(Is("T1-BLD-HYDRO", Race::Grey), false, false, false) == Kind::Generator && KindOf(Is("T4-BLD-PGEN", Race::Grey), false, false, false) == Kind::Generator);
	KT1_CHECK(KindOf(Is("T1-BLD-RADAR"), false, true, false) == Kind::Sensor && KindOf(Is("T2-BLD-SHIELD"), false, true, false) == Kind::Sensor);
	KT1_CHECK(KindOf(Is("T3-LAND-DEPUTY"), false, true, false) == Kind::Other && KindOf({}, false, true, true) == Kind::Other);   // both with a shield
	const auto unit = [](KT1::Core::Economy::Amounts made, KT1::Core::Economy::Amounts upkeep, bool running = true) {
		KT1::Core::Economy::UnitRates out;
		out.made = made;
		out.upkeep = out.used = upkeep;
		out.powerDemand = running ? upkeep.e : 120.0f;
		out.running = running;
		return out;
	};
	Sources from;
	from.Add(Kind::Extractor, unit({30, 0}, {0, 15}));
	from.Add(Kind::Generator, unit({95, 520}, {}));
	from.Add(Kind::Converter, unit({12, 0}, {0, 120}));
	from.Add(Kind::Converter, unit({}, {}, false));
	from.Add(Kind::Sensor, unit({}, {0, 60}));
	from.Add(Kind::Other, unit({1, 20}, {0, 5}));
	KT1_CHECK(from.convertersOn == 1 && from.convertersOff == 1 && from.convertersNeed == 240.0f);
	Resource power;
	power.store = 0.0f;
	power.reclaim = 7.0f;
	power.income = 540.0f;
	power.request = 900.0f;
	power.granted = 547.0f;
	const auto sum = [](const std::vector<Line>& lines, bool income) {
		float out = 0;
		for (const auto& line: lines) if ((line.amount > 0) == income) out += line.amount;
		return out;
	};
	auto lines = Lines(from, false, power);
	KT1_CHECK(sum(lines, true) == 547.0f && sum(lines, false) == -900.0f);
	KT1_CHECK(lines.back().text == std::string_view("missing") && lines.back().amount == -353.0f);
	KT1_CHECK(lines[lines.size() - 2].amount == -352.0f);   // 547 less 15, 120 and 60; another unit's upkeep is in it
	power.store = 300.0f;
	lines = Lines(from, false, power);
	KT1_CHECK(lines.back().text == std::string_view("building"));
	Resource material;
	material.store = 5.0f;
	material.granted = 40.0f;
	lines = Lines(from, true, material);
	KT1_CHECK(lines.size() == 5 && sum(lines, true) == 138.0f && lines.back().amount == -40.0f);
	Sources idle;                             // converters that are all off still have their line, on both sides
	idle.Add(Kind::Converter, unit({}, {}, false));
	KT1_CHECK(Lines(idle, true, Resource()).front().text == std::string_view("converters") && Lines(idle, true, Resource()).size() == 2);
	lines = Lines(idle, false, Resource());
	KT1_CHECK(lines.size() == 2 && lines.front().text == std::string_view("converters") && lines.front().amount == 0.0f);
}
