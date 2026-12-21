/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: Utf8File - opens files by a UTF-8 path (DS-000195).
// Why: engine paths are UTF-8 (nowide::args, DataDirsAccess). On Windows a narrow std::ofstream, std::ifstream or
//   std::fopen reads its path as the ANSI code page, so a write folder with a non-ASCII name fails to open, silently.
//   A std::filesystem::path built from char8_t is read as UTF-8 and opened wide. On other platforms it is the same bytes.
// Use Utf8File::Path for any std::string path from the engine that goes to a stream or std::filesystem.
// No engine include, standard library only.

#ifndef KT1_CORE_COMMON_UTF8FILE_H
#define KT1_CORE_COMMON_UTF8FILE_H

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace KT1::Core::Utf8File {

inline std::filesystem::path Path(const std::string& utf8) {
	return std::filesystem::path(reinterpret_cast<const char8_t*>(utf8.c_str()));
}

// opens for writing, binary; false when the file cannot be opened (the caller logs it)
inline bool OpenWrite(std::ofstream& out, const std::string& utf8, bool truncate = true) {
	out.open(Path(utf8), std::ios::binary | (truncate ? std::ios::trunc : std::ios::app));
	return out.is_open();
}

// opens for reading, binary; false when it does not exist or cannot be opened
inline bool OpenRead(std::ifstream& in, const std::string& utf8) {
	in.open(Path(utf8), std::ios::binary);
	return in.is_open();
}

// writes the whole text; false when it could not be opened or written completely
inline bool WriteAll(const std::string& utf8, const std::string& text) {
	std::ofstream out;
	if (!OpenWrite(out, utf8)) return false;
	out.write(text.data(), static_cast<std::streamsize>(text.size()));
	out.flush();
	return static_cast<bool>(out);
}

// reads the whole file into text; false when it could not be opened
inline bool ReadAll(const std::string& utf8, std::string& text) {
	std::ifstream in;
	if (!OpenRead(in, utf8)) return false;
	text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return true;
}

} // namespace KT1::Core::Utf8File

#endif
