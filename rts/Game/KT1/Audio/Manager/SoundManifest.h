// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "Game/KT1/Data/Json.h"

#include <optional>

namespace KT1::Audio {

struct ArchivedSoundManifest {
	Data::Node root;
	std::string path;
};

bool ParseSoundManifest(std::string_view text, Data::Node& root);

// The caller supplies the same design/parity choice used by gamedata/gen_data.lua.
std::optional<ArchivedSoundManifest> ReadArchivedSoundTable(bool design, std::string_view table, bool* present = nullptr);
std::optional<ArchivedSoundManifest> ReadArchivedSoundManifest(bool design);

} // namespace KT1::Audio
