/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_UNITSYNC_DEFS_ARCHIVE_H
#define KT1_UNITSYNC_DEFS_ARCHIVE_H

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nowide/cstdlib.hpp>

#include "Game/KT1/Data/DefsBake.h"
#include "Game/KT1/Data/Json.h"
#include "Lua/LuaParser.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"
#include "System/Sync/SHA512.hpp"
#include "lib/lua/include/LuaInclude.h"

namespace KT1::UnitsyncDefs {

inline constexpr char GAME[] = "Kardashev Type One 0.2.0";
inline constexpr char SOURCE[] = "gamedata/defs.lua";
inline constexpr char MARKER[] = "gamedata/kt1/unitsync-defs-v1.txt";
inline constexpr char PAYLOAD[] = "gamedata/baked/unitsync-defs-v1.json";

struct ArchivePin {
	std::string_view archiveName;
	std::string_view relativePath;
	std::uintmax_t bytes;
	std::string_view fingerprint;
};

struct ProfilePin {
	std::string_view profile;
	std::span<const ArchivePin> archives; // scanner traversal order, primary first
};

#if __has_include("KT1UnitsyncDefsPrivatePins.generated.h")
#include "KT1UnitsyncDefsPrivatePins.generated.h"
#else
inline constexpr std::array<ProfilePin, 0> PROFILES{};
#endif

static struct {
	CVFSHandler* handler = nullptr;
	std::filesystem::path proofRoot;
} primaryMount;

static void ForgetMount()
{
	primaryMount.handler = nullptr;
	primaryMount.proofRoot.clear();
}

static void RememberMount(std::filesystem::path proofRoot)
{
	primaryMount.proofRoot = std::move(proofRoot);
	primaryMount.handler = vfsHandler;
}

static bool HasNominatedMount()
{
	return primaryMount.handler != nullptr && primaryMount.handler == vfsHandler;
}

static bool CanSelectPrimary(std::string_view requested)
{
	if (PROFILES.empty() || requested != GAME)
		return false;

	try {
		// ReserveArchives mounts the universal base before the caller can select a game.
		// Admission still checks the exact physical archives after AddArchiveWithDeps.
		const auto mounted = vfsHandler->GetAllArchiveNames();
		return mounted.empty() || (mounted.size() == 1 && mounted.front() == CArchiveScanner::GetSpringBaseContentName());
	} catch (const std::exception&) {
		return false;
	}
}

static const char* SelectedProfile(const ProfilePin* pin) { return pin == nullptr ? "" : pin->profile.data(); }

static bool PrimaryOwns(const char* member)
{
	return vfsHandler->FileExistsInArchive(member, GAME, CVFSHandler::Section::Mod) &&
		CFileHandler::GetArchiveContainingFile(member, SPRING_VFS_MOD) == GAME;
}

static bool ReadPrimary(const char* member, std::string& text)
{
	std::vector<std::uint8_t> bytes;
	if (!PrimaryOwns(member) || vfsHandler->LoadFile(member, bytes, CVFSHandler::Section::Mod) != 1)
		return false;

	text.assign(bytes.begin(), bytes.end());
	return true;
}

static bool MatchesPhysicalArchive(const ArchivePin& pin, const std::filesystem::path& proofRoot)
{
	namespace fs = std::filesystem;

	const std::string name(pin.archiveName);
	const std::string filename = archiveScanner->ArchiveFromName(name);
	if (!vfsHandler->HasArchive(name))
		return false;

	const std::string directory = archiveScanner->GetArchivePath(filename);
	if (directory.empty())
		return false;

	const auto path = fs::u8path(directory) / fs::u8path(filename);
	const auto expected = proofRoot / fs::path(pin.relativePath);
	std::error_code error;
	if (path != expected || fs::canonical(path, error) != expected || error ||
		fs::file_size(path, error) != pin.bytes || error)
		return false;

	// Fixed-size ordered blocks use the engine's existing SHA-512 and bound the read buffer.
	constexpr std::size_t blockSize = 1024 * 1024;
	constexpr char domain[] = "KT1_UNITSYNC_ARCHIVE_SHA512_BLOCKS_V1";
	std::vector<std::uint8_t> framing(domain, domain + sizeof(domain)); // includes the terminating NUL
	std::vector<std::uint8_t> block(blockSize);
	std::ifstream stream(path, std::ios::binary);
	std::uintmax_t consumed = 0;

	while (stream.read(reinterpret_cast<char*>(block.data()), block.size()) || stream.gcount() > 0) {
		const auto size = static_cast<std::size_t>(stream.gcount());
		if (size > pin.bytes - consumed)
			return false;
		consumed += size;
		sha512::raw_digest digest;
		sha512::calc_digest(block.data(), size, digest.data());
		framing.insert(framing.end(), digest.begin(), digest.end());
	}

	if (stream.bad() || !stream.eof() || consumed != pin.bytes)
		return false;

	sha512::raw_digest digest;
	sha512::calc_digest(framing, digest);
	return sha512::dump_digest(digest) == pin.fingerprint;
}

static bool MatchesMountedClosure(const ProfilePin& profile, const std::filesystem::path& proofRoot)
{
	const auto expected = archiveScanner->GetAllArchivesUsedBy(GAME);
	auto mounted = vfsHandler->GetAllArchiveNames();
	if (expected.size() != profile.archives.size() || expected.size() != mounted.size())
		return false;

	for (std::size_t i = 0; i < expected.size(); ++i) {
		if (expected[i] != profile.archives[i].archiveName)
			return false;
	}

	auto expectedSet = expected;
	std::sort(expectedSet.begin(), expectedSet.end());
	std::sort(mounted.begin(), mounted.end());
	return expectedSet == mounted && std::all_of(profile.archives.begin(), profile.archives.end(), [&](const ArchivePin& pin) {
		return MatchesPhysicalArchive(pin, proofRoot);
	});
}

static const ProfilePin* FindProfile(const std::filesystem::path& proofRoot)
{
	if (PROFILES.empty() || !HasNominatedMount() || proofRoot.empty() || proofRoot != primaryMount.proofRoot)
		return nullptr;

	const char* force = nowide::getenv("KT1_UNITSYNC_DEFS_FORCE_LUA");
	if (force != nullptr && std::strcmp(force, "1") == 0)
		return nullptr;

	if (!PrimaryOwns(MARKER) || !PrimaryOwns(PAYLOAD))
		return nullptr;

	const auto primary = archiveScanner->GetPrimaryMods();
	const auto namedGame = [](const CArchiveScanner::ArchiveData& game) { return game.GetNameVersioned() == GAME; };
	if (std::count_if(primary.begin(), primary.end(), namedGame) != 1 ||
		CFileHandler::GetArchiveContainingFile(SOURCE, SPRING_VFS_MOD_BASE) != CArchiveScanner::GetSpringBaseContentName())
		return nullptr;

	for (const ProfilePin& profile: PROFILES) {
		if (!MatchesMountedClosure(profile, proofRoot))
			continue;

		std::string marker;
		if (ReadPrimary(MARKER, marker) && marker == "KT1-UNITSYNC-DEFS-V1 " + std::string(profile.profile) + "\n")
			return &profile;
	}
	return nullptr;
}

static bool HasDefsSections(const Data::Node& root)
{
	constexpr std::array<std::string_view, 5> sections{"armordefs", "featuredefs", "movedefs", "unitdefs", "weapondefs"};
	return root.items.size() == sections.size() && std::all_of(sections.begin(), sections.end(), [&](std::string_view name) {
		const auto* section = root.Find(name);
		return section != nullptr && !section->items.empty() &&
			(section->kind == Data::Node::Kind::Object || section->kind == Data::Node::Kind::List);
	});
}

static int LoadRoot(lua_State* L, const std::string& indexFile, const std::string& parserFile,
                    const std::string& modes, std::string& usedFile, std::string& error)
{
	if (indexFile != PAYLOAD || parserFile != SOURCE || modes != SPRING_VFS_MOD_BASE)
		return 0;

	const int top = lua_gettop(L);
	const char* failure = "exception";
	try {
		std::string bytes;
		Data::Node root;
		if (!ReadPrimary(PAYLOAD, bytes))
			failure = "selected primary read";
		else if (!Data::ReadObject(bytes, root, error) || !HasDefsSections(root))
			failure = "typed root decoding";
		else if (!lua_checkstack(L, 2 * (64 + 2)))
			failure = "Lua stack reservation";
		else if (!Data::PushBakedTable(L, root, error))
			failure = "typed root construction";
		else {
			usedFile = PAYLOAD;
			LOG("[KT1-UNITSYNC-DEFS-LOADER] loaded=%s", PAYLOAD);
			return 1;
		}
	} catch (const std::exception&) {
		// Restore the entry stack after ordinary loader errors and C++ exceptions.
	}

	lua_settop(L, top);
	usedFile.clear();
	error.clear();
	LOG_L(L_WARNING, "[KT1-UNITSYNC-DEFS-LOADER] fallback=%s", failure);
	return 0;
}

static const ProfilePin* PrepareParser(LuaParser& parser, const std::filesystem::path& proofRoot)
{
	// The other Unitsync parsers have no baked index, and the game installs hooks in its own binary.
	if ((LuaParser::bakedHooks.load != nullptr && LuaParser::bakedHooks.load != LoadRoot) ||
		LuaParser::bakedHooks.dump != nullptr)
		return nullptr;

	try {
		const ProfilePin* profile = FindProfile(proofRoot);
		if (profile != nullptr) {
			parser.SetBakedIndex(PAYLOAD);
			LuaParser::bakedHooks.load = LoadRoot;
		}
		return profile;
	} catch (const std::exception&) {
		return nullptr;
	}
}

} // namespace KT1::UnitsyncDefs
#endif
