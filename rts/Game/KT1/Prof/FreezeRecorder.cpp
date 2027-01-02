/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 freeze recorder: see FreezeRecorder.h; the rules are in Core/Freeze/FreezeBook.h.
// The main thread only hands over the numbers of each finished picture, through a ring without a lock. A thread of its own looks at
// where the main thread stands, reads the computer's counters and writes; so a main thread that never comes back is told of too.
// It never stops another thread and never waits for one.

#include "FreezeRecorder.h"
#include "FreezeHooks.h"

#include "Game/Camera.h"
#include "Game/GameVersion.h"
#include "Game/KT1/Core/Freeze/FreezeBook.h"
#include "Map/MapInfo.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/SupComZoomLevel.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/Log/ILog.h"
#include "System/Platform/Threading.h"

#include <SDL_video.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include "System/Platform/Win/win32.h"
#include <psapi.h>
#include <nowide/convert.hpp>
#endif

CONFIG(bool, KT1FreezeRecorder).defaultValue(true).description("KT1: writes each picture over 100 ms and each spell below 30 pictures a second, with its cause, into freezes/ of the data folder. Needs KT1FrameLog.");
CONFIG(std::string, KT1FreezeTest).defaultValue("").description("KT1, for tests of the freeze recorder: \"step:ms,step:ms\", the picture at such a step is held up so long.");

namespace KT1::Freeze {
namespace {

namespace CZ = KT1::Core::Freeze;

constexpr auto LOOKS = std::chrono::milliseconds(4);   // DESIGN: 25 looks in the shortest freeze
constexpr size_t RING = 1024;                          // DESIGN: pictures; the recorder empties it every few ms
constexpr size_t FILES_KEPT = 25;                      // DESIGN: matches
constexpr size_t FULL = 4 << 20;                       // DESIGN: bytes a file; then only its end is still written
constexpr size_t MOST_WAITING = 1000;                  // DESIGN: notes between two looks
constexpr int TRIED = 20000;                           // DESIGN: scopes to measure what one costs, under a ms

int64_t Us(spring_time t) { return t.toMicroSecsi(); }

struct Recorder {
	std::array<CZ::Picture, RING> ring;
	std::atomic<size_t> put{0}, taken{0};
	std::atomic<int64_t> open{0};                      // when the picture under way began; 0: none that counts
	std::atomic<bool> over{false}, quiet{false};
	bool met = false;                                  // the main thread was here (a match is loaded by another one)
	std::mutex noteMutex;                              // held for a moment, for something rare
	std::vector<std::pair<int64_t, std::string>> notes;
	std::ofstream file;
	size_t written = 0;
	std::chrono::system_clock::time_point day0;
	int64_t us0 = 0;
#ifdef _WIN32
	std::atomic<HANDLE> mainThread{nullptr};
#endif
	std::unique_ptr<CZ::Book> book;
	std::thread thread;
};
std::unique_ptr<Recorder> rec;                         // the main thread makes and ends it; while `on` it stands
std::mutex recMutex;                                   // a note of another thread against the end
std::vector<std::pair<int, int>> tests;                // step, ms
uint32_t openedBefore = 0;
float scopeNs = 0.0f;

std::string DayTime(const Recorder& r, int64_t us, const char* format, bool withMs) {
	const auto at = r.day0 + std::chrono::microseconds(us - r.us0);
	const std::time_t s = std::chrono::system_clock::to_time_t(at);
	std::tm local{};
#ifdef _WIN32
	localtime_s(&local, &s);
#else
	localtime_r(&s, &local);
#endif
	char text[48];   // DESIGN: room for the time
	size_t n = std::strftime(text, sizeof(text), format, &local);
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count() % 1000;   // DESIGN
	if (withMs) n += std::snprintf(text + n, sizeof(text) - n, ".%03d", static_cast<int>(ms));
	return {text, n};
}

CZ::Computer Read([[maybe_unused]] const Recorder& r, int64_t now) {
	CZ::Computer c;
	c.at = now;
#ifdef _WIN32
	constexpr int64_t TICKS = 10;   // DESIGN: 100 ns in a us
	const auto us = [](const FILETIME& a, const FILETIME& b) {
		const auto one = [](const FILETIME& t) { return (static_cast<int64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };   // DESIGN: the high half
		return (one(a) + one(b)) / TICKS;
	};
	FILETIME made, gone, kernel, user;
	if (GetProcessTimes(GetCurrentProcess(), &made, &gone, &kernel, &user)) c.game = us(kernel, user);
	if (const HANDLE h = r.mainThread; h != nullptr && GetThreadTimes(h, &made, &gone, &kernel, &user)) c.main = us(kernel, user);
	IO_COUNTERS io;
	if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
		c.read = static_cast<int64_t>(io.ReadTransferCount);
		c.written = static_cast<int64_t>(io.WriteTransferCount);
	}
	PROCESS_MEMORY_COUNTERS m;
	m.cb = sizeof(m);
	if (K32GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof(m))) {
		c.memoryMb = static_cast<int>(m.PagefileUsage >> 20);   // DESIGN: bytes to MB
		c.faults = m.PageFaultCount;
	}
	MEMORYSTATUSEX all;
	all.dwLength = sizeof(all);
	if (GlobalMemoryStatusEx(&all)) c.freeMb = static_cast<int>(all.ullAvailPhys >> 20);   // DESIGN: bytes to MB
#endif
	return c;
}

void Write(Recorder& r, const std::string& line) {
	r.written += line.size();
	r.file << line << '\n' << std::flush;
}

void Run(Recorder& r) {
	Threading::SetThreadName("freezes");
#ifdef _WIN32
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);   // it works a few us a look; workers on all cores must not blind it
#endif
	int64_t read = 0;
	bool last = false;
	while (!last) {
		last = r.over.load(std::memory_order_acquire);
		const int64_t now = Us(spring_gettime());
		r.book->Look(now, stack.Look());
		std::vector<std::pair<int64_t, std::string>> fresh;
		{
			const std::lock_guard<std::mutex> lock(r.noteMutex);
			fresh.swap(r.notes);
		}
		for (auto& [at, text] : fresh) r.book->Note(at, std::move(text));
		const size_t end = r.put.load(std::memory_order_acquire);
		const int64_t open = r.open.load(std::memory_order_acquire);
		size_t at = r.taken.load(std::memory_order_relaxed);
		bool late = open > 0 && now - open > CZ::SECOND;
		for (size_t i = at; i != end; ++i) late = late || r.ring[i % RING].to - r.ring[i % RING].from > CZ::LATE;
		if (now - read >= CZ::BIN || (late && now - read >= CZ::LATE / 2)) {   // DESIGN: half of it
			r.book->Reading(Read(r, now));
			read = now;
		}
		for (; at != end; ++at) r.book->Finished(r.ring[at % RING]);
		r.taken.store(at, std::memory_order_release);
		if (r.quiet.exchange(false)) r.book->Quiet(now);
		r.book->Open(now, open);
		if (!last) std::this_thread::sleep_for(LOOKS);
	}
}

