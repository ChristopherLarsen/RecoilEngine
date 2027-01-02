/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "ModelKeep.h"

#include <set>
#include <utility>
#include <vector>

#include "Game/GameSetup.h"
#include "Rendering/Models/IModelParser.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"
#include "System/StringUtil.h"
#include "System/Misc/SpringTime.h"

namespace KT1::Front::ModelKeep {

namespace {
constexpr int SLICE_MS = 8;               // DESIGN: main-thread time per frame spent loading models

std::string mapName;                      // the map prepared (mounted here); empty: none
std::vector<std::string> pending;
size_t total = 0, done = 0;
bool armed = false, kept = false;
bool readyAtOnce = false;                 // the prepared map has no models to load, not told yet

bool IsModel(const std::string& f) {
	const std::string ext = FileSystem::GetExtensionLowerCase(f);
	return ext == "s3o" || ext == "3do" || ext == "glb" || ext == "gltf" || ext == "dae" || ext == "obj" || ext == "fbx";
}
std::set<std::string> Models() {
	std::set<std::string> out;
	for (const auto& f: vfsHandler->GetFilesInDir("objects3d/", true, CVFSHandler::Section::Map)) if (IsModel(f)) out.insert("objects3d/" + f);
	return out;
}
} // namespace

void Prepare(const std::string& map) {
	if (map.empty() || map == mapName) return;
	if (gameSetup != nullptr && map == gameSetup->mapName) return;   // the menu's own map: its models are loaded already
	if (!mapName.empty()) vfsHandler->RemoveArchive(mapName);
	pending.clear();
	total = done = 0;
	readyAtOnce = false;
	mapName = map;
	const auto before = Models();
	if (!vfsHandler->AddArchiveWithDeps(map, false)) {
		LOG_L(L_WARNING, "[ModelKeep] could not mount %s", map.c_str());
		mapName.clear();
		return;
	}
	for (const auto& f: Models()) if (before.count(f) == 0) pending.push_back(f);
	total = pending.size();
	readyAtOnce = pending.empty();
	LOG("[ModelKeep] %s: %u models to load", map.c_str(), static_cast<unsigned>(total));
}

bool Tick() {
	if (pending.empty()) return std::exchange(readyAtOnce, false);
	const int before = Percent();
	const spring_time end = spring_gettime() + spring_msecs(SLICE_MS);
	while (!pending.empty() && spring_gettime() < end) {
		modelLoader.LoadModel(pending.back(), false);   // parse, upload the geometry and load the textures
		pending.pop_back();
		++done;
	}
	if (pending.empty()) LOG("[ModelKeep] %s: models loaded", mapName.c_str());
	return Percent() != before;
}

int Percent() { return total == 0 ? 100 : static_cast<int>(done * 100 / total); }
bool Ready(const std::string& map) {
	if (gameSetup != nullptr && map == gameSetup->mapName) return true;
	return map == mapName && pending.empty();
}
void Arm(const std::string& map) { armed = !mapName.empty() && Ready(map) && map == mapName; }

bool TakeKeep() {
	kept = armed;
	armed = false;
	// kept: the match mounts the map itself; the archive moves to the temp sections like the others. Not kept: the restart unmounts
	// the map, so what was still to load cannot be found any more
	mapName.clear();
	pending.clear();
	total = done = 0;
	readyAtOnce = false;
	return kept;
}
bool Kept() {
	const bool k = kept;
	kept = false;
	return k;
}

} // namespace KT1::Front::ModelKeep
