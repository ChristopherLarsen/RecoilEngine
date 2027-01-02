/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 frame rate log: see FrameLog.h; the rules are in Core/FrameLog/SlowSpell.h.

#include "FrameLog.h"
#include "FreezeRecorder.h"

#include "Game/Camera.h"
#include "Game/KT1/Host/PictureClock.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/SupComZoomLevel.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

#include <SDL_video.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#ifdef _WIN32
#include "System/Platform/Win/win32.h"
#include <nowide/convert.hpp>
#endif

CONFIG(bool, KT1FrameLog).defaultValue(true).description("KT1: one line in the infolog and in framerate-log.txt when the frame rate stays below 50 for over a second: what took the time, units, zoom, and how busy other programs kept the processor.");

namespace KT1::FrameLog {
namespace {

namespace CL = KT1::Core::FrameLog;

constexpr const char* FILE_NAME = "framerate-log.txt";
constexpr std::uintmax_t FULL = 1 << 20;   // DESIGN: bytes, then the file becomes .old and a new one begins
constexpr float NEAR_CAP = 0.8f;           // DESIGN: with the player's own frame cap, slow is below this share of it

struct Load { uint64_t all = 0, busy = 0, own = 0; };   // 100 ns of processor time since the PC's start
struct State {
	bool on = false, drawn = false;
	spring_time picture = spring_notime, lap = spring_notime;
	float idle = 0.0f, steps = 0.0f;
	std::array<float, CL::PARTS> part{};
	CL::SlowSpells spells;
	CL::Place place;
	Load load;
} st;

Load ReadLoad() {
	Load out;
#ifdef _WIN32
	const auto number = [](const FILETIME& t) { return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };   // DESIGN: the high half
	FILETIME idle, kernel, user, made, gone;
	if (!GetSystemTimes(&idle, &kernel, &user)) return out;
	out.all = number(kernel) + number(user);   // the kernel's time has the idle time in it
	out.busy = out.all - number(idle);
	if (GetProcessTimes(GetCurrentProcess(), &made, &gone, &kernel, &user)) out.own = number(kernel) + number(user);
#endif
	return out;
}

int FreeMb() {
#ifdef _WIN32
	MEMORYSTATUSEX m;
	m.dwLength = sizeof(m);
	if (GlobalMemoryStatusEx(&m)) return static_cast<int>(m.ullAvailPhys >> 20);   // DESIGN: bytes to MB
#endif
	return -1;
}

std::filesystem::path FilePath(const std::string& name) {
	const std::string path = dataDirsAccess.LocateFile(name, FileQueryFlags::WRITE);
#ifdef _WIN32
	return nowide::widen(path);
#else
	return path;
#endif
}

void Write(const std::string& line) {
	LOG("[FRAMELOG] %s", line.c_str());
	char when[32];   // DESIGN: room for the time
	const std::time_t now = std::time(nullptr);
	std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S ", std::localtime(&now));
	std::ofstream file(FilePath(FILE_NAME), std::ios::app);
	file << when << line << '\n';
}

CL::Place Here() {
	CL::Place p;
	p.step = gs->frameNum;
	p.units = static_cast<int>(unitHandler.GetActiveUnits().size());
	p.zoom = SupComZoomLevel::Get();
	p.dist = SupComZoomLevel::Dist();
	p.x = camera->GetPos().x;
	p.z = camera->GetPos().z;
	p.speed = gs->speedFactor;
	p.paused = gs->paused;
	p.focus = globalRendering->GetWindow() == nullptr || (SDL_GetWindowFlags(globalRendering->GetWindow()) & SDL_WINDOW_INPUT_FOCUS) != 0;
	p.limited = configHandler->IsSet("KardashevFxGuardLimiting") && configHandler->GetString("KardashevFxGuardLimiting") == "1";
	return p;
}

void Heed(CL::SlowSpells::News news) {
	if (news == CL::SlowSpells::News::Begun) st.place = Here();
	if (news != CL::SlowSpells::News::Told) return;
	Write(CL::Line(st.spells, st.place, GAME_SPEED, FreeMb()));
	if (st.spells.GoesOn()) st.place = Here();
}

float Limit() {
	const int cap = configHandler->IsSet("KardashevFrameCap") ? std::atoi(configHandler->GetString("KardashevFrameCap").c_str()) : 0;
	return cap > 0 ? std::min(CL::LIMIT, NEAR_CAP * static_cast<float>(cap)) : CL::LIMIT;
}

void CloseWindow() {
	constexpr float MS = 1.0e-4f;   // DESIGN: 100 ns in ms
	const Load now = ReadLoad();
	const uint64_t all = now.all - st.load.all, busy = now.busy - st.load.busy, own = now.own - st.load.own;
	const bool known = st.load.all != 0 && now.all > st.load.all;
	st.load = now;
	Heed(st.spells.Close(Limit(), known ? MS * static_cast<float>(all) : 0.0f, known && busy > own ? MS * static_cast<float>(busy - own) : 0.0f,
		known ? MS * static_cast<float>(own) : 0.0f));
}

void Forget() {
	st.picture = st.lap = spring_notime;
	st.drawn = false;
	st.idle = st.steps = 0.0f;
	st.part = {};
	st.load = {};
}

} // namespace

void Begin() {
	st = {};
	st.on = configHandler->GetBool("KT1FrameLog");
	PictureClock::Watch(st.on, PictureClock::FRAME_LOG);
	if (!st.on) return;
	Freeze::Begin();
	std::error_code error;
	const std::filesystem::path file = FilePath(FILE_NAME);
	if (std::filesystem::file_size(file, error) > FULL && !error) std::filesystem::rename(file, FilePath(std::string(FILE_NAME) + ".old"), error);
}

void End() {
	if (!st.on) return;
	Freeze::End();
	if (gs->frameNum > 0) Heed(st.spells.Stop());
	PictureClock::Watch(false, PictureClock::FRAME_LOG);
	st = {};
}

void Picture() {
	if (!st.on) return;
	if (gs->frameNum <= 0 || !globalRendering->active) {   // loading, or a hidden window: no rate to speak of
		if (st.picture.isTime()) Heed(st.spells.Stop());
		Forget();
		Freeze::Quiet();
		return;
	}
	const spring_time now = spring_gettime();
	if (!st.picture.isTime()) {
		Forget();
		st.picture = st.lap = now;
		st.load = ReadLoad();
		Freeze::First(now);
		return;
	}
	if (!st.drawn) return;   // the loop came round without a picture: its time belongs to the next one
	// since the last lap: the swap, the steps, the net and the input
	const float swap = globalRendering->lastSwapBuffersEnd >= st.lap ? globalRendering->lastSwapBuffersDuration.toMilliSecsf() : 0.0f;
	const float since = (now - st.lap).toMilliSecsf();
	st.part[CL::WAIT] += swap + st.idle;
	st.part[CL::STEPS] += st.steps;
	st.part[CL::REST] += std::max(0.0f, since - swap - st.idle - st.steps);
	const float card = PictureClock::Card();
	Freeze::Picture(st.picture, now, st.part, card);
	const bool full = st.spells.Picture((now - st.picture).toMilliSecsf(), st.part, card);
	st.picture = st.lap = now;
	st.drawn = false;
	st.idle = st.steps = 0.0f;
	st.part = {};
	if (full) CloseWindow();
}

void Lap(CL::Part part) {
	if (!st.lap.isTime()) return;
	const spring_time now = spring_gettime();
	st.part[part] += std::max(0.0f, (now - st.lap).toMilliSecsf() - st.idle);
	st.part[CL::WAIT] += st.idle;
	st.idle = 0.0f;
	st.lap = now;
}

void Drawn() {
	if (!st.lap.isTime()) return;
	Lap(CL::HUD);
	st.drawn = true;
}

void Step(float ms) { st.steps += ms; }
void Idle(float ms) { st.idle += ms; }

} // namespace KT1::FrameLog
