/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Screenshot.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include <nowide/fstream.hpp>
#include <zlib.h>

#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Textures/Bitmap.h"
#include "System/StringUtil.h"
#include "Game/KT1/Prof/FreezeHooks.h" // KT1 hook: freeze recorder
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/Platform/Threading.h"
#ifdef _WIN32
#include "System/Platform/Win/win32.h"
#endif
#include "System/TimeUtil.h"

#undef CreateDirectory

CONFIG(int, ScreenshotCounter).description("Deprecated, does nothing, but not marked as such to keep compatibility with older engine versions").defaultValue(0);

// KT1: a screenshot is saved beside the game. Before, the next one waited for the last; CBitmap::Save compressed each picture twice
// (once to learn its size) and held the lock of the bitmap memory all that time, about 11 s at 5120 x 2880, so that whatever
// loaded a picture stood still too. Now a thread of its own compresses a png once, quickly, without that lock.
namespace {

struct Shot {
	std::unique_ptr<uint8_t[]> pixels;   // RGBA, the lowest row first
	size_t bytes = 0;
	std::string name, path;
	bool png = true;
	unsigned quality = 0;
	int x = 0, y = 0;
};

constexpr size_t MOST_BYTES = size_t{512} << 20;   // waiting and in work: 9 pictures of 5120 x 2880

struct Saver {
	std::mutex mutex;
	std::condition_variable wake;
	std::deque<Shot> waiting;
	size_t bytes = 0;
	bool over = false;
	std::thread thread;
};
Saver* saver = nullptr;   // main thread; not freed when the game ends without FinishScreenshots

void Number(std::string& out, uint32_t n) {
	for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>((n >> shift) & 0xff);
}

void Chunk(std::string& out, const char* kind, const std::string& data) {
	const std::string body = kind + data;
	Number(out, static_cast<uint32_t>(data.size()));
	out += body;
	Number(out, static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(body.data()), static_cast<uInt>(body.size()))));
}

// "" when it cannot be compressed
std::string Png(const Shot& s) {
	const size_t row = size_t(s.x) * 3;
	z_stream z{};
	if (deflateInit(&z, Z_BEST_SPEED) != Z_OK)
		return "";

	std::string packed(deflateBound(&z, static_cast<uLong>((row + 1) * s.y)), '\0');
	z.next_out = reinterpret_cast<Bytef*>(packed.data());
	z.avail_out = static_cast<uInt>(packed.size());

	// each row as its difference from the one above it
	std::vector<uint8_t> line(row + 1), above(row, 0);
	line[0] = 2;
	bool good = true;
	for (int y = 0; y < s.y && good; ++y) {
		const uint8_t* from = s.pixels.get() + size_t(s.y - 1 - y) * s.x * 4;
		for (int x = 0; x < s.x; ++x) {
			for (int c = 0; c < 3; ++c) {
				const uint8_t v = from[x * 4 + c];
				uint8_t& up = above[x * 3 + c];
				line[1 + x * 3 + c] = static_cast<uint8_t>(v - up);
				up = v;
			}
		}
		z.next_in = line.data();
		z.avail_in = static_cast<uInt>(line.size());
		good = (deflate(&z, (y == s.y - 1) ? Z_FINISH : Z_NO_FLUSH) == ((y == s.y - 1) ? Z_STREAM_END : Z_OK));
	}
	packed.resize(packed.size() - z.avail_out);
	deflateEnd(&z);
	if (!good)
		return "";

	std::string size;
	Number(size, s.x);
	Number(size, s.y);
	size += std::string("\x08\x02\x00\x00\x00", 5);   // 8 bits, RGB, the usual packing, filter and order
	std::string out = "\x89PNG\r\n\x1a\n";
	Chunk(out, "IHDR", size);
	Chunk(out, "IDAT", packed);
	Chunk(out, "IEND", "");
	return out;
}

