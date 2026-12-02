// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundManifest.h"

#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"

namespace KT1::Audio {

std::optional<ArchivedSoundManifest> ReadArchivedSoundTable(bool design, std::string_view table, bool* present)
{
	const std::string member = "gamedata/" + std::string(table) + ".json";
	const std::string selected = std::string(design ? "data/tables/sets/design/" : "data/tables/sets/parity/") + member;
	ArchivedSoundManifest manifest;
	manifest.path = CFileHandler::FileExists(selected, SPRING_VFS_ZIP)
		? selected : "data/tables/" + member;
	CFileHandler file(manifest.path, SPRING_VFS_ZIP);
	if (present != nullptr)
		*present = file.FileExists();
	std::string text;
	if (!file.LoadStringData(text) || !ParseSoundManifest(text, manifest.root))
		return std::nullopt;
	return manifest;
}

std::optional<ArchivedSoundManifest> ReadArchivedSoundManifest(bool design)
{
	return ReadArchivedSoundTable(design, "sound_events");
}

} // namespace KT1::Audio
