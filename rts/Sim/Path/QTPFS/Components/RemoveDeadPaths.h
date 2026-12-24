/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef QTPFS_SYSTEMS_REMOVE_DEAD_PATHS_H__
#define QTPFS_SYSTEMS_REMOVE_DEAD_PATHS_H__

#include <cstddef>
#include "System/Ecs/Components/BaseComponents.h"

namespace QTPFS {

ALIAS_COMPONENT(PathDelayedDelete, int);

struct RemoveDeadPathsComponent {
	static constexpr std::size_t page_size = 1;

	int refreshRate = 15; // for 30 steps a second: Init sets it for the rate
	int refreshOffset = 1;
	bool deleteAll = false;
};

}

#endif