void OnNote(const char* kind, const char* what) {
	const std::lock_guard<std::mutex> lock(recMutex);
	if (rec == nullptr) return;
	const std::lock_guard<std::mutex> list(rec->noteMutex);
	if (rec->notes.size() < MOST_WAITING) rec->notes.emplace_back(Us(spring_gettime()), std::string(kind) + " " + what);
}

std::filesystem::path Folder() {
	const std::string path = dataDirsAccess.LocateFile("freezes", FileQueryFlags::WRITE);
#ifdef _WIN32
	return nowide::widen(path);
#else
	return path;
#endif
}

// the names begin with the date, so their order is that of time
void Clear(const std::filesystem::path& folder) {
	std::error_code error;
	std::vector<std::filesystem::path> files;
	for (const auto& entry : std::filesystem::directory_iterator(folder, error))
		if (entry.path().filename().string().starts_with("freezes-") && entry.path().extension() == ".jsonl") files.push_back(entry.path());
	std::sort(files.begin(), files.end());
	for (size_t i = 0; i + FILES_KEPT <= files.size(); ++i) std::filesystem::remove(files[i], error);
}

void ReadTests() {
	tests.clear();
	const std::string asked = configHandler->GetString("KT1FreezeTest");
	int step = 0, ms = 0, used = 0;
	for (const char* p = asked.c_str(); std::sscanf(p, "%d:%d%n", &step, &ms, &used) == 2; p += *p == ',' ? 1 : 0) {   // DESIGN: both numbers read
		tests.emplace_back(step, ms);
		p += used;
	}
}

// for tests only, nothing set for a player
void HoldUp() {
	for (auto& [step, ms] : tests) {
		if (ms <= 0 || gs->frameNum < step) continue;
		const Scope scope("Freeze::Test");
		LOG("[FREEZE] test: held up %d ms", ms);
		std::this_thread::sleep_for(std::chrono::milliseconds(std::exchange(ms, 0)));
		return;
	}
}

} // namespace

