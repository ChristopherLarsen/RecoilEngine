/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "Game/KT1/Core/Front/SaveFolder.h" // KT1: the folder a save is written in
#include "Game/KT1/Core/Front/SaveRequest.h"
#include <zlib.h>

#include "ExternalAI/SkirmishAIHandler.h"
#include "ExternalAI/EngineOutHandler.h"
#include "CregLoadSaveHandler.h"
#include "Game/KT1/KT1Registry.h" // KT1 hook: save state
#include "Game/KT1/Core/Registry/SaveFormat.h" // KT1: whole-save format version
#include "Map/MapDamage.h"
#include "Map/ReadMap.h"
#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/GameVersion.h"
#include "Game/GlobalUnsynced.h"
#include "Game/WaitCommandsAI.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/UI/Groups/GroupHandler.h"
#include "Lua/LuaGaia.h"
#include "Lua/LuaRules.h"
#include "Net/GameServer.h"
#include "Rendering/Textures/ColorMap.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Rendering/Env/Decals/GroundDecalHandler.h"
#include "Sim/Ecs/Helper.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Misc/BuildingMaskMap.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Game/KT1/Host/Field.h" // KT1 hook: movement field
#include "Sim/Misc/InterceptHandler.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/SmoothHeightMesh.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/Wind.h"
#include "Sim/Misc/YardmapStatusEffectsMap.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Scripts/CobEngine.h"
#include "Sim/Units/Scripts/UnitScriptEngine.h"
#include "Sim/Units/Scripts/NullUnitScript.h"
#include "Sim/Weapons/PlasmaRepulser.h"
#include "System/EventHandler.h"
#include "System/LoadLock.h"
#include "System/SafeUtil.h"
#include "System/Platform/errorhandler.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/GZFileHandler.h"
#include "System/Threading/ThreadPool.h"
#include "System/creg/SerializeLuaState.h"
#include "System/creg/Serializer.h"
#include "System/GlobalRNG.h"
#include "System/LoadSave/SupComSaveState.h"
#include "Lua/SupComTargeting.h"
#include "Lua/SupComIntFacts.h"   // supcom: intel state in save games
#include "Lua/SupComIntIndex.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/Exceptions.h"
#include "System/Sync/SysHash.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/TdfParser.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"
#include "System/Log/ILog.h"

#define MAX_STRING_SIZE (1 << 19) // 512kB excluding null-term


namespace {

std::string RequiredArchiveDigest(const std::string& name) {
	if (name.empty())
		throw content_error("[LSH] Required-package save has an empty archive name.");
	const auto checksum = archiveScanner->GetArchiveCompleteChecksumBytes(archiveScanner->ArchiveFromName(name));
	if (checksum == sha512::raw_digest{})
		throw content_error("[LSH] Required-package save archive is missing: " + name);
	sha512::hex_digest hex;
	sha512::dump_digest(checksum, hex);
	return hex.data();
}

std::string RequiredPackageSaveVersion(const std::string& sync, const char* seal, const std::string& game, const std::string& map) {
	return sync + seal + RequiredArchiveDigest(game) + ":" + RequiredArchiveDigest(map);
}

} // namespace

CCregLoadSaveHandler::CCregLoadSaveHandler()
{}

CCregLoadSaveHandler::~CCregLoadSaveHandler() = default;

#ifdef USING_CREG
class CGameStateCollector
{
	CR_DECLARE_STRUCT(CGameStateCollector)

public:
	CGameStateCollector() = default;

	void Serialize(creg::ISerializer* s);
};

CR_BIND(CGameStateCollector, )
CR_REG_METADATA(CGameStateCollector, (
	CR_SERIALIZER(Serialize)
))


