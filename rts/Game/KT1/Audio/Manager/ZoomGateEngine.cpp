// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ZoomGate.h"

#include "SoundManifest.h"
#include "System/Log/ILog.h"

namespace KT1::Audio {

std::optional<ZoomCuts> LoadSoundZoomCuts(bool design)
{
	const auto manifest = ReadArchivedSoundManifest(design);
	if (!manifest)
		return std::nullopt;
	LOG("[KT1] sound zoom native: %s", manifest->path.c_str());
	return SoundZoomCuts(manifest->root);
}

} // namespace KT1::Audio
