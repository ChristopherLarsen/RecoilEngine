/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/ReplayClock.h"
#include "Game/KT1/Core/Front/ReplayLost.h"
#include "Game/KT1/Core/Front/ReplayStamp.h"

using namespace KT1::Core::Front;

KT1_CASE("REPLAY-STAMP-RW", "a replay's stamp is taken from its header and written and read back as one line") {
	DemoInfo info;
	info.engine = "2026.09.01-2010-g8cb6d67 supcom";
	info.game = "Kardashev 0.4.1";
	const auto s = ReplayStamp::Of(info);
	KT1_CHECK((s && s->engine == info.engine && s->game == info.game));
	KT1_CHECK((s->Write() == "kt1-replay-stamp/1|2026.09.01-2010-g8cb6d67 supcom|Kardashev 0.4.1"));
	KT1_CHECK((ReplayStamp::Read(s->Write()) == s && ReplayStamp::Read(s->Write() + "\r\n") == s));
	KT1_CHECK((s->Commit() == "8cb6d67"));
	KT1_CHECK((ReplayStamp{"2026.09.01-5-gABCDEF0", ""}.Commit() == "abcdef0" && ReplayStamp{"2026.07.04", ""}.Commit().empty()));
	const ReplayStamp noGame{"x-1-g1234567", ""};
	KT1_CHECK((ReplayStamp::Read(noGame.Write()) == noGame));
	DemoInfo unknown;
	KT1_CHECK((!ReplayStamp::Of(unknown)));                       // no version in the header: no stamp
	KT1_CHECK((!ReplayStamp::Read("") && !ReplayStamp::Read("kt1-replay-stamp/2|a|b") && !ReplayStamp::Read("kt1-replay-stamp/1|a")));
	KT1_CHECK((!ReplayStamp::Read("kt1-replay-stamp/1||b") && !ReplayStamp::Read("kt1-replay-stamp/1|a|b|c")));
}

KT1_CASE("REPLAY-STAMP-RESOLVE", "the installed engine folder of a recorded version is found, and the plan uses it") {
	const ReplayStamp s{"2026.09.01-2010-g8cb6d67 supcom", "K 1"};
	const std::vector<EngineFolder> installed = {{"recoil-2026.07.04", ""}, {"recoil-fork-ea0b652e12", ""}, {"recoil-fork-8cb6d67a01", ""}};
	KT1_CHECK((ResolveEngine(s, installed) == std::optional<std::string>("recoil-fork-8cb6d67a01")));
	// a version file decides over the name, both ways
	KT1_CHECK((ResolveEngine(s, {{"recoil-fork-8cb6d67a01", "2026.09.01-2010-g8cb6d67 other"}}) == std::nullopt));
	KT1_CHECK((ResolveEngine(s, {{"my-engine", "2026.09.01-2010-g8cb6d67 supcom\n"}, {"recoil-fork-8cb6d67a01", ""}}) == std::optional<std::string>("my-engine")));
	// nothing installed, an ambiguous pair, a stamp without a commit, a folder name too short
	KT1_CHECK((ResolveEngine(s, {{"recoil-fork-ea0b652e12", ""}}) == std::nullopt));
	KT1_CHECK((ResolveEngine(s, {{"recoil-fork-8cb6d67a01", ""}, {"recoil-fork-8cb6d67b02", ""}}) == std::nullopt));
	KT1_CHECK((ResolveEngine({"2026.07.04", ""}, installed) == std::nullopt));
	KT1_CHECK((ResolveEngine(s, {{"recoil-fork-8cb6", ""}}) == std::nullopt));
	KT1_CHECK((ResolveEngine(s, {{"recoil-fork-8CB6D67A01", ""}}) == std::optional<std::string>("recoil-fork-8CB6D67A01")));

	using K = ReplayPlan::Kind;
	const std::string mine = "2026.09.01-2100-gea0b652 supcom";
	const auto other = Decide(s.engine, "K 1", mine, "K 1", false);
	KT1_CHECK((PlanReplay(other, ResolveEngine(s, installed), true).kind == K::Relaunch && PlanReplay(other, ResolveEngine(s, installed), true).folder == "recoil-fork-8cb6d67a01"));
	KT1_CHECK((PlanReplay(other, std::nullopt, true).kind == K::Refuse && PlanReplay(other, std::nullopt, true).failed == "engine"));
	const auto missingGame = PlanReplay(other, ResolveEngine(s, installed), false);
	KT1_CHECK((missingGame.kind == K::Refuse && missingGame.failed == "game"));
	KT1_CHECK((PlanReplay(Decide(mine, "K 1", mine, "K 1", false), std::nullopt, true).kind == K::Here));
	const auto oldGame = Decide(mine, "K 0", mine, "K 1", false);   // same engine, an older game that is installed
	KT1_CHECK((PlanReplay(oldGame, std::nullopt, true).kind == K::Here && PlanReplay(oldGame, std::nullopt, false).failed == "game"));
	// a recording of another rate: its own engine plays it when installed, this one never does
	for (const auto& [recorded, engine]: {std::pair{s.engine, mine + " gs10"}, std::pair{s.engine + " gs10", mine}}) {
		const auto otherRate = Decide(recorded, "K 1", engine, "K 1", true);
		const auto folder = ResolveEngine({recorded, "K 1"}, installed);
		KT1_CHECK((PlanReplay(otherRate, std::nullopt, true).kind == K::Refuse && PlanReplay(otherRate, std::nullopt, true).failed == "rate"));
		KT1_CHECK((PlanReplay(otherRate, folder, true).kind == K::Relaunch && PlanReplay(otherRate, folder, true).folder == "recoil-fork-8cb6d67a01"));
		KT1_CHECK((PlanReplay(otherRate, folder, false).failed == "game"));
	}

	const auto args = RelaunchArgs("E/spring.exe", "D", "D/springsettings.cfg", "D/replay-relaunch.txt");
	KT1_CHECK((args.size() == 7 && args[1] == "--isolation" && args[3] == "D" && args[5] == "D/springsettings.cfg" && args[6] == "D/replay-relaunch.txt"));
	KT1_CHECK((RelaunchArgs("E", "D", "", "S").size() == 5));
}

KT1_CASE("REPLAY-CLOCK", "a replay waits neither for the recorded loading nor for the time played before a save") {
	KT1_CHECK((ReplayClock(0.1f, 36.1f, -1, -1) == 36.1f));        // from the beginning, before the first step
	KT1_CHECK((ReplayClock(36.1f, 36.2f, 0, -1) == 36.1f));        // from then on at the recorded pace
	KT1_CHECK((ReplayClock(0.1f, 2100.0f, 63000, 63000) == 2100.0f && ReplayClock(2100.0f, 2100.1f, 63001, 63000) == 2100.0f));
	KT1_CHECK((ReplayClock(40.0f, 36.1f, -1, -1) == 40.0f));       // never back
}

KT1_CASE("REPLAY-LOST", "a replay without a file, or without room for it on the disk, is lost; a nearly full disk says nothing") {
	constexpr uint64_t MB = 1 << 20;
	KT1_CHECK(ReplayLost(false, 0, 1000 * MB) && ReplayLost(true, 8 * MB, 0) && ReplayLost(true, 8 * MB, MB - 1));
	KT1_CHECK(!ReplayLost(true, 8 * MB, MB) && !ReplayLost(true, 8 * MB, UINT64_MAX) && !ReplayLost(true, 0, 0));
}
