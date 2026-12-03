/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement: the site check another native system asks (GG.Placement.Check(nil, def, x, y, z, facing)).

#ifndef KT1_RULES_PLACEMENT_API_H
#define KT1_RULES_PLACEMENT_API_H

namespace KT1::Placement {

// whether the structure may not stand there, for any army; false: not a structure, or the rule is off
bool SiteRefused(int def, float x, float z, int facing);

} // namespace KT1::Placement

#endif
