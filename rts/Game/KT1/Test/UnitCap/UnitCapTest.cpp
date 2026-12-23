/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/UnitCap, engine-free (LUA-FREE S27 M3): the cases of game-build tools/test/cases/mch_cap.lua that the Core decides.

#include "../KT1Test.h"

#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Core/UnitCap/UnitCapSave.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"

using namespace KT1::Core::UnitCap;

namespace {
	struct Fake {
		std::map<int32_t, int32_t> live;            // the exact counts the engine would give
		std::vector<int32_t> ally = {0, 1};
		World w;
		Fake() {
			w.allyTeams = [this](int32_t) { return ally; };
			w.recount = [this](int32_t t) { return live[t] * MILLI; };
		}
	};
}

KT1_CASE("UCAP-CORE-REFUSE", "a producer at the cap is refused and flagged once; below it again it is restored, then cleared") {
	Fake f;
	Cap c;
	c.gaia = 9;
	c.Start({0, 1, 9}, true, 2);
	c.Created(10, 5, 0); c.Created(11, 5, 0);
	f.live[0] = 2;
	auto a = c.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 30);
	KT1_CHECK(!a.allow && a.flagWait);
	a = c.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 31);
	KT1_CHECK(!a.allow && !a.flagWait && c.waiting.at(100).front().n == 2 && c.waiting.at(100).front().since == 30);
	c.Destroyed(10);
	f.live[0] = 1;
	int restored = 0;
	auto out = c.Restores(f.w, 40, 10, [](int32_t) { return true; }, [](int32_t) { return 0; },
		[&](int32_t p, const Wait& wt) { restored += (p == 100 && wt.def == 5); });
	KT1_CHECK(restored == 1 && out.size() == 1 && c.waiting.at(100).front().restored);
	a = c.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 41);
	KT1_CHECK(a.allow && a.clearWait && c.waiting.count(100) == 0);
}

KT1_CASE("UCAP-CORE-EXEMPT", "exempt kinds and gaia are never counted or refused; no cap is never at cap") {
	Fake f;
	Cap c;
	c.gaia = 9;
	c.exempt.insert(7);
	c.Start({0, 9}, true, 1);
	c.Created(1, 7, 0); c.Created(2, 5, 9);
	KT1_CHECK(c.Count(f.w, 0) == 0 && c.counted.empty());
	KT1_CHECK(c.AllowCreation(f.w, 7, 3, 0, false, 0, 0, 0, 0, 0).allow);
	Cap none;
	none.Start({0}, false, 0);
	KT1_CHECK(!none.AtCap(f.w, 0) && none.AllowSpawn(f.w, 5, 0) && std::isinf(none.CapOf(f.w, 0)));
}

KT1_CASE("UCAP-CORE-COMMON", "common control: one cap at the allyteam's first team, the count summed over it") {
	Fake f;
	Cap c;
	c.commonMode = true;
	c.Start({0, 1}, true, 3);
	c.Created(1, 5, 0); c.Created(2, 5, 1);
	KT1_CHECK(c.Count(f.w, 1) == 2 && c.CapOf(f.w, 1) == 3.0f);
	c.MergePlayerCaps(f.w, {0, 0, 1}, 3);
	KT1_CHECK(c.CapOf(f.w, 1) == 9.0f && c.CapOf(f.w, 0) == 9.0f);
	c.SetCap(f.w, 1, 10);
	KT1_CHECK(c.cap.at(0) == 10.0f);
	c.Given(2, 5, 0);
	KT1_CHECK(c.count.at(1) == 0 && c.count.at(0) == 2 * MILLI);
}

