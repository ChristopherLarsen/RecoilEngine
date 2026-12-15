/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <string>
#include "System/FileSystem/FileHandler.h"

namespace KT1::UnitMaterial {

// Both the live model and last-seen model must use the same texture. Older art archives shipped TGA.
inline std::string ResolveNormalTexture(std::string path) {
	if (CFileHandler::FileExists(path, SPRING_VFS_ZIP)) return path;
	if (!path.ends_with(".dds")) return {};
	path.replace(path.size() - 4, 4, ".tga");
	return CFileHandler::FileExists(path, SPRING_VFS_ZIP) ? path : std::string();
}

} // namespace KT1::UnitMaterial
