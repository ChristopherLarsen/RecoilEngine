/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelContact.h and the Def save, engine-free: 12-013 a unit's own radar or sonar stealth removes it from that sensor only.

#include "../KT1Test.h"

#include <string>

#include "Game/KT1/Core/Intel/IntelContact.h"
#include "Game/KT1/Core/Intel/IntelDetectState.h"

using namespace KT1::Core::IntelDetect;

KT1_CASE("INTEL-SELFSTEALTH", "12-013 own radar or sonar stealth hides the unit from that sensor only; a field still hides it") {
	KT1_CHECK(RadarOk(false, false, false, false));          // nothing hides it
	KT1_CHECK(!RadarOk(false, true, false, false));          // own radar stealth
	KT1_CHECK(!RadarOk(true, false, false, false));          // the owner's stealth field
	KT1_CHECK(!RadarOk(true, false, true, true));            // a jammer does not beat a stealth field
	KT1_CHECK(RadarOk(false, false, true, true));            // a jammer in a jam field is still a contact
	KT1_CHECK(!RadarOk(false, false, false, true));          // anyone else in a jam field is not
	KT1_CHECK(SonarOk(false, false));
	KT1_CHECK(!SonarOk(false, true));                        // own sonar stealth
	KT1_CHECK(!SonarOk(true, false));
	KT1_CHECK(SonarOk(false, false) && RadarOk(false, false, false, false));   // radar stealth alone leaves sonar: decided by two separate flags
	Def d;
	d.radarStealth = true;
	KT1_CHECK(!d.sonarStealth);
}

KT1_CASE("INTEL-SELFSTEALTH-SAVE", "12-013 the sonar-stealth flag survives a save and load; the layout is version 4") {
	KT1_CHECK_EQ(SAVE_VERSION, 4u);
	State s;
	s.defs.assign(3, Def{});
	s.defs[1].sonarStealth = true;
	s.defs[2].radarStealth = true;
	KT1::Core::Registry::Writer w;
	Save(s, w);
	const std::string bytes = w.Bytes();
	KT1::Core::Registry::Reader r(bytes);
	State got;
	KT1_CHECK(Load(got, r));
	KT1_CHECK(got.defs[1].sonarStealth && !got.defs[1].radarStealth);
	KT1_CHECK(got.defs[2].radarStealth && !got.defs[2].sonarStealth);
}