KT1_CASE("UCAP-CORE-COST", "15-092: units count by cap cost; ten walls at 0.1 make one unit; a wall fits where a full unit does not") {
	Fake f;
	Cap c;
	c.Start({0}, true, 2);
	c.SetCost(4, 0.1f);   // PARITY:CapCost walls
	c.SetCost(6, 0);      // a zero-cost kind is never counted
	c.Created(1, 5, 0);
	for (int32_t u = 10; u < 19; ++u) c.Created(u, 4, 0);
	KT1_CHECK(c.CountMilli(f.w, 0) == 1900 && !c.IsCounted(6));
	f.live[0] = 0;
	f.w.recount = [&](int32_t) { return c.count[0]; };
	KT1_CHECK(c.AllowCreation(f.w, 4, -1, 0, false, 0, 0, 0, 0, 0).allow);    // 1.9 + 0.1 = 2: not past the cap
	KT1_CHECK(!c.AllowCreation(f.w, 5, -1, 0, false, 0, 0, 0, 0, 0).allow);   // 1.9 + 1 > 2
	c.Created(19, 4, 0);
	KT1_CHECK(c.Count(f.w, 0) == 2.0f && c.AtCap(f.w, 0));
	c.Destroyed(19); c.Destroyed(1);
	KT1_CHECK(c.CountMilli(f.w, 0) == 900 && c.counted.size() == 9 && c.unitMilli.size() == 9);
	KT1_CHECK(c.AllowCreation(f.w, 6, -1, 0, false, 0, 0, 0, 0, 0).allow);
}

KT1_CASE("UCAP-CORE-TRANSFER", "transfers and captures over the cap are refused; the game's own handovers pass") {
	Fake f;
	f.live[1] = 1;
	Cap c;
	c.Start({0, 1}, true, 1);
	c.Created(1, 5, 1);
	KT1_CHECK(!c.AllowTransfer(f.w, 5, 1) && c.AllowCapture(f.w, 1, 5) && c.AllowCapture(f.w, 1, -1));   // KT1-NEXT-1317: the order is accepted at the cap
	KT1_CHECK(!c.AllowSpawn(f.w, 5, 1));
	c.bypass = true;
	KT1_CHECK(c.AllowTransfer(f.w, 5, 1) && c.AllowSpawn(f.w, 5, 1));
	c.bypass = false; c.strict = false;
	KT1_CHECK(c.AllowSpawn(f.w, 5, 1));
}

KT1_CASE("UCAP-REPLACEMENT", "PARITY:EC13 (faf-re CUnitUpgradeTask.cpp:310-313) an upgrade skips the cap, dearer or in an army above it, and is counted") {
	Fake f;
	Cap c;
	c.Start({0, 1}, true, 1);
	c.SetCost(6, 1.5f);
	c.Created(1, 5, 0); c.Created(2, 5, 0); c.Created(3, 5, 0);   // three under a cap of one
	f.w.recount = [&](int32_t t) { return c.count[t]; };
	c.Destroyed(1);
	KT1_CHECK(!c.AllowSpawn(f.w, 5, 0) && !c.AllowSpawn(f.w, 6, 0));
	c.bypass = true;   // EcoFrame::Replace, round the one spawn
	KT1_CHECK(c.AllowSpawn(f.w, 5, 0) && c.AllowSpawn(f.w, 6, 0));
	c.Created(4, 6, 0);
	c.bypass = false;
	KT1_CHECK_EQ(c.Count(f.w, 0), 3.5f);
	KT1_CHECK(!c.AllowSpawn(f.w, 5, 0));
}

KT1_CASE("UCAP-CORE-GIFT-COST", "15-105: gift and cargo consume their exact total once, including in the last available slot") {
	Fake f;
	Cap c;
	c.Start({0, 1}, true, 2);
	c.SetCost(4, 0.1f);
	c.exempt.insert(6);
	c.Created(1, 5, 1);
	f.w.recount = [&](int32_t t) { return c.count[t]; };
	KT1_CHECK(c.FitsTransfer(f.w, 0, 1, {5}));
	KT1_CHECK(c.FitsTransfer(f.w, 0, 1, {5, 6}));
	KT1_CHECK(!c.FitsTransfer(f.w, 0, 1, {5, 4}));
	for (int32_t u = 10; u < 19; ++u) c.Created(u, 4, 1);
	c.bypass = true;   // defeat checks capacity before the transfer callback
	KT1_CHECK(c.FitsTransfer(f.w, 0, 1, {4}));
	KT1_CHECK(!c.FitsTransfer(f.w, 0, 1, {5}));
	c.Created(19, 4, 1);
	KT1_CHECK(c.FitsTransfer(f.w, 0, 1, {6}));
	KT1_CHECK(!c.FitsTransfer(f.w, 0, 1, {4}));
}