void CGameStateCollector::Serialize(creg::ISerializer* s)
{
	s->SerializeObjectInstance(gs, gs->GetClass());
	if (SupComSaveState::FullState()) {
		// supcom hook (SaveGameFullState): the synced random generator; without it a loaded game draws a different random stream
		// (idle hover drift, weapon spread, id pool) and stops being identical to the game that was saved
		decltype(gsRNG.GetGenState()) val = 0, seq = 0, init = 0, last = 0;
		gsRNG.GetFullState(val, seq, init, last);
		s->SerializeInt(&val);
		s->SerializeInt(&seq);
		s->SerializeInt(&init);
		s->SerializeInt(&last);
		if (!s->IsWriting())
			gsRNG.SetFullState(val, seq, init, last);
	}
	s->SerializeObjectInstance(gu, gu->GetClass());
	s->SerializeObjectInstance(gameSetup, gameSetup->GetClass());
	s->SerializeObjectInstance(game, game->GetClass());
	s->SerializeObjectInstance(readMap, readMap->GetClass());
	s->SerializeObjectInstance(&quadField, quadField.GetClass());
	s->SerializeObjectInstance(&unitHandler, unitHandler.GetClass());
	s->SerializeObjectInstance(&globalUnitParams, globalUnitParams.GetClass());
	s->SerializeObjectInstance(cobEngine, cobEngine->GetClass());
	s->SerializeObjectInstance(unitScriptEngine, unitScriptEngine->GetClass());
	s->SerializeObjectInstance(&CNullUnitScript::value, CNullUnitScript::value.GetClass());
	s->SerializeObjectInstance(&featureHandler, featureHandler.GetClass());
	s->SerializeObjectInstance(losHandler, losHandler->GetClass());
	s->SerializeObjectInstance(&interceptHandler, interceptHandler.GetClass());
	s->SerializeObjectInstance(CCategoryHandler::Instance(), CCategoryHandler::Instance()->GetClass());
	if (!s->IsWriting()) KT1::field.Reset(); // KT1 hook: restore the stock queries on load
	s->SerializeObjectInstance(&groundBlockingObjectMap, groundBlockingObjectMap.GetClass());
	s->SerializeObjectInstance(&yardmapStatusEffectsMap, yardmapStatusEffectsMap.GetClass());
	s->SerializeObjectInstance(&buildingMaskMap, buildingMaskMap.GetClass());
	s->SerializeObjectInstance(&projectileHandler, projectileHandler.GetClass());
	CPlasmaRepulser::SerializeShieldSegmentCollectionPool(s);
	CColorMap::SerializeColorMaps(s);
	s->SerializeObjectInstance(&waitCommandsAI, waitCommandsAI.GetClass());
	s->SerializeObjectInstance(&envResHandler, envResHandler.GetClass());
	s->SerializeObjectInstance(&moveDefHandler, moveDefHandler.GetClass());
	s->SerializeObjectInstance(&teamHandler, teamHandler.GetClass());
	for (int a = 0; a < teamHandler.ActiveTeams(); a++) {
		s->SerializeObjectInstance(&uiGroupHandlers[a], uiGroupHandlers[a].GetClass());
	}
	s->SerializeObjectInstance(&commandDescriptionCache, commandDescriptionCache.GetClass());
	CSkirmishAIHandler::SerializeSkirmishAIHandler(s);
	s->SerializeObjectInstance(eoh, eoh->GetClass());
	std::unique_ptr<creg::IType> mapType = creg::DeduceType<decltype(CSplitLuaHandle::gameParams)>::Get();
	mapType->Serialize(s, &CSplitLuaHandle::gameParams);

	s->SerializeObjectInstance(CUnitDrawer::modelDrawerData->GetSavedData(), CUnitDrawer::modelDrawerData->GetSavedData()->GetClass());
	s->SerializeObjectInstance(groundDecals, groundDecals->GetClass());
}


class CLuaStateCollector
{
	CR_DECLARE_STRUCT(CLuaStateCollector)

public:
	CLuaStateCollector() = default;
	void Read(const CSplitLuaHandle* handle);
	void Write(CSplitLuaHandle* handle);

	bool valid;
	lua_State* L = nullptr;
	lua_State* L_GC = nullptr;
	std::vector<bool> watchUnitDefs;        // callin masks for Unit*Collision, UnitMoveFailed
	std::vector<bool> watchFeatureDefs;     // callin masks for UnitFeatureCollision
	std::vector<bool> watchProjectileDefs;  // callin masks for Projectile*
	std::vector<bool> watchExplosionDefs;   // callin masks for Explosion
	std::vector<bool> watchAllowTargetDefs; // callin masks for AllowWeapon*Target*
	decltype(CLuaHandle::delayedCallsByFrame) delayedCallsByFrame;

	void Serialize(creg::ISerializer* s);
};