void Save(const Shot& s) {
	if (!s.png) {
		CBitmap bmp(s.pixels.get(), s.x, s.y);
		bmp.ReverseYAxis();
		bmp.Save(s.name, true, true, s.quality);
		return;
	}
	// scripts and the launcher look for these words
	LOG("[CBitmap::Save] saving \"%s\" to \"%s\"", s.name.c_str(), s.path.c_str());
	const std::string data = Png(s);
	nowide::ofstream file(s.path, std::ios::out | std::ios::binary);
	if (!data.empty()) file.write(data.data(), data.size());
	file.close();
	if (!data.empty() && file)
		LOG("[CBitmap::Save] saved \"%s\" to \"%s\"", s.name.c_str(), s.path.c_str());
	else
		LOG_L(L_ERROR, "[CBitmap::Save] error saving \"%s\" to \"%s\"", s.name.c_str(), s.path.c_str());
}

void Run(Saver& sv) {
	Threading::SetThreadName("screenshots");
#ifdef _WIN32
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
	std::unique_lock lock(sv.mutex);
	while (true) {
		sv.wake.wait(lock, [&sv] { return sv.over || !sv.waiting.empty(); });
		if (sv.waiting.empty())
			return;
		Shot s = std::move(sv.waiting.front());
		sv.waiting.pop_front();
		lock.unlock();
		try {
			Save(s);
		} catch (const std::exception& e) {
			LOG_L(L_ERROR, "[Screenshot] \"%s\" not saved: %s", s.name.c_str(), e.what());
		}
		s.pixels.reset();
		lock.lock();
		sv.bytes -= s.bytes;
	}
}

} // namespace

void TakeScreenshot(std::string type, unsigned quality)
{
	if (type.empty())
		type = "png";

	if (!FileSystem::CreateDirectory("screenshots"))
		return;

	Shot s;
	s.x  = globalRendering->winSizeX;
	s.y  = globalRendering->winSizeY;
	s.x += ((4 - (s.x % 4)) * int((s.x % 4) != 0));
	s.bytes = size_t(s.x) * s.y * 4;

	if (saver == nullptr) {
		saver = new Saver();
		saver->thread = std::thread([sv = saver] { Run(*sv); });
	}
	{
		const std::lock_guard lock(saver->mutex);
		if (saver->bytes + s.bytes > MOST_BYTES) {
			LOG_L(L_WARNING, "[Screenshot] not taken: %d are still being saved", int(saver->bytes / s.bytes));
			return;
		}
		saver->bytes += s.bytes;
	}

	// note: we no longer increment the counter until a "file not found" occurs
	// since that stalls the thread and might run concurrently with an IL write
	s.name = "screenshots/screen_" + CTimeUtil::GetCurrentTimeStr(true) + "." + type;
	s.path = dataDirsAccess.LocateFile(s.name, FileQueryFlags::WRITE);
	s.png = (type == "png");
	s.quality = quality;
	const KT1::Freeze::Scope kt1Scope("Screenshot::Read"); // KT1 hook: freeze recorder
	KT1::Freeze::Note("screenshot", s.name.c_str());
	s.pixels.reset(new (std::nothrow) uint8_t[s.bytes]);   // not cleared first: the card fills it
	if (s.pixels != nullptr)
		glReadPixels(0, 0, s.x, s.y, GL_RGBA, GL_UNSIGNED_BYTE, s.pixels.get());

	const std::lock_guard lock(saver->mutex);
	if (s.pixels == nullptr) {
		saver->bytes -= s.bytes;
		LOG_L(L_WARNING, "[Screenshot] not taken: no memory");
		return;
	}
	saver->waiting.push_back(std::move(s));
	saver->wake.notify_one();
}

void FinishScreenshots()
{
	if (saver == nullptr)
		return;
	{
		const std::lock_guard lock(saver->mutex);
		saver->over = true;
	}
	saver->wake.notify_one();
	saver->thread.join();
	delete saver;
	saver = nullptr;
}
