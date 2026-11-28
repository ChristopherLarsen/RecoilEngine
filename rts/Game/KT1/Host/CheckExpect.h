/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: a system's intended differences in check mode (Core/SimHost/CheckExpected.h says what they are). A rule in
// check mode registers them in LoadConfig, from the same Core function its trace replay uses:
//   if (CheckMode()) Core::MySystem::Expect(KT1::CheckExpected("MySystem"));
// Their counts follow the total lines: "[KT1CHECK] MySystem expected <column> n=<count> reason: ...".

#ifndef KT1_HOST_CHECK_EXPECT_H
#define KT1_HOST_CHECK_EXPECT_H

#include "Game/KT1/Core/SimHost/CheckExpected.h"

namespace KT1 {

// the system's list, empty until the system adds to it; dropped at game shutdown (Check::Reset)
Core::SimHost::Expected& CheckExpected(const char* system);

} // namespace KT1

#endif
