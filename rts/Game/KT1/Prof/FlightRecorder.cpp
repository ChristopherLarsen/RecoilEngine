/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 flight recorder: see FlightHooks.h. Two files a run. Start time and process number are in the name, so no later run writes
// over them:
//   game-<YYYYMMDD-HHMMSS>-<pid>.stages.txt    one line before each stage begins, and one line a second
//   game-<YYYYMMDD-HHMMSS>-<pid>.infolog.txt   from level 2: every infolog line. The infolog itself stays as it is
// Folder: the one the environment variable KT1_CRASH_DIR names; else crash-recorder/ beside the engine builds, where the PC's own
// recorder keeps its files, if it exists (this build's real folder, whatever link it was started through); else crash-recorder/ beside the infolog.
// Every line is put through to the drive, not only to the system: a plain flush does not survive a power cut.
// That takes about 20 ms on a common drive, so only a stage waits for it, and takes all lines before it along. Infolog lines are
// written by the recorder's own thread, all that came during one write in the next: a power cut costs the last few hundredths of a second.
// Lines begin with the local time, as those of the PC's own recorder (game-build tools/launch/pc_recorder.py): 2026-12-31 12:19:21.123.

#include "FlightRecorder.h"
#include "FlightHooks.h"

#include "Game/KT1/Core/Flight/FlightLog.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/Log/Backend.h"
#include "System/Log/FramePrefixer.h"
#include "System/Log/ILog.h"
#include "System/LogOutput.h"
#include "System/Platform/Misc.h"
#include "System/Platform/Threading.h"
#include "System/Threading/ThreadPool.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

#ifdef _WIN32
#include "System/Platform/Win/win32.h"
#include <nowide/convert.hpp>
#include <nowide/cstdlib.hpp>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

CONFIG(int, KT1FlightRecorder).defaultValue(0).minimumValue(0).maximumValue(3).description("KT1: for test runs, what the engine does goes line by line through to the drive, so that it survives a power cut. 1: a line before each stage and one a second; 2: also every infolog line, in a second file; 3: also the graphics driver's messages. 0: off.");