KT1_CASE("UCAP-CORE-GIFT-COMMON", "an internal transfer at a shared cap does not add the unit twice") {
	Fake f;
	Cap c;
	c.commonMode = true;
	c.Start({0, 1}, true, 1);
	c.Created(10, 5, 0);
	f.live[0] = 1;
	KT1_CHECK(c.FitsTransfer(f.w, 0, 1, {5}));
	KT1_CHECK(c.AllowTransfer(f.w, 5, 1, 0));
	c.Given(10, 5, 1);
	KT1_CHECK(c.Count(f.w, 1) == 1.0f);
}

KT1_CASE("UCAP-CORE-SHARE", "L.CapShare: none, allies only, all; the cap split without losing fractional capacity") {
	const std::vector<Remaining> r = {{1, true}, {2, false}, {3, true}};
	KT1_CHECK(CapShare("none", 100, r).empty());
	auto a = CapShare("allies", 101, r);
	KT1_CHECK(a.size() == 2 && a.at(1) == 50.5f && a.at(3) == 50.5f);
	a = CapShare("all", 100, r);
	KT1_CHECK(a.size() == 3 && a.at(2) == 100.0f / 3.0f);
	KT1_CHECK(CapShare("allies", 100, {{2, false}}).empty());
}

KT1_CASE("UCAP-CORE-SCORE", "mch_score Tally: losses always, destroyed only by an enemy, command units count kills") {
	auto t = Tally(100, 50, true, 0, true, 1, true, 0.5f);
	KT1_CHECK(t.size() == 5 && t[0].value == 50.0f && t[2].team == 1 && t[4].value == 1.0f);
	KT1_CHECK(Tally(100, 0, false, 0, true, 1, false, 1).size() == 1);   // an ally: losses only; zero energy not written
	KT1_CHECK(Tally(100, 50, false, 0, true, 0, true, 1).size() == 2);   // own team
}


KT1_CASE("UCAP-CORE-SAVE-WAIT", "H06 preserves changed caps and a blocked positioned order, which restores once after load") {
	namespace R = KT1::Core::Registry;
	Fake f;
	Cap before;
	before.gaia = 2;
	before.Start({0, 1, 2}, true, 7);
	before.SetCap(f.w, 0, 2);
	before.strict = false;
	before.bypass = true;
	before.exempt.insert(8);
	before.SetCost(9, 0.1f);
	before.Created(10, 5, 0);
	before.Created(11, 6, 0);
	f.live[0] = 2;
	const auto denied = before.AllowCreation(f.w, 7, 10, 0, true, 640, 29, 512, 3, 95);
	KT1_CHECK(!denied.allow && denied.flagWait);
	R::Writer out;
	Save(before, true, out);

	bool ready = false;
	Cap after;
	R::Reader in(out.Bytes());
	KT1_CHECK(Load(after, ready, in, 3, 256, 10));
	KT1_CHECK(ready && after.bypass && !after.strict && after.exempt.count(8) == 1 && after.CostMilli(9) == 100);
	KT1_CHECK(after.Count(f.w, 0) == 2 && after.CapOf(f.w, 0) == 2 && after.AtCap(f.w, 0));
	R::Writer repeat;
	Save(after, ready, repeat);
	KT1_CHECK(out.Bytes() == repeat.Bytes());
	after.Destroyed(11);
	f.live[0] = 1;
	Wait resumed;
	const auto restored = after.Restores(f.w, 100, 10, [](int32_t) { return true; }, [](int32_t) { return 0; },
		[&](int32_t id, const Wait& w) { if (id == 10) resumed = w; });
	KT1_CHECK(restored.size() == 1 && resumed.def == 7 && resumed.hasPos && resumed.x == 640 && resumed.y == 29 &&
		resumed.z == 512 && resumed.facing == 3 && resumed.n == 1 && resumed.since == 95);
	KT1_CHECK(after.lastRestoreUnit == 10 && after.lastRestoreFrame == 100 && after.waiting.at(10).front().restored);
	const auto second = after.Restores(f.w, 101, 10, [](int32_t) { return true; }, [](int32_t) { return 0; },
		[](int32_t, const Wait&) {});
	KT1_CHECK(second.empty());
}

