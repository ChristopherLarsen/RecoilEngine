/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry landed-state cases (MOV-015 v5): the landing-cycle edges of AirUnit.lua's OnMotionVertEventChange, in Core.

#include <cmath>
#include <string>

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Carry;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

State WithSphere(float sphere) {
	State s;
	s.defs.resize(2);
	s.defs[1].airSphere = sphere;
	return s;
}
}

KT1_CASE("CARRY-AIRBORNE-SPAWN", "03-012 initialise the flying sphere once if takeoff preceded the first poll") {
	State s = WithSphere(2.04f);
	const auto first = s.AirStep(7, 1, AirPhase::Flying);
	KT1_CHECK(first.action == AirAction::TakeOff && first.sphere && *first.sphere == 2.04f);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::Flying).action == AirAction::None);
	KT1_CHECK(s.AirStep(8, 1, AirPhase::Landed).action == AirAction::None);
	KT1_CHECK(s.AirStep(9, 0, AirPhase::Flying).action == AirAction::None);
}

KT1_CASE("CARRY-LANDED-DESCENT", "entering the descent stops the loop once; an aborted descent restores nothing (MOV-015 v5)") {
	State s = WithSphere(2.04f);
	s.AirStep(7, 1, AirPhase::Flying);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::Landing).action == AirAction::StopLoop);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::Landing).action == AirAction::None);   // still descending: not again
	const AirEdge aborted = s.AirStep(7, 1, AirPhase::Flying);
	KT1_CHECK(aborted.action == AirAction::None && !aborted.sphere && aborted.visionShare == 1.0f);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::Landing).action == AirAction::StopLoop);   // a new descent stops it again
}

KT1_CASE("CARRY-LANDED-TOUCHDOWN", "touchdown takes the landed share and the ground volume once; landed frames repeat nothing (MOV-015 v5)") {
	State s = WithSphere(2.04f);
	s.AirStep(7, 1, AirPhase::Flying);
	s.AirStep(7, 1, AirPhase::Landing);
	const AirEdge down = s.AirStep(7, 1, AirPhase::Landed);
	KT1_CHECK(down.action == AirAction::Land);   // the adapter swaps in the def's ground volume here
	KT1_CHECK(std::abs(down.visionShare - 0.52f) < 1e-6f);
	KT1_CHECK(!down.sphere);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::Landed).action == AirAction::None);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::Landed).action == AirAction::None);
}

KT1_CASE("CARRY-LANDED-TAKEOFF", "leaving the ground restores whole vision and the def's flying sphere; no sphere leaves the volume (MOV-015 v5)") {
	State s = WithSphere(2.04f);
	s.AirStep(7, 1, AirPhase::Flying);
	s.AirStep(7, 1, AirPhase::Landing);
	s.AirStep(7, 1, AirPhase::Landed);
	const AirEdge up = s.AirStep(7, 1, AirPhase::TakeOff);
	KT1_CHECK(up.action == AirAction::TakeOff);
	KT1_CHECK(up.sphere && std::abs(*up.sphere - 2.04f) < 1e-6f);
	KT1_CHECK(up.visionShare == 1.0f);
	KT1_CHECK(s.AirStep(7, 1, AirPhase::TakeOff).action == AirAction::None);

	State plain;   // no flying sphere on the def
	plain.defs.resize(2);
	plain.AirStep(9, 1, AirPhase::Landed);
	const AirEdge bare = plain.AirStep(9, 1, AirPhase::TakeOff);
	KT1_CHECK(bare.action == AirAction::TakeOff && !bare.sphere && bare.visionShare == 1.0f);

	// the phase survives a save: a landed aircraft loaded landed does not land again
	State saved = WithSphere(2.04f);
	saved.AirStep(11, 1, AirPhase::Landing);
	saved.AirStep(11, 1, AirPhase::Landed);
	Writer w;
	Save(saved, w);
	Reader r(w.Bytes());
	State loaded;
	KT1_CHECK(Load(loaded, 100, r) && r.AtEnd());
	KT1_CHECK(loaded.airPhase.at(11) == AirPhase::Landed && loaded.defs[1].airSphere && *loaded.defs[1].airSphere == 2.04f);
	KT1_CHECK(loaded.AirStep(11, 1, AirPhase::Landed).action == AirAction::None);
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State broken;
	KT1_CHECK(!Load(broken, 100, cut));
}