CR_BIND(CLuaStateCollector, )
CR_REG_METADATA(CLuaStateCollector, (
	CR_MEMBER(valid),
	CR_IGNORED(L),
	CR_IGNORED(L_GC),
	CR_MEMBER(watchUnitDefs),
	CR_MEMBER(watchFeatureDefs),
	CR_MEMBER(watchProjectileDefs),
	CR_MEMBER(watchExplosionDefs),
	CR_MEMBER(watchAllowTargetDefs),
	CR_MEMBER(delayedCallsByFrame),
	CR_SERIALIZER(Serialize)
))

void CLuaStateCollector::Read(const CSplitLuaHandle* handle) {
	valid = (handle != nullptr) && handle->syncedLuaHandle.IsValid();
	if (!valid)
		return;

	L = handle->syncedLuaHandle.GetLuaState();
	L_GC = handle->syncedLuaHandle.GetLuaGCState();
	watchUnitDefs = handle->syncedLuaHandle.watchUnitDefs;
	watchFeatureDefs = handle->syncedLuaHandle.watchFeatureDefs;
	watchProjectileDefs = handle->syncedLuaHandle.watchProjectileDefs;
	watchExplosionDefs = handle->syncedLuaHandle.watchExplosionDefs;
	watchAllowTargetDefs = handle->syncedLuaHandle.watchAllowTargetDefs;

	/* This container only holds indexes to the Lua registry, which is
	 * saved alongside the rest of the Lua state since it's fundamentally
	 * just a regular Lua table. So just a shallow copy is sufficient. */
	delayedCallsByFrame = handle->syncedLuaHandle.delayedCallsByFrame;

	lua_gc(L_GC, LUA_GCCOLLECT, 0);
}

void CLuaStateCollector::Write(CSplitLuaHandle* handle) {
	if ((handle == nullptr) || !handle->syncedLuaHandle.IsValid() || !valid)
		return;

	handle->SwapSyncedHandle(L, L_GC);
	handle->syncedLuaHandle.watchUnitDefs = watchUnitDefs;
	handle->syncedLuaHandle.watchFeatureDefs = watchFeatureDefs;
	handle->syncedLuaHandle.watchProjectileDefs = watchProjectileDefs;
	handle->syncedLuaHandle.watchExplosionDefs = watchExplosionDefs;
	handle->syncedLuaHandle.watchAllowTargetDefs = watchAllowTargetDefs;
	handle->syncedLuaHandle.delayedCallsByFrame = delayedCallsByFrame;
}

void CLuaStateCollector::Serialize(creg::ISerializer* s) {
	if (!valid)
		return;

	creg::SerializeLuaState(s, &L);
	creg::SerializeLuaThread(s, &L_GC);
}

static void WriteString(std::ostream& s, const std::string& str)
{
	if (str.length() > MAX_STRING_SIZE)
		throw content_error("[creg::WriteString] string \"" + str + "\" too long");

	s.write(str.c_str(), str.length() + 1);
}

static void PrintSize(const char* txt, int size)
{
	if (size > (1024 * 1024 * 1024)) {
		LOG("%s %.1f GB", txt, size / (1024.0f * 1024 * 1024));
	} else if (size >  (1024 * 1024)) {
		LOG("%s %.1f MB", txt, size / (1024.0f * 1024));
	} else if (size > 1024) {
		LOG("%s %.1f KB", txt, size / (1024.0f));
	} else {
		LOG("%s %u B",    txt, size);
	}
}
#endif //USING_CREG

static void ReadString(std::istream& s, std::string& str)
{
	std::getline(s, str, '\0');
	if (!s || s.eof()) throw content_error("[creg::ReadString] incomplete save header");
	if (str.length() > MAX_STRING_SIZE)
		throw content_error("[creg::ReadString] string too long");
}


static void SaveLuaState(CSplitLuaHandle* handle, creg::COutputStreamSerializer& os, std::stringstream& oss)
{
	CLuaStateCollector lsc;
	lsc.Read(handle);
	os.SavePackage(&oss, &lsc, lsc.GetClass());
}


static void LoadLuaState(CSplitLuaHandle* handle, creg::CInputStreamSerializer& is, std::stringstream& iss)
{
	void* plsc;
	creg::Class* plsccls = nullptr;

	if ((handle != nullptr) && handle->syncedLuaHandle.IsValid())
		creg::CopyLuaContext(handle->syncedLuaHandle.GetLuaState());

	is.LoadPackage(&iss, plsc, plsccls);
	assert(plsc && plsccls == CLuaStateCollector::StaticClass());
	CLuaStateCollector* lsc = static_cast<CLuaStateCollector*>(plsc);

	lsc->Write(handle);

	spring::SafeDelete(lsc);
}