KT1_CASE("UCAP-CORE-SAVE-BAD", "UnitCap rejects truncated or trailing save bytes without applying partial state") {
	namespace R = KT1::Core::Registry;
	Cap before;
	before.gaia = 1;
	before.Start({0, 1}, true, 12);
	R::Writer out;
	Save(before, true, out);

	Cap dest;
	dest.cap.emplace(0, 24);
	bool ready = false;
	const std::string cut = out.Bytes().substr(0, out.Bytes().size() - 1);
	R::Reader shortChunk(cut);
	KT1_CHECK(!Load(dest, ready, shortChunk, 2, 256, 10));
	KT1_CHECK(!ready && dest.cap.at(0) == 24);
	const std::string extended = out.Bytes() + 'x';
	R::Reader trailing(extended);
	KT1_CHECK(!Load(dest, ready, trailing, 2, 256, 10));
	KT1_CHECK(!ready && dest.cap.at(0) == 24);
}

KT1_CASE("UCAP-CORE-RESTORE-DESTROYED", "a producer destroyed by the restore order is not inserted back into waiting") {
	Fake f;
	Cap cap;
	cap.waiting[10].push_back(Wait{});
	const auto restored = cap.Restores(f.w, 100, 10, [](int32_t) { return true; }, [](int32_t) { return 0; },
		[&](int32_t p, const Wait&) { cap.Destroyed(p); });
	KT1_CHECK(restored.size() == 1 && cap.waiting.empty());
}

KT1_CASE("UCAP-CORE-SAVE-NO-GAIA", "a match without Gaia saves the sentinel and still counts team zero after load") {
	namespace R = KT1::Core::Registry;
	Fake f;
	f.live[0] = 1;
	Cap cap;
	cap.Start({0, 1}, true, 1);
	cap.Created(11, 5, 0);
	R::Writer out;
	Save(cap, true, out);
	Cap restored;
	bool ready = false;
	R::Reader in(out.Bytes());
	KT1_CHECK(Load(restored, ready, in, 2, 256, 10));
	KT1_CHECK(ready && restored.gaia == NO_GAIA && restored.Count(f.w, 0) == 1);
	KT1_CHECK(restored.AtCap(f.w, 0) && !restored.AllowSpawn(f.w, 5, 0));
	KT1_CHECK(restored.AllowSpawn(f.w, 5, 1));

	cap.gaia = 2;
	R::Writer invalid;
	Save(cap, true, invalid);
	R::Reader invalidGaia(invalid.Bytes());
	KT1_CHECK(!Load(restored, ready, invalidGaia, 2, 256, 10));
	KT1_CHECK(restored.gaia == NO_GAIA);
}

