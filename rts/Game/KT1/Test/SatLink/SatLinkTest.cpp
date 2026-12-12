/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 satellite-base link cases (12-065).
#include "Game/KT1/Core/SatLink/SatLink.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::SatLink;
}

KT1_CASE("SATLINK-LAUNCH", "a ready base queues one satellite, launches the one it builds, refuses a second") {
	SatLink l;
	KT1_CHECK(l.BaseReady().act == Act::QueueSatellite);
	KT1_CHECK(l.BaseReady().act == Act::None);            // already queued
	KT1_CHECK(!l.MayStartBuild());
	const Result r = l.SatelliteBuilt(7);
	KT1_CHECK(r.act == Act::Launch && r.unit == 7 && l.Satellite() == 7 && l.Launching());
	KT1_CHECK(l.SatelliteBuilt(8).act == Act::RemoveExtra);
	l.Launched();
	KT1_CHECK(!l.MayStartBuild());
	KT1_CHECK(l.SatelliteBuilt(9).act == Act::RemoveExtra);
	KT1_CHECK_EQ(l.Satellite(), 7);
}

KT1_CASE("SATLINK-REBUILD", "a dead satellite makes the base queue a replacement once; another unit's death is ignored") {
	SatLink l; l.BaseReady(); l.SatelliteBuilt(7); l.Launched();
	KT1_CHECK(l.SatelliteDied(3).act == Act::None);
	const Result r = l.SatelliteDied(7);
	KT1_CHECK(r.act == Act::QueueSatellite && l.Satellite() == NO_SAT);
	KT1_CHECK(l.SatelliteDied(7).act == Act::None);
	KT1_CHECK(l.SatelliteBuilt(8).act == Act::Launch);
}

KT1_CASE("SATLINK-DEATH", "a dead base kills its satellite and builds nothing more") {
	SatLink l; l.BaseReady(); l.SatelliteBuilt(7); l.Launched();
	const Result r = l.BaseDied();
	KT1_CHECK(r.act == Act::KillSatellite && r.unit == 7);
	KT1_CHECK(l.SatelliteDied(7).act == Act::None);
	KT1_CHECK(l.BaseDied().act == Act::None);
}

KT1_CASE("SATLINK-CAPTURE", "a captured base hands its satellite over; without one it asks for one; save round-trips") {
	SatLink l; l.BaseReady(); l.SatelliteBuilt(7); l.Launched();
	const Result r = l.BaseCaptured();
	KT1_CHECK(r.act == Act::TransferSatellite && r.unit == 7);
	SatLink e; e.BaseReady();
	KT1_CHECK(e.BaseCaptured().act == Act::None);        // build already queued
	KT1::Core::Registry::Writer w; l.Save(w);
	KT1::Core::Registry::Reader rd(w.Bytes()); SatLink g;
	KT1_CHECK(g.Load(rd)); KT1_CHECK_EQ(g.Satellite(), 7);
}