#ifdef USING_CREG
// Publish only a complete gzip. Stage optional interface files alongside it so a
// failed write (including a full disk at close) leaves the previous slot usable.
using SaveRequest = KT1::Core::Front::SaveRequest;
using KT1::Core::Front::SaveFolder;
static const SaveFolder::Time processStart = SaveFolder::Time::clock::now();
static bool WriteSave(const std::string& file, const std::string& data, const SaveRequest::Ptr& request)
{
	namespace fs = std::filesystem;
	const fs::path target(file);
	const fs::path work(file + ".saving");
	const fs::path archive = work / SaveFolder::GAME;
	struct Sidecar {
		fs::path path, temp, backup;
		const std::string* text;
		bool backed = false, installed = false;
	};
	Sidecar parts[] = {
		{SaveFolder::UiOf(target), work / SaveFolder::UI, work / SaveFolder::OLD_UI, request ? &request->ui : nullptr},
		{SaveFolder::MetaOf(target), work / SaveFolder::META, work / SaveFolder::OLD_META, request ? &request->note : nullptr},
	};
	std::error_code ec;
	if (!SaveFolder::Claim(work, target, processStart)) return false; // another writer
	const auto publish = [&]() {
		gzFile out = gzopen(archive.string().c_str(), "wb5");
		if (!out) return false;
		size_t pos = 0;
		while (pos < data.size()) {
			const int count = static_cast<int>(std::min<size_t>(data.size() - pos, 1u << 20));
			if (gzwrite(out, data.data() + pos, count) != count) break;
			pos += count;
		}
		if (gzclose(out) != Z_OK || pos != data.size()) return false;
		for (auto& part: parts) {
			if (!part.text || part.text->empty()) continue;
			std::ofstream stream(part.temp, std::ios::binary);
			stream << *part.text;
			stream.close();
			if (!stream) return false;
		}
		for (auto& part: parts) {
			if (!part.text || part.text->empty()) continue;
			if (fs::exists(part.path, ec)) {
				if (!fs::is_regular_file(part.path, ec)) return false;
				fs::rename(part.path, part.backup, ec);
				if (ec) return false;
				part.backed = true;
			} else if (ec) return false;
			fs::rename(part.temp, part.path, ec);
			if (ec) return false;
			part.installed = true;
		}
		fs::rename(archive, target, ec);
		return !ec;
	};
	const bool saved = publish();
	for (auto& part: parts) {
		if (!saved && part.installed) fs::remove(part.path, ec);
		if (part.backed) {
			if (saved) fs::remove(part.backup, ec);
			else fs::rename(part.backup, part.path, ec);
		}
		fs::remove(part.temp, ec);
	}
	if (!saved) fs::remove(archive, ec);
	fs::remove(work, ec); // only if empty, leave a backup if rollback failed
	return saved;
}
#endif

