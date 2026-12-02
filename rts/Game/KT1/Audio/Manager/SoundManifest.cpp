// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundManifest.h"

#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"

namespace KT1::Audio {

std::optional<ArchivedSoundManifest> ReadArchivedSoundManifest(bool design)
{
	const std::string selected = design ? "data/tables/sets/design/gamedata/sound_events.json"
	                                    : "data/tables/sets/parity/gamedata/sound_events.json";
	ArchivedSoundManifest manifest;
	manifest.path = CFileHandler::FileExists(selected, SPRING_VFS_ZIP)
		? selected : "data/tables/gamedata/sound_events.json";
	CFileHandler file(manifest.path, SPRING_VFS_ZIP);
	std::string text;
	std::string error;
	if (!file.LoadStringData(text) || !Data::ReadObject(text, manifest.root, error))
		return std::nullopt;
	return manifest;
}

} // namespace KT1::Audio
