/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"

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
	KT1_CHECK(ReclaimFigures("0.0", "50.0", true) == "+0.0/s  total 50.0  \xC2\xB7 store full");
	KT1_CHECK(ReclaimFigures("25.0", "50.0", false) == "+25.0/s  total 50.0");
}