void CCregLoadSaveHandler::SaveGame(const std::string& path)
{
#ifdef USING_CREG
	LOG("[LSH::%s] saving game to \"%s\"", __func__, path.c_str());
	LOG("[SAVETERRAIN] saved f=%d derived=%08x", gs->frameNum, readMap->CalcDerivedChecksum()); // KT1: a load must make the same
	LOG("[SAVEORDER] saved f=%d cells=%08x", gs->frameNum, quadField.OrderDigest()); // KT1: the same
	KT1::SysHash::SaveHash(gs->frameNum, "saved"); // KT1: every part by itself (off unless SaveHashFrom > 0)

	const auto request = SaveRequest::Take(path);
	// NB: Selection leaves CObject reference as Unit's listener,
	//     But isn't serialized - leak on load.
	selectedUnitsHandler.ClearSelected();

	try {
		std::stringstream oss;

		// write our own header. SavePackage() will add its own
		// KT1: the sync version carries the whole-save format stamp (SaveFormat.h)
		using KT1::Core::Registry::SaveLayout;
		const bool full = SupComSaveState::FullState();
		const SupComSaveState::LayoutScope layout(full);
		const std::string sync = SpringVersion::GetSync() + KT1::Core::Registry::SaveFormatStamp(full ? SaveLayout::Full : SaveLayout::Stock);
		const std::string& gameArchive = gameSetup->modName;
		const char* seal = KT1::Core::Registry::RequiredPackageSaveSeal(gameArchive);
		WriteString(oss, seal != nullptr ? RequiredPackageSaveVersion(sync, seal, gameArchive, gameSetup->mapName) : sync);
		WriteString(oss, gameSetup->setupText);
		WriteString(oss, modName);
		WriteString(oss, mapName);


		{
			Sim::SaveComponents(oss);

			creg::COutputStreamSerializer os;

			// save lua state first as lua unit scripts depend on it
			const int luaStart = oss.tellp();
			SaveLuaState(luaGaia, os, oss);
			SaveLuaState(luaRules, os, oss);
			PrintSize("Lua", ((int)oss.tellp()) - luaStart);

			// save creg state
			const int gameStart = oss.tellp();
			CGameStateCollector gsc;
			os.SavePackage(&oss, &gsc, gsc.GetClass());
			PrintSize("Game", ((int)oss.tellp()) - gameStart);

			// supcom hook (SaveGameFullState): the synced path state, the smooth mesh and the running craters (Q69)
			if (SupComSaveState::FullState()) {
			// supcom: the synced path state, after the units it refers to (Q69)
			const int pathStart = oss.tellp();
			pathManager->SaveState(oss);
			PrintSize("Paths", ((int)oss.tellp()) - pathStart);

			// supcom: the smooth mesh and the craters still being dug; both follow the heights over many frames
			const int terrainStart = oss.tellp();
			smoothGround.SaveState(oss);
			mapDamage->SaveState(oss);
			PrintSize("Terrain", ((int)oss.tellp()) - terrainStart);

			// supcom: the intel index and the intel facts pass (synced Lua's engine state, int_coverage); the saved Lua
			// remembers it set them up, so without them every frame after a load stops the synced GameFrame (H06 bug)
			const int intelStart = oss.tellp();
			SupComIntIndex::SaveState(oss);
			SupComIntFacts::SaveState(oss);
			SupComTargeting::SaveState(oss);   // the targeting step: set up once by cmb_targeting or KT1 Targeting (H06)
			PrintSize("Intel", ((int)oss.tellp()) - intelStart);
			}

			const int kt1Start = oss.tellp();
			KT1::Registry::SaveState(oss); // KT1 hook: save state (LUA-FREE H06), before the AI data LoadAIData reads
			PrintSize("KT1", ((int)oss.tellp()) - kt1Start);


			// save AI state
			const int aiStart = oss.tellp();

			for (const auto& ai: skirmishAIHandler.GetAllSkirmishAIs()) {
				std::stringstream aiData;
				eoh->Save(&aiData, ai.first);

				std::uint64_t aiSize = aiData.tellp();
				creg::WriteUInt(&oss, aiSize);
				if (aiSize > 0)
					oss << aiData.rdbuf();
			}
			PrintSize("AIs", ((int)oss.tellp()) - aiStart);
		}

		if (!oss.good()) throw content_error("Failed to serialize game");
		const auto file = dataDirsAccess.LocateFile(path, FileQueryFlags::WRITE);
		if (file.empty()) throw content_error("No writable save location");
		auto write = [file, request, data = std::move(oss).str()] {
			bool saved = false;
			try {
				saved = WriteSave(file, data, request);
			} catch (...) {
				// Never leave the interface waiting on a failed worker.
			}
			if (request) request->status = saved ? SaveRequest::Status::Saved : SaveRequest::Status::Failed;
			if (saved) {
				LOG("[LSH::SaveGame] saved game to file \"%s\"", file.c_str());
			} else {
				LOG_L(L_ERROR, "[LSH::SaveGame] failed writing save \"%s\"", file.c_str());
			}
		};
		ThreadPool::AddExtJob(std::async(std::launch::async, std::move(write)));
		return;
	} catch (const content_error& ex) {
		LOG_L(L_ERROR, "[LSH::%s] content error \"%s\"", __func__, ex.what());
	} catch (const std::exception& ex) {
		LOG_L(L_ERROR, "[LSH::%s] exception \"%s\"", __func__, ex.what());
	} catch (const char*& exStr) {
		LOG_L(L_ERROR, "[LSH::%s] cstr error \"%s\"", __func__, exStr);
	} catch (const std::string& str) {
		LOG_L(L_ERROR, "[LSH::%s] str error \"%s\"", __func__, str.c_str());
	} catch (...) {
		LOG_L(L_ERROR, "[LSH::%s] unknown error", __func__);
	}
	if (request) request->status = SaveRequest::Status::Failed;
#else //USING_CREG
	LOG_L(L_ERROR, "[LSH::%s] creg is disabled", __func__);
#endif //USING_CREG
}

