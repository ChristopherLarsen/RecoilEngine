/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/SpeedChoices.h, engine-free: which equal-result path the simulation takes comes from the match options only.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/SpeedChoices.h"

#include <string>
#include <unordered_map>

using namespace KT1::Core::Move;
using Options = std::unordered_map<std::string, std::string>;

KT1_CASE("MOVE-SPEED-DEFAULTS", "a match without options takes the built-in paths") {
	const SpeedChoices c = ReadSpeedChoices(Options{});
	KT1_CHECK(c.stepLight == 1015 && c.hashOnce == 27 && c.listenAhead == 1903 && c.amoveAhead == 1 && c.pathProbe == 79 && c.crowdFast == 1787 && c.patrol == 3 && c.pathFast == 0 && c.field && c.earlyStop);
	KT1_CHECK(c.orderAsk == 1 && c.orderSpread == 20400 && c.ruleDirect == 7 && c.findPlace == 0 && c.rulesLight == 0);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1findplace", "3"}}).findPlace == 3);
	KT1_CHECK(c.amovePick == 0 && ReadSpeedChoices(Options{{"kt1amovepick", "1"}}).amovePick == 1);
}

KT1_CASE("MOVE-SPEED-OPTIONS", "each choice reads its own match option") {
	const SpeedChoices c = ReadSpeedChoices(Options{{"kt1pathprobe", "128"}, {"kt1crowdfast", "15"}, {"kt1patrolprobe", "1"},
		{"supcompathfast", "2"}, {"kt1fieldprobe", "0"}, {"pathearlystop", "0"}, {"kt1amoveahead", "2"}, {"kt1listenahead", "4095"}, {"kt1steplight", "1013"}, {"kt1orderask", "2"}, {"kt1orderspread", "400"}, {"kt1ruledirect", "7"}});
	KT1_CHECK(c.orderAsk == 2 && c.orderSpread == 400 && c.ruleDirect == 7);
	KT1_CHECK((ReadSpeedChoices(Options{}).ruleDirect & RULE_HITS) == 0 && ReadSpeedChoices(Options{{"kt1ruledirect", "15"}}).ruleDirect == 15);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1orderspread", "10400"}}).orderSpread == 10400);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1ruleslight", "7"}}).rulesLight == 7 && ReadSpeedChoices(Options{{"kt1ruleslight", "99"}}).rulesLight == 15);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1orderspread", "20400"}}).orderSpread == 20400);
	KT1_CHECK(c.stepLight == 1013 && c.listenAhead == 4095 && c.amoveAhead == 2 && c.pathProbe == 128 && c.crowdFast == 15 && c.patrol == 1 && c.pathFast == 2 && !c.field && !c.earlyStop);
}

KT1_CASE("MOVE-SPEED-SWITCHES", "each saving that is on by default can be turned off by its match option") {
	const SpeedChoices c = ReadSpeedChoices(Options{{"kt1crowdfast", "251"}, {"kt1hashonce", "0"}, {"kt1steplight", "0"}, {"kt1orderask", "0"}, {"kt1orderspread", "0"}, {"kt1ruledirect", "0"}, {"kt1findplace", "0"}});
	KT1_CHECK(c.findPlace == 0 && c.crowdFast == 251 && c.hashOnce == 0 && c.stepLight == 0 && c.orderAsk == 0 && c.orderSpread == 0 && c.ruleDirect == 0);
}

KT1_CASE("MOVE-SPEED-NEXT-MATCH", "a later match does not keep an earlier match's choices") {
	matchSpeed = ReadSpeedChoices(Options{{"kt1crowdfast", "0"}, {"pathearlystop", "0"}});
	KT1_CHECK(matchSpeed.crowdFast == 0 && !matchSpeed.earlyStop);
	matchSpeed = ReadSpeedChoices(Options{});
	KT1_CHECK(matchSpeed.crowdFast == 1787 && matchSpeed.earlyStop);
}

KT1_CASE("MOVE-SPEED-BAD-VALUE", "text that is no whole number is the default; a number out of range is held to it") {
	const SpeedChoices c = ReadSpeedChoices(Options{{"kt1crowdfast", "on"}, {"kt1patrolprobe", ""}, {"kt1pathprobe", "12x"},
		{"supcompathfast", "9"}});
	KT1_CHECK(c.crowdFast == 1787 && c.patrol == 3 && c.pathProbe == 79 && c.pathFast == 2);
	// bits 4 and 8 are the drawing trials of one machine: never a match option
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1patrolprobe", "15"}}).patrol == 3);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1crowdfast", "-1"}}).crowdFast == 0);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1crowdfast", "9999"}}).crowdFast == 8191);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1crowdfast", "999"}}).crowdFast == 999);
}

KT1_CASE("MOVE-SPEED-HASH-ONCE", "the ground step on threads is on, and is a choice of the match") {
	KT1_CHECK(ReadSpeedChoices(Options{}).hashOnce == 27);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1hashonce", "0"}}).hashOnce == 0);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1hashonce", "99"}}).hashOnce == 31);
}

KT1_CASE("MOVE-SPEED-STEP-READS", "the check of what the steps read is off unless a match asks for it") {
	KT1_CHECK(ReadSpeedChoices(Options{}).stepReads == 0);
	KT1_CHECK(ReadSpeedChoices(Options{{"kt1stepreads", "256"}}).stepReads == 256);
}
