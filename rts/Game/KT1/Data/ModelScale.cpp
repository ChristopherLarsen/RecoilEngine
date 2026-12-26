/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "Game/KT1/Data/ModelScale.h"

#include <map>
#include <mutex>

#include "Game/KT1/Core/ModelLod/ModelScale.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1::Data::ModelScale {

namespace {
namespace MS = KT1::Core::ModelScale;

constexpr const char* TABLE = "data/tables/gamedata/model_scale.json";

std::mutex lock;
std::map<std::string, float> scales;
bool have = false;

void Read() {
	scales.clear();
	std::string text, error;
	CFileHandler file(TABLE, SPRING_VFS_ZIP);
	if (!file.FileExists() || !file.LoadStringData(text)) return;
	Node root;
	if (!ReadObject(text, root, error)) {
		LOG_L(L_ERROR, "[KT1] %s: %s", TABLE, error.c_str());
		return;
	}
	for (size_t i = 0; i < root.keys.size(); ++i) {
		if (root.keys[i].starts_with('_')) continue;   // the bake's notes
		const Node* n = root.items[i].Find("scale");
		float v = 0.0f;
		if (n == nullptr || n->kind != Node::Kind::Number || ReadNumber(n->text, v) != NumberError::Ok || !MS::Valid(v)) {
			LOG_L(L_ERROR, "[KT1] %s: %s has no usable scale, the model keeps its size", TABLE, root.keys[i].c_str());
			continue;
		}
		scales[root.keys[i]] = v;
	}
	LOG("[KT1] ModelScale: %d models are loaded at another size", static_cast<int>(scales.size()));
}
} // namespace

float Of(const std::string& path) {
	const std::lock_guard<std::mutex> guard(lock);
	if (!have) {
		Read();
		have = true;
	}
	const auto it = scales.find(MS::RowOf(path));
	return it != scales.end() ? it->second : 1.0f;
}

void Reset() {
	const std::lock_guard<std::mutex> guard(lock);
	scales.clear();
	have = false;
}

} // namespace KT1::Data::ModelScale
