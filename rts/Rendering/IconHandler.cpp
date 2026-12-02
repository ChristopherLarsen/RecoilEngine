/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "IconHandler.h"

#include <algorithm>
#include <cassert>
#include <locale>
#include <cctype>
#include <cmath>
#include <unordered_set>

#include <fmt/format.h>

#include "Rendering/GL/myGL.h"
#include "Rendering/GL/RenderBuffers.h"
#include "System/Log/ILog.h"
#include "System/UnorderedSet.hpp"
#include "System/UnorderedMap.hpp"
#include "System/StringUtil.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "Lua/LuaParser.h"
#include "Sim/Misc/ModInfo.h"
#include "Textures/Bitmap.h"
#include "Textures/TextureRenderAtlas.h"
#include "System/Exceptions.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/FileHandler.h"

namespace icon {

CIconHandler iconHandler;

/******************************************************************************/
//
//  CIconHandler
//

void CIconHandler::Kill()
{
	defaultIconIdx = INVALID_ICON_INDEX;
	drawOrderIconCount = 0;

	glDeleteTextures(2, atlasTextureIDs.data());
	atlasTextureIDs = { 0 };
	atlasTextureSizes = { int2{0, 0}, int2{0, 0} };

	atlases = { nullptr };
	atlasNeedsUpdate = { false };

	iconsMap.clear();
	iconsData.clear();
}


void CIconHandler::DumpAtlasTextures(const std::string& fileExt) const
{
	if (atlasTextureIDs[0]) {
		for (int level = 0; level < DEFAULT_NUM_OF_TEXTURE_LEVELS; ++level) {
			glSaveTexture(atlasTextureIDs[0], fmt::format("IconsAtlas1-{}.{}", level, fileExt).c_str(), level);
		}
	}
	if (atlasTextureIDs[1]) {
		for (int level = 0; level < DEFAULT_NUM_OF_TEXTURE_LEVELS; ++level) {
			glSaveTexture(atlasTextureIDs[1], fmt::format("IconsAtlas2-{}.{}", level, fileExt).c_str(), level);
		}
	}
}

bool CIconHandler::UpdateAtlasData(size_t atlasIdx)
{
	auto& atlas = atlases[atlasIdx];
	if (atlas)
		return true;

	atlas = std::make_unique<CTextureRenderAtlas>(CTextureAtlas::ATLAS_ALLOC_LEGACY, 0, 0, DEFAULT_NUM_OF_TEXTURE_LEVELS, GL_RGBA8, IntToString(atlasIdx, "IconsAtlas_%i"));

	spring::unordered_set<std::string> invalidIcons;

	// Sort icon names to ensure deterministic ordering across runs
	std::vector<std::string> sortedIconNames;
	sortedIconNames.reserve(iconsMap.size());
	for (const auto& [iconName, _] : iconsMap) {
		sortedIconNames.push_back(iconName);
	}
	std::sort(sortedIconNames.begin(), sortedIconNames.end());

	for (const auto& iconName : sortedIconNames) {
		const auto iconIndex = iconsMap[iconName];
		const auto& iconData = iconsData[iconIndex];

		if (iconData.GetAtlasIndex() != atlasIdx)
			continue;

		if (!atlas->AddTexFromFile(iconName, iconData.GetFileName(), iconData.GetSrcTexCoords())) {
			LOG_L(L_WARNING, "[CIconHandler::%s] Failed to load icon=%s, bitmap=%s", __func__, iconName.c_str(), iconData.GetFileName().c_str());
			invalidIcons.emplace(iconName);
		}
	}

	// everything above was loaded from a single image atlas, no need to run CTextureRenderAtlas machinery
	if (auto allFiles = atlas->GetAllFileNames(); allFiles.size() == 1) {
		const auto& uniqueSubTexMap = atlas->GetUniqueSubTexMap();
		for (const auto& [iconName, uniqSubTexName] : atlas->GetNameToUniqueSubTexMap()) {
			auto it = uniqueSubTexMap.find(uniqSubTexName);
			auto& item = iconsData[*iconsMap.try_get(iconName)];
			item.SetTexCoords(AtlasedTexture{ it->second.subTexCoords, 0 });
		}
	}

	if (auto it = invalidIcons.find("default"); it != invalidIcons.end()) {
		bool res = atlas->AddTexFromFile("default", "bitmaps/defaultradardot.png");
		assert(res);
		invalidIcons.erase(it);
	}

	if (!atlas->CalculateAtlas()) {
		atlas = nullptr;
		return false;
	}

	for (const auto& [iconName, _] : atlas->GetNameToUniqueSubTexMap()) {
		auto& item = iconsData[*iconsMap.try_get(iconName)];
		item.SetTexCoords(atlas->GetTexture(iconName));
	}

	const auto& defTC = iconsData[defaultIconIdx].GetTexCoords();
	for (const auto& iconName : invalidIcons) {
		auto& item = iconsData[*iconsMap.try_get(iconName)];
		item.SetTexCoords(defTC);
	}

	return true;
}

bool CIconHandler::CreateAtlasTexture(size_t atlasIdx)
{
	auto& atlas = atlases[atlasIdx];

	if (!atlas)
		return false;

	if (auto allFiles = atlas->GetAllFileNames(); allFiles.size() == 1) {
		CBitmap bm;

		if (!bm.Load(*allFiles.begin()))
			return false;

		glDeleteTextures(1, &atlasTextureIDs[atlasIdx]);
		atlasTextureIDs[atlasIdx] = 0; // just in case
		atlasTextureIDs[atlasIdx] = bm.CreateMipMapTexture();
		atlasTextureSizes[atlasIdx] = int2(bm.xsize, bm.ysize);

		// CBitmap::CreateTexture defaults to GL_REPEAT, which is not what we want for atlas
		glBindTexture(GL_TEXTURE_2D, atlasTextureIDs[atlasIdx]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		return true;
	}

	if (!atlas->CreateAtlasTexture())
		return false;

	atlasTextureSizes[atlasIdx] = atlas->GetAtlasSize();

	if (atlasTextureIDs[atlasIdx]) {
		glDeleteTextures(1, &atlasTextureIDs[atlasIdx]);
		atlasTextureIDs[atlasIdx] = 0; // just in case
	}

	atlasTextureIDs[atlasIdx] = atlas->DisownTexture();
	atlas = nullptr;

	return true;
}

namespace {

using KT1::Data::Node;
constexpr char ICON_CATALOG[] = "gamedata/kt1_icon_types.json";

[[noreturn]] void IconCatalogError(std::string_view reason)
{
	throw content_error(fmt::format("{}: {}", ICON_CATALOG, reason));
}

void CheckCatalogKeys(const Node& node)
{
	if (node.kind == Node::Kind::Object) {
		std::unordered_set<std::string_view> fields;
		for (const auto& key : node.keys) {
			if (!fields.emplace(key).second)
				IconCatalogError(fmt::format("duplicate key {}", key));
		}
	}
	for (const auto& item : node.items)
		CheckCatalogKeys(item);
}

float IconNumber(const Node& record, std::string_view key, float fallback)
{
	const auto* value = record.Find(key);
	if (value == nullptr)
		return fallback;

	float result;
	if (value->kind != Node::Kind::Number || KT1::Data::ReadNumber(value->text, result) != KT1::Data::NumberError::Ok)
		IconCatalogError(fmt::format("{} must be a finite number", key));
	return result;
}

bool IsIconCatalogName(std::string_view name)
{
	const auto letterOrDigit = [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
	};
	return !name.empty() && letterOrDigit(name.front()) &&
		std::all_of(name.begin() + 1, name.end(), [&](char c) { return c == '_' || letterOrDigit(c); });
}

std::vector<IconData> ReadIconCatalog()
{
	CFileHandler file(ICON_CATALOG, SPRING_VFS_MOD);
	std::string bytes, error;
	Node root;
	if (!file.LoadStringData(bytes))
		IconCatalogError("could not read the primary archive catalog");
	if (!KT1::Data::ReadObject(bytes, root, error))
		IconCatalogError(error);
	CheckCatalogKeys(root);

	const auto* format = root.Find("format");
	const auto* icons = root.Find("icons");
	if (format == nullptr || format->kind != Node::Kind::String || format->text != "kt1-icon-types-v1" ||
	    icons == nullptr || icons->kind != Node::Kind::Object || icons->items.empty())
		IconCatalogError("expected a nonempty kt1-icon-types-v1 catalog");

	std::vector<IconData> records;
	records.reserve(icons->items.size());
	for (std::size_t i = 0; i < icons->items.size(); ++i) {
		const auto& name = icons->keys[i];
		const auto& icon = icons->items[i];
		if (!IsIconCatalogName(name) || icon.kind != Node::Kind::Object)
			IconCatalogError(fmt::format("invalid icon {}", name));

		// The generated catalog uses the canonical keys understood by both readers.
		constexpr std::array<std::string_view, 9> fields = {
			"bitmap", "size", "distance", "radiusadjust", "u0", "v0", "u1", "v1", "draworder",
		};
		for (const auto& key : icon.keys) {
			if (std::find(fields.begin(), fields.end(), key) == fields.end())
				IconCatalogError(fmt::format("unknown field {} on {}", key, name));
		}

		const auto* bitmap = icon.Find("bitmap");
		const auto* radius = icon.Find("radiusadjust");
		if ((bitmap != nullptr && bitmap->kind != Node::Kind::String) ||
		    (radius != nullptr && radius->kind != Node::Kind::Bool))
			IconCatalogError(fmt::format("invalid bitmap or radiusadjust on {}", name));
		const float4 texCoords{IconNumber(icon, "u0", 0.0f), IconNumber(icon, "v0", 0.0f),
		                       IconNumber(icon, "u1", 1.0f), IconNumber(icon, "v1", 1.0f)};
		records.emplace_back(name, bitmap == nullptr ? "" : bitmap->text,
			IconNumber(icon, "size", 1.0f), IconNumber(icon, "distance", 1.0f), 0,
			radius != nullptr && radius->boolean, texCoords, IconNumber(icon, "draworder", 0.0f));
	}
	std::sort(records.begin(), records.end(), [](const auto& a, const auto& b) { return a.GetName() < b.GetName(); });

	return records;
}

} // namespace

void CIconHandler::LoadIcons(const std::string& filename)
{
	const auto primaryOwner = archiveScanner->NameFromArchive(modInfo.filename);
	const auto catalogOwner = CFileHandler::GetArchiveContainingFile(ICON_CATALOG, SPRING_VFS_MOD);
	const auto legacyOwner = CFileHandler::GetArchiveContainingFile(filename, SPRING_VFS_MOD);
	const bool native = !primaryOwner.empty() && catalogOwner == primaryOwner &&
		(legacyOwner.empty() || legacyOwner == primaryOwner);

	std::vector<IconData> records;
	if (native) {
		records = ReadIconCatalog();
	} else {
		LuaParser luaParser(filename, SPRING_VFS_MOD_BASE, SPRING_VFS_MOD_BASE);

		if (!luaParser.Execute())
			throw content_error(fmt::format("{}: {}", filename, luaParser.GetErrorLog()));

		const LuaTable iconTypes = luaParser.GetRoot();
		std::vector<std::string> iconNames;
		iconTypes.GetKeys(iconNames);
		records.reserve(iconNames.size());

		for (const auto& iconName : iconNames) {
			const auto definition = iconTypes.SubTable(iconName);
			const float4 texCoords{definition.GetFloat("u0", 0.0f), definition.GetFloat("v0", 0.0f),
			                       definition.GetFloat("u1", 1.0f), definition.GetFloat("v1", 1.0f)};
			records.emplace_back(iconName, definition.GetString("bitmap", ""),
				definition.GetFloat("size", 1.0f), definition.GetFloat("distance", 1.0f), 0,
				definition.GetBool("radiusAdjust", false), texCoords, definition.GetFloat("drawOrder", 0.0f));
		}
	}

	for (const auto& icon : records) {
		const auto& texCoords = icon.GetSrcTexCoords();
		AddIcon(0, icon.GetName(), icon.GetFileName(), icon.GetSize(), icon.GetDistance(),
			icon.GetRadiusAdjust(), texCoords.x, texCoords.y, texCoords.z, texCoords.w, icon.GetDrawOrder());
	}
	if (native) {
		LOG("[KT1 icons] native atlas catalog %s (%zu definitions), archive=%s",
			ICON_CATALOG, records.size(), primaryOwner.c_str());
	} else if (!catalogOwner.empty()) {
		LOG("[KT1 icons] Lua atlas fallback, primary=%s, catalog=%s, legacy=%s",
			primaryOwner.c_str(), catalogOwner.c_str(), legacyOwner.c_str());
	}

	atlasNeedsUpdate.set(0);

	// force Update()
	Update();
}

bool CIconHandler::AddIcon(
	uint32_t atlasIndex,
	const std::string& iconName,
	const std::string& texFileName,
	float size,
	float distance,
	bool radAdj,
	float u0, float v0, float u1, float v1,
	float drawOrder
) {
	auto it = iconsMap.find(iconName);
	if (it != iconsMap.end()) {
		FreeIcon(iconName);
	} else {
		it = iconsMap.emplace(iconName, iconsData.size()).first;
		iconsData.emplace_back();
	}

	iconsData[it->second] = IconData{
		iconName,
		texFileName,
		size,
		distance,
		atlasIndex,
		radAdj,
		float4{u0, v0, u1, v1},
		drawOrder
	};

	drawOrderIconCount += (drawOrder != 0.0f);

	// do basic check instead of the full load procedure
	return CFileHandler::FileExists(texFileName, SPRING_VFS_ALL);
}


bool CIconHandler::FreeIcon(const std::string& iconName)
{
	if (iconName == "default")
		return false;

	auto it = iconsMap.find(iconName);

	if (it == iconsMap.end())
		return false;

	if (const auto& ai = iconsData[it->second].GetAtlasIndex(); ai > 0) {
		atlasNeedsUpdate.set(ai);
	}

	drawOrderIconCount -= (iconsData[it->second].GetDrawOrder() != 0.0f);

	iconsData[it->second] = IconData{};
	it->second = defaultIconIdx;

	return true;
}

void CIconHandler::Update()
{
	if (atlasNeedsUpdate.none())
		return;

	auto defIt = iconsMap.find("default");
	if (defIt == iconsMap.end()) {
		defIt = iconsMap.emplace("default", iconsData.size()).first;
		iconsData.emplace_back(
			"default",
			"bitmaps/defaultradardot.png",
			1.0f,
			1.0f,
			0,
			false,
			float4{
				0.0f,
				0.0f,
				1.0f,
				1.0f
			}
		);
	}

	defaultIconIdx = defIt->second;

#ifdef HEADLESS
	// Headless builds don't render icons; skip the atlas pipeline entirely.
	// Clearing the bits makes the atlasNeedsUpdate.none() check above short-circuit
	// all subsequent calls to Update().
	atlasNeedsUpdate.reset();
	return;
#endif

	for (size_t i = 0; i < atlasNeedsUpdate.size(); ++i) {
		if (!atlasNeedsUpdate.test(i))
			continue;

		if (UpdateAtlasData(i) && CreateAtlasTexture(i))
			atlasNeedsUpdate.reset(i);
	}
}

std::pair<bool, spring::unordered_map<std::string, size_t>::const_iterator> CIconHandler::FindIconIdx(const std::string& iconName) const
{
	const auto it = iconsMap.find(iconName);
	return std::make_pair(it != iconsMap.end(), it);
}

const IconData& CIconHandler::GetIconData(const std::string& iconName) const
{
	const auto* ptrIconIdx = iconsMap.try_get(iconName);
	assert(ptrIconIdx != nullptr && (*ptrIconIdx) < iconsData.size());
	return iconsData[*ptrIconIdx];
}

const IconData& CIconHandler::GetIconData(size_t iconIdx) const
{
	assert(iconIdx < iconsData.size());
	return iconsData[iconIdx];
}

size_t CIconHandler::GetIconIdx(const std::string& iconName) const
{
	if (const auto& [found, it] = FindIconIdx(iconName); found)
		return it->second;
	else
		return INVALID_ICON_INDEX;
}

size_t CIconHandler::GetIconIdxOrDefault(const std::string& iconName) const
{
	if (const auto& [found, it] = FindIconIdx(iconName); found)
		return it->second;
	else
		return defaultIconIdx;
}

}