/// loads the data (map&mod-name,setup-script) needed by PreGame
bool CCregLoadSaveHandler::LoadGameStartInfo(const std::string& path, const CGameSetup* demoSetup)
{
	loadedPath = dataDirsAccess.LocateFile(FindSaveFile(path));
	CGZFileHandler saveFile(loadedPath, SPRING_VFS_RAW_FIRST);

	std::stringbuf* sbuf = iss.rdbuf();
	std::string saveVersion;

	char buf[4096];
	int len;
	while ((len = saveFile.Read(buf, sizeof(buf))) > 0)
		sbuf->sputn(buf, len);

	ReadString(iss, saveVersion);

	// KT1: an older (pre zero-Lua) or newer save format is refused with a readable message, even with LoadBadSaves
	if (const std::string refusal = KT1::Core::Registry::SaveFormatRefusal(saveVersion); !refusal.empty()) {
		LOG_L(L_ERROR, "[LSH::%s] file \"%s\": %s", __func__, path.c_str(), refusal.c_str());
		throw content_error(refusal);
	}
	if (const std::string refusal = KT1::Core::Registry::SaveRateRefusal(saveVersion, SpringVersion::GetSync()); !refusal.empty()) {
		LOG_L(L_ERROR, "[LSH::%s] file \"%s\": %s", __func__, path.c_str(), refusal.c_str());
		throw content_error(refusal);
	}

	const auto layout = KT1::Core::Registry::SaveLayoutOf(saveVersion);
	fullState = KT1::Core::Registry::LoadFullState(layout, SupComSaveState::FullState());
	const std::string syncVersion = SpringVersion::GetSync() + KT1::Core::Registry::SaveFormatStamp(layout);

	// Read the exact archive names PreGame will use, from the saved script.
	// Older saves wrote the map into both auxiliary fields. The script remains authoritative.
	ReadString(iss, scriptText);
	ReadString(iss, modName);
	ReadString(iss, mapName);
	TdfParser script(scriptText.c_str(), scriptText.size());
	// Use the same archive aliases as a normal game start.
	const std::string savedGame = CGameSetup::ResolveModName(script.SGetValueDef("", "GAME\\GameType"));
	const std::string savedMap = script.SGetValueDef("", "GAME\\MapName");
	if (demoSetup != nullptr && (savedGame.empty() || savedMap.empty() || savedGame != demoSetup->modName
			|| archiveScanner->MapHumanNameFromArchive(savedMap) != archiveScanner->MapHumanNameFromArchive(demoSetup->mapName))) {
		throw content_error("[LSH] Resumed demo game or map does not match its save.");
	}
	const char* seal = KT1::Core::Registry::RequiredPackageSaveSeal(savedGame);
	const bool hasSeal = KT1::Core::Registry::HasRequiredPackageSaveSeal(saveVersion);
	if (seal != nullptr || hasSeal) {
		// A bad identity must never reach CREG, even if LoadBadSaves is enabled.
		if (seal == nullptr || !hasSeal || saveVersion != RequiredPackageSaveVersion(
				syncVersion, seal, savedGame, savedMap)) {
			if (KT1::Core::Registry::RequiresUnitCap(savedGame))
				throw content_error("[LSH] Required-UnitCap save engine, game or map identity does not match.");
			throw content_error("[LSH] Required-MatchOptions save engine, game or map identity does not match.");
		}
	} else if (saveVersion != syncVersion) {
		LOG_L(L_WARNING, "[LSH::%s][release=%d] file \"%s\" saved by engine version \"%s\" incompatible with \"%s\"", __func__, SpringVersion::IsRelease(), path.c_str(), saveVersion.c_str(), syncVersion.c_str());
	}

	CGameSetup::LoadSavedScript(path, scriptText);
	return seal != nullptr || saveVersion == syncVersion;
}

