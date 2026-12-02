// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ZoomGate.h"

#include "Game/KT1/Data/Json.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1::Audio {

std::optional<ZoomCuts> LoadSoundZoomCuts(bool design)
{
	// The caller uses the existing data_source.lua choice, as gen_data does for this table.
	const std::string selected = design ? "data/tables/sets/design/gamedata/sound_events.json"
	                                    : "data/tables/sets/parity/gamedata/sound_events.json";
	const std::string path = CFileHandler::FileExists(selected, SPRING_VFS_ZIP)
		? selected : "data/tables/gamedata/sound_events.json";
	CFileHandler file(path, SPRING_VFS_ZIP);
	std::string text;
	Data::Node manifest;
	std::string error;
	if (!file.LoadStringData(text) || !Data::ReadObject(text, manifest, error))
		return std::nullopt;
	LOG("[KT1] sound zoom native: %s", path.c_str());
	return SoundZoomCuts(manifest);
}

} // namespace KT1::Audio
