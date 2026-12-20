/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// DS-000024 (parity: FAF CAcquireTargetTask clears the target and returns on Hold Fire before the projectile branch;
// counted-projectile launchers wait while GetFireState() == 1): a unit on Hold Fire intercepts nothing on its own,
// claims no missile and spends no stored interceptor. The engine's hold-fire state is 0 (FIRESTATE_HOLDFIRE).

#include <cstdint>

namespace KT1::Core::Defence {
constexpr int32_t ENGINE_HOLD_FIRE = 0;
constexpr bool AutoIntercepts(int32_t fireState) { return fireState != ENGINE_HOLD_FIRE; }
} // namespace KT1::Core::Defence