KT1_CASE("UCAP-CORE-KEEP", "MCH-003 R3, BLD-004 v6 J: a mobile builder's refused order is kept, with no waiting row") {
	Fake f;
	Cap c;
	c.gaia = 9;
	c.Start({0, 9}, true, 1);
	c.Created(1, 5, 0);
	f.live[0] = 1;
	const auto kept = c.AllowCreation(f.w, 5, 100, 0, true, 64, 0, 64, 0, 10, true);
	KT1_CHECK(!kept.allow && kept.keep && !kept.flagWait && c.Pending(100) == 0);
	c.Destroyed(1);
	f.live[0] = 0;
	KT1_CHECK(c.AllowCreation(f.w, 5, 100, 0, true, 64, 0, 64, 0, 11, true).allow);
}
KT1_CASE("UCAP-CORE-TWO-ORDERS", "MCH-003 R3: two different refused orders of one producer come back once each, the first first, also over a save") {
	namespace R = KT1::Core::Registry;
	Fake f;
	f.live[0] = 1;
	Cap cap;
	cap.gaia = 2;
	cap.Start({0}, true, 1);
	cap.Created(11, 5, 0);
	const auto first = cap.AllowCreation(f.w, 5, 11, 0, true, 128, 0, 128, 0, 1);
	const auto second = cap.AllowCreation(f.w, 6, 11, 0, true, 256, 0, 256, 1, 2);
	KT1_CHECK(!first.allow && !second.allow && first.flagWait && !second.flagWait && cap.Pending(11) == 2);
	R::Writer out;
	Save(cap, true, out);
	Cap after;
	bool ready = false;
	R::Reader in(out.Bytes());
	KT1_CHECK(Load(after, ready, in, 3, 256, 10));
	after.SetCap(f.w, 0, 3);
	std::vector<int32_t> given;
	const auto step = [&](int32_t frame) {
		after.Restores(f.w, frame, 10, [](int32_t) { return true; }, [](int32_t) { return 0; },
			[&](int32_t, const Wait& wait) { given.push_back(wait.def); });
	};
	step(3);
	step(4);   // the first has not started: the second waits
	KT1_CHECK(given == std::vector<int32_t>({5}));
	const auto started = after.AllowCreation(f.w, 5, 11, 0, true, 128, 0, 128, 0, 5);
	KT1_CHECK(started.allow && !started.clearWait);
	step(6);
	KT1_CHECK(given == std::vector<int32_t>({5, 6}));
	const auto last = after.AllowCreation(f.w, 6, 11, 0, true, 256, 0, 256, 1, 7);
	KT1_CHECK(last.allow && last.clearWait && after.waiting.empty());
	step(8);
	KT1_CHECK(given.size() == 2);
}

KT1_CASE("UCAP-CORE-TWO-ORDERS-SETTLE", "a restored order that never starts (cancelled) does not hold the next for good; one refused again comes back first") {
	Fake f;
	f.live[0] = 1;
	Cap cap;
	cap.Start({0}, true, 1);
	cap.Created(11, 5, 0);
	cap.AllowCreation(f.w, 5, 11, 0, false, 0, 0, 0, 0, 1);
	cap.AllowCreation(f.w, 6, 11, 0, false, 0, 0, 0, 0, 2);
	cap.SetCap(f.w, 0, 3);
	std::vector<int32_t> given;
	const auto step = [&](int32_t frame) {
		cap.Restores(f.w, frame, 10, [](int32_t) { return true; }, [](int32_t) { return 0; },
			[&](int32_t, const Wait& wait) { given.push_back(wait.def); });
	};
	step(3);
	cap.SetCap(f.w, 0, 1);
	KT1_CHECK(!cap.AllowCreation(f.w, 5, 11, 0, false, 0, 0, 0, 0, 4).allow);
	cap.SetCap(f.w, 0, 3);
	step(5);
	step(14);
	KT1_CHECK(given == std::vector<int32_t>({5, 5}));
	step(15);
	KT1_CHECK(given == std::vector<int32_t>({5, 5, 6}));
}

KT1_CASE("UCAP-CORE-RETRY", "MCH-003-B: a held factory's order comes back only on its retry frames") {
	Fake f;
	f.live[0] = 1;
	Cap cap;
	cap.Start({0}, true, 1);
	cap.Created(11, 5, 0);
	cap.AllowCreation(f.w, 5, 100, 0, false, 0, 0, 0, 0, 7);
	cap.SetCap(f.w, 0, 3);
	std::vector<int32_t> at;
	for (int32_t frame = 20; frame <= 67 && at.empty(); ++frame) {   // the cap frees between two retries
		cap.Restores(f.w, frame, 30, [](int32_t) { return true; }, [](int32_t) { return 0; },
			[&](int32_t, const Wait&) { at.push_back(frame); }, 30);
	}
	KT1_CHECK(at == std::vector<int32_t>({37}));
}

