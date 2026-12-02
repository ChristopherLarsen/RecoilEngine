// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "CueSelection.h"

namespace KT1::Data {
struct Node;
}

namespace KT1::Audio {

struct MappedCueCatalog {
	CueMap cues;
	CueOverrides overrides;
};

// Unsupported catalog shapes stay on the existing Lua reader during migration.
std::optional<MappedCueCatalog> ReadMappedCueCatalog(const Data::Node& manifest);

} // namespace KT1::Audio
