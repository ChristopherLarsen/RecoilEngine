/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the two enums a rule declaration needs (KT1Rule.h), apart from the helpers in Switch.h and Persist.h, so the
// ~200 files that include KT1Rule.h do not rebuild when those helpers change.

#ifndef KT1_CORE_REGISTRY_RULEENUMS_H
#define KT1_CORE_REGISTRY_RULEENUMS_H

#include <cstdint>

namespace KT1::Core::Registry {

enum class SwitchMode : uint8_t { Off, On, Check };
enum class Persist : uint8_t { Unknown, Stateless, Saved };

}

#endif
