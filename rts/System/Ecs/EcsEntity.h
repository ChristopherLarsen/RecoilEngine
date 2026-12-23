/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#pragma once

// entt::entity and entt::null only, for headers that keep an entity id. The whole of entt (EcsMain.h) costs every file that
// includes it about 3 s; a header that reaches many files includes this one.

#define ENTT_USE_ATOMIC   // as EcsMain.h: read by entt's config.h on the first include of any entt header

#include "lib/entt/src/entt/entity/entity.hpp"
