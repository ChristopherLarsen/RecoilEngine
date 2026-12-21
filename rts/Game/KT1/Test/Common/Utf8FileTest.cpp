/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000195: a file in a folder with a non-ASCII name is written and read back by its UTF-8 path.
#include "../KT1Test.h"
#include "Game/KT1/Core/Common/Utf8File.h"

#include <chrono>
#include <filesystem>

namespace {
namespace fs = std::filesystem;
namespace U = KT1::Core::Utf8File;

// a fresh folder named with a-ring, e-acute and a snowman, removed when it goes out of scope
struct Folder {
	fs::path dir;
	Folder() {
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		const std::string name = "kt1-utf8-\xC3\xA5\xC3\xA9\xE2\x98\x83-" + std::to_string(stamp);
		dir = fs::temp_directory_path() / U::Path(name);
		fs::create_directories(dir);
	}
	~Folder() {
		std::error_code ec;
		fs::remove_all(dir, ec);
	}
	// the folder's path as the engine holds it: UTF-8 bytes in a std::string, with a file name appended
	std::string In(const std::string& file) const {
		const auto u8 = dir.u8string();
		return std::string(u8.begin(), u8.end()) + "/" + file;
	}
};
} // namespace

KT1_CASE("UTF8FILE-ROUNDTRIP", "text written to a non-ASCII folder is read back unchanged") {
	Folder folder;
	const std::string path = folder.In("kardashev_keys.lua");
	const std::string text = "return {\n\t[\"a\"] = \"b\",\r\n}\n";
	KT1_CHECK(U::WriteAll(path, text));
	std::string back;
	KT1_CHECK(U::ReadAll(path, back));
	KT1_CHECK_EQ(back, text);
}

KT1_CASE("UTF8FILE-OVERWRITE-APPEND", "WriteAll replaces the file, OpenWrite without truncate appends") {
	Folder folder;
	const std::string path = folder.In("replay_marks.txt");
	KT1_CHECK(U::WriteAll(path, "first line that is long\n"));
	KT1_CHECK(U::WriteAll(path, "short\n"));
	std::string back;
	KT1_CHECK(U::ReadAll(path, back));
	KT1_CHECK_EQ(back, std::string("short\n"));
	std::ofstream out;
	KT1_CHECK(U::OpenWrite(out, path, false));
	out << "more\n";
	out.close();
	KT1_CHECK(U::ReadAll(path, back));
	KT1_CHECK_EQ(back, std::string("short\nmore\n"));
}

KT1_CASE("UTF8FILE-FAILURE", "a missing folder or file reports false and creates nothing") {
	Folder folder;
	const std::string missing = folder.In("no-such-folder/file.txt");
	KT1_CHECK(!U::WriteAll(missing, "x"));
	std::string text = "keep";
	KT1_CHECK(!U::ReadAll(folder.In("absent.txt"), text));
	std::ifstream in;
	KT1_CHECK(!U::OpenRead(in, folder.In("absent.txt")));
	KT1_CHECK(!fs::exists(folder.dir / "no-such-folder"));
}

KT1_CASE("UTF8FILE-PATH-BYTES", "an ASCII path is unchanged and a UTF-8 path round-trips to the same bytes") {
	KT1_CHECK(U::Path("LuaUI/Config/kardashev_keys.lua") == fs::path("LuaUI/Config/kardashev_keys.lua"));
	const std::string utf8 = "dir-\xC3\xA5\xC3\xA9/f.txt";
	const auto u8 = U::Path(utf8).u8string();
	KT1_CHECK_EQ(std::string(u8.begin(), u8.end()), utf8);
}