/// this should be called on frame 0 when the game has started
void CCregLoadSaveHandler::LoadGame()
{
#ifdef USING_CREG
	ENTER_SYNCED_CODE();
	{
		const SupComSaveState::LayoutScope layout(fullState);
		Sim::LoadComponents(iss);

		creg::CInputStreamSerializer inputStream;

		// load lua state first, as lua unit scripts depend on it
		LoadLuaState(luaGaia, inputStream, iss);
		LoadLuaState(luaRules, inputStream, iss);

		// load creg state
		void* pGSC = nullptr;
		creg::Class* gsccls = nullptr;

		inputStream.LoadPackage(&iss, pGSC, gsccls);
		assert(pGSC && gsccls == CGameStateCollector::StaticClass());

		// the only job of gsc is to collect gamestate data
		CGameStateCollector* gsc = static_cast<CGameStateCollector*>(pGSC);
		spring::SafeDelete(gsc);

		// supcom hook (SaveGameFullState): path state, smooth mesh, craters, LOS rebuild (Q69, Q73)
		if (SupComSaveState::FullState()) {
		// supcom: the synced path state; units are loaded, so its unit ids resolve (Q69)
		pathManager->LoadState(iss);

		// supcom: the smooth mesh and the craters still being dug; after the creg post-loads, whose full terrain
		// recalculation (CReadMap::PostLoad) queues the whole smooth mesh again
		smoothGround.LoadState(iss);
		mapDamage->LoadState(iss);

		// supcom: the intel index and the intel facts pass, as saved (see SaveGame)
		SupComIntIndex::LoadState(iss);
		SupComIntFacts::LoadState(iss);
		SupComTargeting::LoadState(iss);   // the targeting step, as saved

		// supcom: the LOS maps are not saved (CLosHandler: the LOS types repopulate from the units), and they would
		// repopulate only in the first frame's LOS update, after that frame's synced Lua has run, so Lua saw no line of
		// sight for one frame (a gun dropped its held target as unseen, Q73). Rebuilt now from the loaded units, as the
		// saving run's maps were at the end of the saved frame (the LOS update runs after all movement).
		losHandler->Update();

		}

		// 01-039: both layouts restore live effects through CREG, with
		// createMe already false. Register them with the drawers once.
		projectileHandler.RenderLoadedProjectiles();

		KT1::Registry::LoadState(iss); // KT1 hook: load state (LUA-FREE H06), after every rule's Start (Game.cpp Setup)
		LOG("[SAVETERRAIN] loaded f=%d derived=%08x", gs->frameNum, readMap->CalcDerivedChecksum());
		LOG("[SAVEORDER] loaded f=%d cells=%08x", gs->frameNum, quadField.OrderDigest()); // KT1: the same
		KT1::SysHash::SaveHash(gs->frameNum, "loaded");
	}

	LEAVE_SYNCED_CODE();
#else //USING_CREG
	LOG_L(L_ERROR, "Load failed: creg is disabled");
#endif //USING_CREG
}

/// this should be called on frame 0 when the game has started
void CCregLoadSaveHandler::LoadAIData()
{
#ifdef USING_CREG
	ENTER_SYNCED_CODE();

	// load ai state
	for (const auto& ai: skirmishAIHandler.GetAllSkirmishAIs()) {
		std::uint64_t aiSize;
		creg::ReadUInt(&iss, &aiSize);

		std::vector<char> buffer(aiSize);
		std::stringstream aiData;
		iss.read(buffer.data(), buffer.size());
		aiData.write(buffer.data(), buffer.size());

		eoh->Load(&aiData, ai.first);
	}

	// cleanup
	iss.str("");

	LEAVE_SYNCED_CODE();
#else //USING_CREG
	LOG_L(L_ERROR, "Load failed: creg is disabled");
#endif //USING_CREG
}

void CCregLoadSaveHandler::PostLoad()
{
#ifdef USING_CREG
	ENTER_SYNCED_CODE();

	// keep the pause set in CGameServer::PostLoad
	gs->paused = true;
	game->paused = true;

	if (gameServer != nullptr) {
		gameServer->isPaused = true;
		gameServer->syncErrorFrame = 0;
	}

	{
		auto lock = CLoadLock::GetUniqueLock();
		eventHandler.GameLoaded();
	}

	LEAVE_SYNCED_CODE();
#endif //USING_CREG
}
