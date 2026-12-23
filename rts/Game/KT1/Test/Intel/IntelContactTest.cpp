/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelContact.h and the Def save, engine-free: 12-013 a unit's own radar or sonar stealth removes it from that sensor only.

#include "../KT1Test.h"

#include <algorithm>
#include <string>

#include "Game/KT1/Core/Intel/IntelContact.h"
#include "Game/KT1/Core/Intel/IntelDetectState.h"
#include "Game/KT1/Core/Intel/Visibility.h"

using namespace KT1::Core::IntelDetect;

KT1_CASE("INTEL-FOG-OFF", "15-044: global sight covers both layers, respects cloak and invalidates the detection cache") {
	for (bool submerged : {false, true}) {
		Target target{submerged, true, false, true, true};
		KT1_CHECK(!target.GlobalVision(false, false));
		KT1_CHECK(target.GlobalVision(true, false));
		KT1_CHECK(target.MemoBits(true) != target.MemoBits(false) && target.MemoBits(true, true) != target.MemoBits(true));
		KT1_CHECK(!target.GlobalVision(true, true));
		target.cloak = true;
		KT1_CHECK(!target.GlobalVision(true, false));
	}
}

KT1_CASE("INTEL-RELATION-VIS", "02-031: focus, neutral, ally and enemy can choose independent modes") {
	namespace V = KT1::Core::Visibility;
	auto modes = V::Set(0, V::Relation::Focus, V::Mode::Never);
	modes = V::Set(modes, V::Relation::Enemies, V::Mode::Always);
	modes = V::Set(modes, V::Relation::Neutrals, V::Mode::Intel);
	KT1_CHECK(V::Get(modes, V::For(true, true, true)) == V::Mode::Never);
	KT1_CHECK(V::Get(modes, V::For(false, true, true)) == V::Mode::Intel);
	KT1_CHECK(V::Get(modes, V::For(false, false, true)) == V::Mode::Default);
	KT1_CHECK(V::Get(modes, V::For(false, false, false)) == V::Mode::Always);
	modes = V::Set(modes, V::Relation::Allies, V::Mode::Never);
	modes = V::Set(modes, V::Relation::Enemies, V::Mode::Default);
	KT1_CHECK(V::Get(modes, V::Relation::Allies) == V::Mode::Never);
	KT1_CHECK(V::Get(modes, V::Relation::Enemies) == V::Mode::Default);
}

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

KT1_CASE("INTEL-THIRD-ARMY", "INT-004-F (v2): a field hides another army's unit from outsiders only, and only for that sensor") {
	// Observer 0, field 1, surface ship 2, Gaia 3. The observing army changes without moving the ship.
	const auto sources = FieldOwners(4, 3);
	const auto covered = [&](int observer, int field) {
		const auto& list = sources.at(observer);
		return std::find(list.begin(), list.end(), field) != list.end();
	};
	const Target ship{false, true, false, false, false};
	KT1_CHECK(!ship.Radar(covered(0, 1), false, false));
	KT1_CHECK(ship.Sonar(covered(0, 0)));
	KT1_CHECK(!ship.Sonar(covered(0, 1)));
	KT1_CHECK(ship.Radar(covered(1, 1), false, false) && ship.Sonar(covered(1, 1)));
	KT1_CHECK(!covered(1, 3) && covered(1, 2));
	KT1_CHECK(ship.Vision(false));
}

KT1_CASE("INTEL-DIVE-CONTACT", "INT-002 v3 R3/R8: a ship diving loses ordinary sight and radar, remains in sonar and water vision") {
	Target ship{false, true, false, false, false};
	KT1_CHECK(ship.Vision(false) && ship.Radar(false, false, false) && ship.Sonar(false));
	KT1_CHECK(!ship.WaterVision(true));
	const auto surface = ship.MemoBits();
	ship.submerged = true;
	KT1_CHECK(surface != ship.MemoBits());
	KT1_CHECK(!ship.Vision(false) && !ship.Radar(false, false, false));
	KT1_CHECK(ship.Sonar(false) && ship.WaterVision(true) && !ship.WaterVision(false));
	ship.sonarStealth = true;
	KT1_CHECK(!ship.Sonar(false) && ship.WaterVision(true));
}

KT1_CASE("INTEL-STEALTH-MEMO", "12-022/027/030: adding or removing stealth on a stationary unit changes the detection key") {
	Target ship{false, true, false, false, false};
	const auto plain = ship.MemoBits();
	ship.radarStealth = true;
	const auto radar = ship.MemoBits();
	KT1_CHECK(plain != radar && !ship.Radar(false, false, false) && ship.Sonar(false));
	ship.sonarStealth = true;
	const auto both = ship.MemoBits();
	KT1_CHECK(both != plain && both != radar && !ship.Sonar(false));
	ship.radarStealth = ship.sonarStealth = false;
	KT1_CHECK(plain == ship.MemoBits());
	ship.cloak = true;
	KT1_CHECK(ship.MemoBits() != plain && !ship.Vision(false) && ship.Radar(false, false, false));
}

// PARITY:IN4 faf-re CAiReconDBImpl.cpp:1276-1283, 1580-1595: allied recon flags are merged as if they were the viewer's own,
// and only ordinary sight makes a unit seen.
KT1_CASE("INTEL-ALLIED-OMNI", "an ally's omni counts as own omni: each grants a contact, not sight") {
	KT1_CHECK(OmniReveal(false, false) == Reveal::None);
	KT1_CHECK(OmniReveal(false, true) == Reveal::Contact);
	KT1_CHECK(OmniReveal(true, false) == Reveal::Contact);
	KT1_CHECK(OmniReveal(true, true) == Reveal::Contact);
}

KT1_CASE("INTEL-ALLIED-OMNI-CLOAK", "omni over a cloaked enemy gives a contact, and lets ordinary sight see it") {
	const Target cloaked{false, false, true, false, false};
	KT1_CHECK(!cloaked.Vision(false));                         // the partner's own eyes do not see it
	KT1_CHECK(OmniReveal(false, true) == Reveal::Contact);     // the ally's omni alone
	KT1_CHECK(cloaked.Vision(false, true) && cloaked.Vision(true, true));   // under omni the eyes see it, in a cloak field too
	const Target diver{true, true, true, false, false};
	KT1_CHECK(!diver.WaterVision(true) && diver.WaterVision(true, true) && !diver.Vision(false, true));
	KT1_CHECK(!cloaked.GlobalVision(true, false) && cloaked.GlobalVision(true, false, true));
	KT1_CHECK(OmniReveal(false, false) == Reveal::None);       // no omni at all: nothing
}

KT1_CASE("INTEL-SELFSTEALTH-SAVE", "12-013 the sonar-stealth flag survives a save and load") {
	KT1_CHECK_EQ(SAVE_VERSION, 7u);   // v6 adds the wait of a unit's own stealth (DS-000229), v7 leaves it to IntelFacts (IN5); older ones: INTDET-SAVE-V4, -V5, -V6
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
