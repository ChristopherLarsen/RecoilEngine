/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the work folder "<save>.saving" a save is written in before it takes its place (CregLoadSaveHandler WriteSave).
// Why: the folder also keeps two writers of one name apart. A game that ended in the middle of a write left it behind, and every
// later save of that name was refused (save-leftover). A folder older than this game's start belongs to a game that is gone.
// No engine include, standard library only.

#ifndef KT1_CORE_FRONT_SAVEFOLDER_H
#define KT1_CORE_FRONT_SAVEFOLDER_H

#include <filesystem>
#include <initializer_list>
#include <system_error>
#include <utility>

namespace KT1::Core::Front {

struct SaveFolder {
	static constexpr const char* GAME = "game";                               // the compressed game, until it takes the save's name
	static constexpr const char* UI = "ui", * META = "meta";                  // the new interface files
	static constexpr const char* OLD_UI = "old-ui", * OLD_META = "old-meta";  // those of the save it replaces

	using Time = std::filesystem::file_time_type;
	static std::filesystem::path UiOf(std::filesystem::path save) { return save.replace_extension(".ui.lua"); }
	static std::filesystem::path MetaOf(std::filesystem::path save) { return save.replace_extension(".meta.lua"); }

	// makes `work` for a save to `save`; false: another writer is at it, or the folder cannot be made
	static bool Claim(const std::filesystem::path& work, const std::filesystem::path& save, Time gameStart) {
		std::error_code ec;
		if (std::filesystem::create_directory(work, ec)) return true;
		if (ec || !std::filesystem::is_directory(work, ec)) return false;
		const auto last = std::filesystem::last_write_time(work, ec);
		if (ec || last >= gameStart) return false;   // written since this game began: its writer may be alive
		return Clear(work, save) && std::filesystem::create_directory(work, ec);
	}

private:
	// The old save's interface files go back when the write ended before the new game took its place. Only the files a save makes are
	// removed: a folder with anything else in it stays, and the save is refused as before.
	static bool Clear(const std::filesystem::path& work, const std::filesystem::path& save) {
		namespace fs = std::filesystem;
		std::error_code ec;
		const bool unfinished = fs::exists(work / GAME, ec);
		for (const auto& [old, place]: {std::pair{work / OLD_UI, UiOf(save)}, std::pair{work / OLD_META, MetaOf(save)}}) {
			if (!fs::exists(old, ec)) continue;
			if (unfinished || !fs::exists(place, ec)) {
				fs::rename(old, place, ec);
				if (ec) return false;
			}
		}
		for (const char* name: {GAME, UI, META, OLD_UI, OLD_META}) fs::remove(work / name, ec);
		return fs::remove(work, ec);
	}
};

} // namespace KT1::Core::Front

#endif