KT1_CASE("UCAP-MODE-ARCHIVE-DEFAULT", "UnitCap package default is opt-out, with system then MATCH family precedence") {
	using namespace KT1::Core::Registry;
	const std::string marker = DefaultOnArchiveMarker("unitcap");
	KT1_CHECK(marker == "gamedata/kt1/defaults/unitcap-v1.txt");
	KT1_CHECK(DefaultOnArchiveMarker("match") == "gamedata/kt1/defaults/match-v1.txt");
	for (const bool archiveHasMarker : {false, true}) {
		const SystemSwitch unitCap{"UnitCap", "match", true, true, !marker.empty() && archiveHasMarker};
		KT1_CHECK(Resolve(unitCap, "", "").mode == (archiveHasMarker ? SwitchMode::On : SwitchMode::Off));
		KT1_CHECK(Resolve(unitCap, "", "0").mode == SwitchMode::Off);
		KT1_CHECK(Resolve(unitCap, "", "check").mode == SwitchMode::Check);
		KT1_CHECK(Resolve(unitCap, "", "1").mode == SwitchMode::On);
		KT1_CHECK(Resolve(unitCap, "0", "1").mode == SwitchMode::Off);
		KT1_CHECK(Resolve(unitCap, "check", "0").mode == SwitchMode::Check);
		KT1_CHECK(Resolve(unitCap, "1", "0").mode == SwitchMode::On);
	}
}

KT1_CASE("UCAP-REQUIRED-ARCHIVES", "UnitCap retirement has its own package identity and save seal; previous packages retain their semantics") {
	namespace Registry = KT1::Core::Registry;
	constexpr std::string_view stable = "Kardashev Type One 0.2.0";
	constexpr std::string_view m1 = Registry::MATCH_OPTIONS_RETIRED_GAME;
	constexpr std::string_view m3 = Registry::UNIT_CAP_RETIRED_GAME;
	KT1_CHECK(!Registry::RequiresMatchOptions(stable) && !Registry::RequiresUnitCap(stable));
	KT1_CHECK(Registry::RequiresMatchOptions(m1) && !Registry::RequiresUnitCap(m1));
	KT1_CHECK(Registry::RequiresMatchOptions(m3) && Registry::RequiresUnitCap(m3));
	KT1_CHECK(Registry::RequiredPackageSaveSeal(stable) == nullptr);
	KT1_CHECK(std::string_view(Registry::RequiredPackageSaveSeal(m1)) == Registry::MATCH_OPTIONS_SAVE_SEAL);
	KT1_CHECK(std::string_view(Registry::RequiredPackageSaveSeal(m3)) == Registry::UNIT_CAP_SAVE_SEAL);
	KT1_CHECK(!Registry::HasRequiredPackageSaveSeal("engine HEAD"));
	KT1_CHECK(Registry::HasRequiredPackageSaveSeal("engine HEAD kt1-m1-v1:checksum"));
	KT1_CHECK(Registry::HasRequiredPackageSaveSeal("engine HEAD kt1-m1-m3-v1:checksum"));
}

KT1_CASE("UCAP-CORE-USE", "DS-000216: the use of a cap is by cap cost against the army's own cap; none without a cap or for gaia") {
	Fake f;
	Cap c;
	c.gaia = 9;
	c.SetCost(6, 0.1f);
	c.Start({0, 1, 9}, true, 20);
	c.Created(10, 5, 0);
	for (int32_t wall = 20; wall < 30; ++wall) c.Created(wall, 6, 0);
	c.Created(40, 5, 1);
	N used = 0, limit = 0;
	KT1_CHECK(c.Use(f.w, 0, used, limit));
	KT1_CHECK_EQ(used, N(2));   // one unit and ten walls
	KT1_CHECK_EQ(limit, N(20));
	c.SetCap(f.w, 0, 30);        // a defeated army's share
	KT1_CHECK(c.Use(f.w, 0, used, limit) && limit == N(30));
	c.commonMode = true;
	KT1_CHECK(c.Use(f.w, 1, used, limit) && used == N(3) && limit == N(30));
	KT1_CHECK(!c.Use(f.w, 9, used, limit));
	Cap none;
	none.Start({0}, false, 0);
	KT1_CHECK(!none.Use(f.w, 0, used, limit));
}