void Begin() {
	End();
	if (!configHandler->GetBool("KT1FreezeRecorder")) return;
	auto r = std::make_unique<Recorder>();
	r->day0 = std::chrono::system_clock::now();
	r->us0 = Us(spring_gettime());
	std::error_code error;
	const std::filesystem::path folder = Folder();
	std::filesystem::create_directories(folder, error);
	Clear(folder);
	const std::string name = "freezes-" + DayTime(*r, r->us0, "%Y%m%d-%H%M%S", false) + ".jsonl";
	r->file.open(folder / name, std::ios::trunc);
	if (!r->file) {
		LOG_L(L_WARNING, "[FREEZE] cannot write freezes/%s", name.c_str());
		return;
	}
	Recorder& it = *r;
	it.book = std::make_unique<CZ::Book>([&it](const std::string& line) { if (it.written < FULL) Write(it, line); },
		[&it](int64_t us) { return DayTime(it, us, "%Y-%m-%d %H:%M:%S", true); });
	Write(it, "{\"kind\":\"match\",\"t\":" + CZ::Book::Quoted(DayTime(it, it.us0, "%Y-%m-%d %H:%M:%S", true)) + ",\"engine\":" + CZ::Book::Quoted(SpringVersion::GetFull()) +
		",\"map\":" + CZ::Book::Quoted(mapInfo->map.name) + ",\"parts\":[\"steps\",\"update\",\"world\",\"interface\",\"rest\",\"wait\"]}");
	ReadTests();
	{
		const std::lock_guard<std::mutex> lock(recMutex);
		rec = std::move(r);
	}
	isMain = [] { return Threading::IsMainThread(); };
	noteHook = &OnNote;
	on.store(true, std::memory_order_release);
	it.thread = std::thread([&it] { Run(it); });
	LOG("[FREEZE] recorder on, file=\"freezes/%s\"", name.c_str());
}

void End() {
	if (rec == nullptr) return;
	on = false;
	rec->over.store(true, std::memory_order_release);
	rec->thread.join();
	const CZ::Book& b = *rec->book;
	const float scopes = b.Pictures() > 0 ? static_cast<float>(stack.Opened() - openedBefore) / static_cast<float>(b.Pictures()) : 0.0f;
	char text[320];   // DESIGN: room for the line
	std::snprintf(text, sizeof(text), "\"pictures\":%d,\"freezes\":%d,\"slow\":%d,\"longest_ms\":%.0f,\"scopes_a_picture\":%.0f,\"scope_ns\":%.1f,\"cost_ms_a_picture\":%.4f",
		b.Pictures(), b.Freezes(), b.Slow(), b.LongestMs(), scopes, scopeNs, scopes * scopeNs * 1.0e-6f);   // DESIGN: ns in ms
	Write(*rec, "{\"kind\":\"end\",\"t\":" + CZ::Book::Quoted(DayTime(*rec, Us(spring_gettime()), "%Y-%m-%d %H:%M:%S", true)) + "," + text + "}");
	LOG("[FREEZE] end: %s", text);
#ifdef _WIN32
	if (const HANDLE h = rec->mainThread; h != nullptr) CloseHandle(h);
#endif
	const std::lock_guard<std::mutex> lock(recMutex);
	rec = nullptr;
}

void First(spring_time now) {
	if (rec == nullptr) return;
	if (!rec->met) {
		rec->met = true;
#ifdef _WIN32
		HANDLE h = nullptr;
		if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h, 0, FALSE, DUPLICATE_SAME_ACCESS)) rec->mainThread = h;
#endif
		const spring_time before = spring_gettime();
		for (int i = 0; i < TRIED; ++i) const Scope scope("Freeze::Cost");
		scopeNs = (spring_gettime() - before).toNanoSecsf() / static_cast<float>(TRIED);
		openedBefore = stack.Opened();
	}
	rec->open.store(Us(now), std::memory_order_release);
}

void Picture(spring_time from, spring_time now, const std::array<float, Core::FrameLog::PARTS>& part, float card) {
	if (rec == nullptr) return;
	const size_t at = rec->put.load(std::memory_order_relaxed);
	if (at - rec->taken.load(std::memory_order_acquire) < RING) {   // else the recorder is held up: this picture is lost to it
		CZ::Picture& p = rec->ring[at % RING];
		p.from = Us(from);
		p.to = Us(now);
		p.part = part;
		p.card = card;
		p.place.step = gs->frameNum;
		p.place.units = static_cast<int>(unitHandler.GetActiveUnits().size());
		p.place.shots = static_cast<int>(projectileHandler.GetActiveProjectiles(true).size());
		p.place.zoom = SupComZoomLevel::Get();
		p.place.dist = SupComZoomLevel::Dist();
		p.place.x = camera->GetPos().x;
		p.place.z = camera->GetPos().z;
		p.place.speed = gs->speedFactor;
		p.place.paused = gs->paused;
		p.place.front = globalRendering->GetWindow() == nullptr || (SDL_GetWindowFlags(globalRendering->GetWindow()) & SDL_WINDOW_INPUT_FOCUS) != 0;
		rec->put.store(at + 1, std::memory_order_release);
	}
	rec->open.store(Us(now), std::memory_order_release);
	if (!tests.empty()) HoldUp();
}

void Quiet() {
	if (rec == nullptr || rec->open.load(std::memory_order_relaxed) == 0) return;
	rec->open.store(0, std::memory_order_release);
	rec->quiet = true;
}

} // namespace KT1::Freeze
