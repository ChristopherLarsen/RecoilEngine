/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudEconomy/Archive.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"

using namespace KT1::Core::HudEconomy;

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
	power.store.reset();
	KT1_CHECK(!Read(power, false, Level::Clear).limiting);
	power.store = 0.0f;
	power.granted = 0.0f;
	KT1_CHECK(Read(power, false, Level::Clear).limiting == 0.0f);
	power.granted = 7.99f;
	KT1_CHECK(!Read(power, false, Level::Clear).limiting);
}

KT1_CASE("HUD-ECO-WARNING", "full Material is wasting above the dead band and an alert survives its exit margin") {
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
	material.income = 7.6f;
	material.store = 780.0f;
	KT1_CHECK(Read(material, true, Level::Clear).warning == Level::Clear);
	KT1_CHECK(Read(material, true, Level::Alert).warning == Level::Alert);
	material.store = 750.0f;
	KT1_CHECK(Read(material, true, Level::Alert).warning == Level::Clear);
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

KT1_CASE("HUD-ECO-ARCHIVE-MODE", "the archive default preserves normal selector precedence and requires its presenter") {
	using namespace KT1::Core::Registry;
	KT1_CHECK(PreviewArchive(ARCHIVE_GAME));
	KT1_CHECK(!PreviewArchive("Kardashev Type One 0.2.0"));
	KT1_CHECK(!PreviewArchive("Kardashev Type One 0.2.1-d08-defaults"));
	SystemSwitch economy{"HudEconomy", "hud", false, false, false};
	KT1_CHECK(Resolve(economy, "", "").mode == SwitchMode::Off);
	KT1_CHECK(AllowedArchiveMode(false, Resolve(economy, "0", "1").mode));
	economy.defaultOn = true;
	KT1_CHECK(AllowedArchiveMode(true, Resolve(economy, "", "").mode));
	KT1_CHECK(!AllowedArchiveMode(true, Resolve(economy, "0", "1").mode));
	KT1_CHECK(!AllowedArchiveMode(true, Resolve(economy, "check", "").mode));
	KT1_CHECK(!AllowedArchiveMode(true, Resolve(economy, "", "check").mode));
	KT1_CHECK(!AllowedArchiveMode(true, Resolve(economy, "", "0").mode));
	KT1_CHECK(AllowedArchiveMode(true, Resolve(economy, "1", "0").mode));
}

KT1_CASE("HUD-ECO-UNAVAILABLE-READS", "empty input yields the original zero store and fully efficient idle projection") {
	for (bool material : {false, true}) {
		const auto row = Read(Resource{}, material, Level::Alert);
		KT1_CHECK(row.store == 0.0f && row.capacity == 0.0f && row.net == 0.0f);
		KT1_CHECK(row.efficiency == 1.0f && row.warning == Level::Clear && row.word == "OK");
		KT1_CHECK(!row.eta && !row.limiting && !row.requested);
	}
#ifdef _WIN32
	KT1_CHECK(PlainInt(2147483648.0f) == "-2147483648");
	KT1_CHECK(PlainInt(2147483520.0f) == "2147483520");
#endif
}