namespace KT1::Flight {

namespace {

namespace CF = KT1::Core::Flight;

constexpr const char* NAMES[CF::FILES] = {".stages.txt", ".infolog.txt"};
constexpr float US_PER_MS = 1000.0f;

#ifdef _WIN32
class Files final : public CF::Drive {
public:
	bool Open(CF::File file, const std::string& path) {
		Close(file);
		handles[file] = CreateFileW(nowide::widen(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		return handles[file] != INVALID_HANDLE_VALUE;
	}
	~Files() override {
		for (int f = 0; f < CF::FILES; ++f) Close(static_cast<CF::File>(f));
	}
	void Write(CF::File file, const std::string& text) override {
		DWORD done = 0;
		if (handles[file] != INVALID_HANDLE_VALUE) WriteFile(handles[file], text.data(), static_cast<DWORD>(text.size()), &done, nullptr);
	}
	void Through(CF::File file) override {
		if (handles[file] != INVALID_HANDLE_VALUE) FlushFileBuffers(handles[file]);
	}

private:
	void Close(CF::File file) {
		if (handles[file] != INVALID_HANDLE_VALUE) CloseHandle(handles[file]);
		handles[file] = INVALID_HANDLE_VALUE;
	}

	HANDLE handles[CF::FILES] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
};

unsigned long ProcessNumber() { return GetCurrentProcessId(); }

// a worktree's engine folder is a link (junction) to the main one, and the standard library does not look behind junctions
std::filesystem::path RealPath(const std::string& path) {
	const HANDLE h = CreateFileW(nowide::widen(path).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return {};
	std::wstring real(32768, L'\0');                         // DESIGN: the longest path Windows has
	const DWORD length = GetFinalPathNameByHandleW(h, real.data(), static_cast<DWORD>(real.size()), FILE_NAME_NORMALIZED);
	CloseHandle(h);
	if (length >= real.size()) return {};
	real.resize(length);
	if (real.starts_with(L"\\\\?\\") && !real.starts_with(L"\\\\?\\UNC\\")) real.erase(0, 4);
	return real;
}

std::string AskedFolder() {
	const char* dir = nowide::getenv("KT1_CRASH_DIR");
	return dir != nullptr ? dir : "";
}
#else
class Files final : public CF::Drive {
public:
	bool Open(CF::File file, const std::string& path) {
		Close(file);
		handles[file] = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
		return handles[file] >= 0;
	}
	~Files() override {
		for (int f = 0; f < CF::FILES; ++f) Close(static_cast<CF::File>(f));
	}
	void Write(CF::File file, const std::string& text) override {
		if (handles[file] >= 0) [[maybe_unused]] const auto done = write(handles[file], text.data(), text.size());
	}
	void Through(CF::File file) override {
		if (handles[file] < 0) return;
#ifdef F_FULLFSYNC
		if (fcntl(handles[file], F_FULLFSYNC) == 0) return;    // macOS: fsync alone stops at the drive's own memory
#endif
		fsync(handles[file]);
	}

private:
	void Close(CF::File file) {
		if (handles[file] >= 0) close(handles[file]);
		handles[file] = -1;
	}

	int handles[CF::FILES] = {-1, -1};
};

unsigned long ProcessNumber() { return static_cast<unsigned long>(getpid()); }

std::filesystem::path RealPath(const std::string& path) {
	std::error_code failed;
	return std::filesystem::canonical(path, failed);
}

std::string AskedFolder() {
	const char* dir = std::getenv("KT1_CRASH_DIR");
	return dir != nullptr ? dir : "";
}
#endif

// <engines>/<this build>/spring.exe -> <engines>/crash-recorder, "" when there is none
std::string CommonFolder() {
	std::error_code failed;
	const std::filesystem::path real = RealPath(Platform::GetProcessExecutableFile());
	const std::filesystem::path folder = real.parent_path().parent_path() / "crash-recorder";
	if (real.empty() || !std::filesystem::is_directory(folder, failed)) return "";
	const std::u8string text = folder.u8string();
	return {text.begin(), text.end()};
}

CF::FlightLog* book = nullptr;                               // never deleted: a thread may still log as the process ends
CF::FlightLog::Clock::time_point began;

// the main and the loading thread may wait for the drive; workers and all others may not
bool MayWait() { return ThreadPool::GetThreadNum() == 0 && (Threading::IsMainThread() || Threading::IsGameLoadThread()); }

std::string ThreadName() {
	if (const int worker = ThreadPool::GetThreadNum(); worker != 0) return "worker" + std::to_string(worker);
	if (Threading::IsMainThread()) return "main";
	return Threading::IsGameLoadThread() ? "load" : "other";
}

std::string LocalTime(std::chrono::system_clock::time_point at, const char* format) {
	const std::time_t seconds = std::chrono::system_clock::to_time_t(at);
	std::tm local{};
#ifdef _WIN32
	localtime_s(&local, &seconds);
#else
	localtime_r(&seconds, &local);
#endif
	char text[32] = {};
	std::strftime(text, sizeof(text), format, &local);
	return text;
}

std::string Stamp(const std::string& thread) {
	using namespace std::chrono;
	const auto now = floor<milliseconds>(system_clock::now());
	const auto ms = now.time_since_epoch().count() % 1000;
	char text[128];
	const long long since = duration_cast<milliseconds>(CF::FlightLog::Clock::now() - began).count();
	std::snprintf(text, sizeof(text), "%s.%03d +%07lld ms [%s] ", LocalTime(floor<seconds>(now), "%Y-%m-%d %H:%M:%S").c_str(), static_cast<int>(ms), since, thread.c_str());
	return text;
}

void OnStage(const char* kind, const char* what, int number, bool wait) {
	std::string stage = kind;
	if (*what != 0) stage += std::string(": ") + what;
	if (number != NO_NUMBER) stage += " " + std::to_string(number);
	const auto [name, line] = book->Seen(stage);
	lastBegun.store(name, std::memory_order_relaxed);
	if (line) book->Put(CF::STAGE_FILE, Stamp(ThreadName()) + "stage " + stage, wait && MayWait());
}

std::string Beat() {
	static uint32_t picturesBefore = 0;                     // the recorder's thread only
	const uint32_t drawn = pictures;
	char text[512];
	std::snprintf(text, sizeof(text), "second step=%d units=%d pictures=%u frame_ms=%.1f worst_ms=%.1f last=\"%s\" draw=\"%s\"", step.load(), units.load(),
		drawn - picturesBefore, lastUs / US_PER_MS, worstUs.exchange(0) / US_PER_MS, lastBegun.load(), lastDraw.load());
	picturesBefore = drawn;
	return Stamp("recorder") + text;
}

void OnLogLine(int, const char*, const char* record) {
	char prefix[128] = {};
	log_framePrefixer_createPrefix(prefix, sizeof(prefix));
	book->Put(CF::LOG_FILE, Stamp(ThreadName()) + prefix + record, false);
}

} // namespace

void Start() {
	const int wanted = configHandler->GetInt("KT1FlightRecorder");
	if (wanted <= OFF || book != nullptr) return;
	const int files = wanted >= FULL_LOG ? CF::FILES : 1;
	auto drive = std::make_unique<Files>();
	const std::string run = "game-" + LocalTime(std::chrono::system_clock::now(), "%Y%m%d-%H%M%S") + "-" + std::to_string(ProcessNumber());
	const std::string beside = FileSystem::EnsurePathSepAtEnd(FileSystem::GetDirectory(logOutput.GetFilePath())) + "crash-recorder";
	std::string folder;
	bool open = false;
	for (const std::string& dir : {AskedFolder(), CommonFolder(), beside}) {
		if (dir.empty()) continue;
		if (!FileSystem::DirExists(dir)) FileSystem::CreateDirectory(dir);
		folder = FileSystem::EnsurePathSepAtEnd(dir);
		open = true;
		for (int f = 0; f < files; ++f) open = drive->Open(static_cast<CF::File>(f), folder + run + NAMES[f]) && open;
		if (open) break;
		LOG_L(L_WARNING, "[KT1Flight] cannot write in \"%s\"", folder.c_str());
	}
	if (!open) return;
	began = CF::FlightLog::Clock::now();
	book = new CF::FlightLog(std::move(drive), &Beat, std::chrono::seconds(1));
	stageHook = &OnStage;
	level = wanted;
	std::atexit(&Stop);
	LOG("[KT1Flight] level=%d files=\"%s%s.*\"", wanted, folder.c_str(), run.c_str());
	if (wanted >= FULL_LOG) log_backend_registerSink(&OnLogLine);
	Stage("recorder", "level", wanted);
}

void Stop() {
	if (book == nullptr || level.exchange(OFF) == OFF) return;
	book->Put(CF::STAGE_FILE, Stamp(ThreadName()) + "end: the run ended by itself", true);
	log_backend_unregisterSink(&OnLogLine);
	book->Stop();
}

} // namespace KT1::Flight
