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
struct Row { float scale = 1.0f, seat = 0.0f; };
std::map<std::string, Row> rows;
bool have = false;

void Read() {
	rows.clear();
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
		Row& row = rows[root.keys[i]];
		row.scale = v;
		const Node* seat = root.items[i].Find("seat");
		if (seat == nullptr) continue;
		if (seat->kind != Node::Kind::Number || ReadNumber(seat->text, v) != NumberError::Ok || !MS::ValidSeat(v)) {
			LOG_L(L_ERROR, "[KT1] %s: %s has no usable seat, the model is not raised", TABLE, root.keys[i].c_str());
			continue;
		}
		row.seat = v;
	}
	LOG("[KT1] ModelScale: %d models are loaded at another size", static_cast<int>(rows.size()));
}

Row RowFor(const std::string& path) {
	const std::lock_guard<std::mutex> guard(lock);
	if (!have) {
		Read();
		have = true;
	}
	const auto it = rows.find(MS::RowOf(path));
	return it != rows.end() ? it->second : Row{};
}
} // namespace

float Of(const std::string& path) { return RowFor(path).scale; }
float SeatOf(const std::string& path) { return RowFor(path).seat; }

void Reset() {
	const std::lock_guard<std::mutex> guard(lock);
	rows.clear();
	have = false;
}

} // namespace KT1::Data::ModelScale
