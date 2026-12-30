/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Screenshot.h"

#include <cstdio>
#include <memory>
#include <vector>

#include <zlib.h>

#include "Game/KT1/Core/DrawHost/Png.h" // KT1 hook: screenshots without the images' lock
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Textures/Bitmap.h"
#include "System/StringUtil.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeUtil.h"

#undef CreateDirectory

CONFIG(int, ScreenshotCounter).description("Deprecated, does nothing, but not marked as such to keep compatibility with older engine versions").defaultValue(0);

CONFIG(bool, KT1ScreenshotApart).defaultValue(false).description("Save a PNG screenshot without the lock all images share. Off: whatever needs an image, the game itself included, waits until the file is written (4 to 16 s at 5120x2880).");

struct FunctionArgs
{
	std::vector<uint8_t> pixelbuf;
	std::string filename;
	unsigned quality;
	int x;
	int y;
};

static std::shared_future<void> fut = {};

// KT1 hook: screenshots without the images' lock. On a worker; the log lines are CBitmap::Save's, which our tools read.
static void SaveApart(const FunctionArgs& args)
{
	namespace Png = KT1::Core::DrawHost::Png;
	constexpr int LEVEL = 3;   // DESIGN: packing; more takes much longer and saves little

	const std::string path = dataDirsAccess.LocateFile(args.filename, FileQueryFlags::WRITE);
	LOG("[CBitmap::Save] saving \"%s\" to \"%s\"", args.filename.c_str(), path.c_str());

	const Png::Bytes rows = Png::Rows(args.pixelbuf.data(), args.x, args.y);
	uLongf size = compressBound(static_cast<uLong>(rows.size()));
	Png::Bytes packed(size);
	bool good = compress2(packed.data(), &size, rows.data(), static_cast<uLong>(rows.size()), LEVEL) == Z_OK;
	if (good) {
		packed.resize(size);
		const Png::Bytes file = Png::File(args.x, args.y, packed);
		// under another name until it is whole: the launcher moves every .png it finds
		const std::string part = path + ".part";
		FILE* out = fopen(part.c_str(), "wb");
		good = out != nullptr && fwrite(file.data(), 1, file.size(), out) == file.size();
		if (out != nullptr) good = fclose(out) == 0 && good;
		good = good && rename(part.c_str(), path.c_str()) == 0;
		if (!good) remove(part.c_str());
	}
	if (good) LOG("[CBitmap::Save] saved \"%s\" to \"%s\"", args.filename.c_str(), path.c_str());
	else LOG_L(L_ERROR, "[Screenshot] could not save \"%s\"", path.c_str());
}

void TakeScreenshot(std::string type, unsigned quality)
{
	if (type.empty())
		type = "png";

	if (!FileSystem::CreateDirectory("screenshots"))
		return;

	if (fut.valid()) {
		fut.get();
		fut = {};
	}

	FunctionArgs args;
	args.x  = globalRendering->winSizeX;
	args.y  = globalRendering->winSizeY;
	args.x += ((4 - (args.x % 4)) * int((args.x % 4) != 0));

	// note: we no longer increment the counter until a "file not found" occurs
	// since that stalls the thread and might run concurrently with an IL write
	const std::string curTime = CTimeUtil::GetCurrentTimeStr(true);
	args.filename.assign("screenshots/screen_" + curTime + "." + type);
	args.quality = quality;
	args.pixelbuf.resize(args.x * args.y * 4);

	glReadPixels(0, 0, args.x, args.y, GL_RGBA, GL_UNSIGNED_BYTE, &args.pixelbuf[0]);

	if (type == "png" && configHandler->GetBool("KT1ScreenshotApart")) { // KT1 hook: screenshots without the images' lock
		fut = ThreadPool::Enqueue([](const std::shared_ptr<const FunctionArgs>& args) { SaveApart(*args); }, std::make_shared<const FunctionArgs>(std::move(args)));
		return;
	}

	fut = ThreadPool::Enqueue([](const FunctionArgs& args) {
		CBitmap bmp(&args.pixelbuf[0], args.x, args.y);
		bmp.ReverseYAxis();
		bmp.Save(args.filename, true, true, args.quality);
	}, args);
}
