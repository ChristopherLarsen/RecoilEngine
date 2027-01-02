/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: unit pictures made ready (UnitPictures.h).

#include "UnitPictures.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/HudKit/UnitPicture.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Textures/Bitmap.h"
#include "Sim/Misc/SideParser.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

#include <chrono>
#include <set>
#include <unordered_map>
#include <vector>

namespace KT1::UnitPictures {
namespace {

constexpr const char* FOLDER = "unitpics/";
std::unordered_map<std::string, Ready> ready;   // by file name

} // namespace

Ready Make(const std::string& file) {
	namespace P = Core::HudKit::UnitPicture;
	CBitmap bmp;
	if (!bmp.Load(file) || bmp.compressed || bmp.channels != 4 || bmp.GetDataTypeSize() != 1) return {};
	const auto lit = P::WithGlow(bmp.GetRawMem(), bmp.xsize, bmp.ysize);
	return {CBitmap(lit.rgba.data(), lit.width, lit.height).CreateMipMapTexture(0.0f, P::SHARPEN), lit.width, lit.height};
}

Ready Take(const std::string& source) {
	const auto found = ready.find(source.substr(source.rfind('/') + 1));
	if (found == ready.end()) return {};
	const Ready out = found->second;
	ready.erase(found);
	return out;
}

void Drop() {
	for (const auto& [name, picture]: ready) glDeleteTextures(1, &picture.texture);
	ready.clear();
}

void Prepare() {
#ifndef HEADLESS
	Drop();
	if (gu->spectating || !teamHandler.IsValidTeam(gu->myTeam)) return;
	const auto start = std::chrono::steady_clock::now();
	std::string unit = sideParser.GetStartUnit(std::string(teamHandler.Team(gu->myTeam)->GetSideName()));
	if (unit.empty() && sideParser.GetCount() > 0) unit = sideParser.GetStartUnit(0u);   // as the match start does
	const auto* first = unitDefHandler->GetUnitDefByName(unit);
	if (first == nullptr) return;
	std::vector<const UnitDef*> open{first};
	std::set<int> seen{first->id};
	const auto add = [&](const std::string& name) {
		const auto* def = unitDefHandler->GetUnitDefByName(name);
		if (def != nullptr && seen.insert(def->id).second) open.push_back(def);
	};
	for (size_t i = 0; i < open.size(); ++i) {
		const UnitDef* def = open[i];
		for (const auto& [place, name]: def->buildOptions) add(name);
		if (const auto next = def->customParams.find("eco_upgrade_to"); next != def->customParams.end()) add(next->second);
		const std::string name = def->name + ".png";
		if (!CFileHandler::FileExists(FOLDER + name, SPRING_VFS_ALL)) continue;
		if (const Ready made = Make(FOLDER + name); made.texture != 0) ready[name] = made;
	}
	LOG("[KT1] UnitPictures: %d made ready in %.0f ms", static_cast<int>(ready.size()),
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
#endif
}

} // namespace KT1::UnitPictures
