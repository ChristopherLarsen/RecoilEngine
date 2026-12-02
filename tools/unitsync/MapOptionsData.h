/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef UNITSYNC_MAP_OPTIONS_DATA_H
#define UNITSYNC_MAP_OPTIONS_DATA_H

#include "System/Option.h"

// True when the requested map archive supplies static options. Invalid present data is an error.
bool ParseMapOptionsData(const std::string& mapName, std::vector<Option>& options, std::set<std::string>& keys);

// True when one selected primary game supplies static options without any winning Lua option extensions.
bool ParseModOptionsData(std::vector<Option>& options, std::set<std::string>& keys);

// True for the old root filename when the selected game provides canonical option data.
bool ParseCustomModOptionsData(const std::string& fileName, std::vector<Option>& options);

#endif
