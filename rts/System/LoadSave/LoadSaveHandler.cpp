/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LoadSaveHandler.h"
#include "CregLoadSaveHandler.h"
#include "LuaLoadSaveHandler.h"
#include "SupComSaveState.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Front/ResumedFrom.h" // KT1 hook: StampOf
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileSystem.h"
#include "System/Log/ILog.h"

#include <fstream>

SaveFileData globalSaveFileData;

bool ILoadSaveHandler::UsesFullState() const { return SupComSaveState::FullState(); }


ILoadSaveHandler* ILoadSaveHandler::CreateHandler(const std::string& saveFile)
{
	const std::string& ext = FileSystem::GetExtensionLowerCase(saveFile);

	if (ext == "ssf")
		return (new CCregLoadSaveHandler());
	if (ext == "slsf")
		return (new CLuaLoadSaveHandler());

	LOG_L(L_WARNING, "[ILoadSaveHandler::%s] unknown save-file extension \"%s\"", __func__, ext.c_str());
	return (new DummyLoadSaveHandler());
}


bool ILoadSaveHandler::CreateSave(
	const std::string& saveFile,
	const std::string& saveArgs
) {
	if (!FileSystem::CreateDirectory("Saves"))
		return false;

	if (saveArgs != "-y" && FileSystem::FileExists(saveFile)) {
		LOG_L(L_WARNING, "[ILoadSaveHandler::%s] file \"%s\" already exists (use /save <filename> -y to override)", __func__, saveFile.c_str());
		return false;
	}

	ILoadSaveHandler* ls = CreateHandler(saveFile);

	ls->SaveInfo(gameSetup->mapName, gameSetup->modName);
	ls->SaveGame(saveFile);
	if (FileSystem::GetExtensionLowerCase(saveFile) != "ssf")
		LOG("[ILoadSaveHandler::%s] saved game to file \"%s\"", __func__, saveFile.c_str());
	delete ls;
	return true;
}

std::string ILoadSaveHandler::StampOf(const std::string& file)
{
	using KT1::Core::Front::SAVE_TAIL;
	std::ifstream in(dataDirsAccess.LocateFile(FindSaveFile(file)), std::ios::binary | std::ios::ate);
	if (!in)
		return {};
	const auto size = static_cast<std::streamoff>(in.tellg());
	if (size < static_cast<std::streamoff>(SAVE_TAIL))
		return {};
	std::string tail(SAVE_TAIL, '\0');
	in.seekg(size - static_cast<std::streamoff>(SAVE_TAIL));
	in.read(tail.data(), SAVE_TAIL);
	return in ? KT1::Core::Front::SaveStamp(tail, static_cast<uint64_t>(size)) : std::string();
}

std::string ILoadSaveHandler::FindSaveFile(const std::string& file)
{
	if (FileSystem::FileExists(file))
		return file;

	return (FileSystem::EnsurePathSepAtEnd("Saves") + file);
}

