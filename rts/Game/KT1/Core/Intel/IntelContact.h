/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: whether an enemy's radar or sonar may make a contact of one unit (12-013 per-unit radar/sonar stealth, 12-027).
// Engine-free. A unit hides from radar when it stands in an owner's stealth-radar field or has its own radar stealth
// switched on; a jammer ignores the jam field it stands in the way it always did. Sonar has the same two reasons.
// DESIGN: the personal flag acts like a field around the unit alone; omni and sight are decided apart.

#ifndef KT1_CORE_INTEL_CONTACT_H
#define KT1_CORE_INTEL_CONTACT_H

namespace KT1::Core::IntelDetect {

// inField: in the owner's stealth-radar field; selfHidden: own radar stealth and it is on; jammer: the unit jams; inJam: in a jam field
constexpr bool RadarOk(bool inField, bool selfHidden, bool jammer, bool inJam) { return !inField && !selfHidden && (jammer || !inJam); }
constexpr bool SonarOk(bool inField, bool selfHidden) { return !inField && !selfHidden; }

} // namespace KT1::Core::IntelDetect

#endif
