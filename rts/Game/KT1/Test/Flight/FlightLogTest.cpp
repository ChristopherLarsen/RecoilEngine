/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 flight recorder, engine-free, on a pretended drive. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only FLIGHT-

#include "../KT1Test.h"

#include "Game/KT1/Core/Flight/FlightLog.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace KT1::Core::Flight;
using namespace std::chrono_literals;

namespace {

// what a power cut would leave: only the lines put through
struct Disk {
	std::mutex mutex;
	std::string written[FILES], safe[FILES];
	std::atomic<bool> hangs{false}, inside{false};

	std::string Safe(File f) {
		const std::lock_guard<std::mutex> lock(mutex);
		return safe[f];
	}
};

struct FakeDrive final : Drive {
	explicit FakeDrive(std::shared_ptr<Disk> d): disk(std::move(d)) {}
	void Write(File file, const std::string& text) override {
		const std::lock_guard<std::mutex> lock(disk->mutex);
		disk->written[file] += text;
	}
	void Through(File file) override {
		disk->inside = true;
		while (disk->hangs) std::this_thread::sleep_for(1ms);
		disk->inside = false;
		const std::lock_guard<std::mutex> lock(disk->mutex);
		disk->safe[file] = disk->written[file];
	}
	std::shared_ptr<Disk> disk;
};

template<class Ready> bool Soon(Ready ready) {
	for (int i = 0; i < 5000 && !ready(); ++i) std::this_thread::sleep_for(1ms);
	return ready();
}

} // namespace

KT1_CASE("FLIGHT-THROUGH", "a stage's line is on the drive itself before the stage begins, in order with a worker's lines before it") {
	const auto disk = std::make_shared<Disk>();
	FlightLog log(std::make_unique<FakeDrive>(disk), [] { return std::string("beat"); }, 1h);
	log.Put(STAGE_FILE, "one", true);
	KT1_CHECK_EQ(disk->Safe(STAGE_FILE), std::string("one\n"));
	log.Put(STAGE_FILE, "worker", false);
	log.Put(STAGE_FILE, "two", true);
	KT1_CHECK_EQ(disk->Safe(STAGE_FILE), std::string("one\nworker\ntwo\n"));
	KT1_CHECK_EQ(disk->Safe(LOG_FILE), std::string());
}

KT1_CASE("FLIGHT-WORKER", "a worker's line needs no other to come through, and a worker never waits for a drive that hangs") {
	const auto disk = std::make_shared<Disk>();
	FlightLog log(std::make_unique<FakeDrive>(disk), [] { return std::string("beat"); }, 1h);
	log.Put(LOG_FILE, "first", false);
	KT1_CHECK(Soon([&] { return disk->Safe(LOG_FILE) == "first\n"; }));
	disk->hangs = true;
	log.Put(LOG_FILE, "stuck", false);
	KT1_CHECK(Soon([&] { return disk->inside.load(); }));
	for (int i = 0; i < 1000; ++i) log.Put(LOG_FILE, "x", false);   // would never return if it waited
	KT1_CHECK_EQ(disk->Safe(LOG_FILE), std::string("first\n"));
	disk->hangs = false;
	KT1_CHECK(Soon([&] { return disk->Safe(LOG_FILE).size() == 6 + 6 + 2000; }));
}

KT1_CASE("FLIGHT-LOG", "log lines never wait: a thousand cost a slow drive few writes, and a stage takes all of them through before it begins") {
	struct SlowDrive final : Drive {
		explicit SlowDrive(std::shared_ptr<Disk> d, std::shared_ptr<std::atomic<int>> n): fake(std::move(d)), throughs(std::move(n)) {}
		void Write(File file, const std::string& text) override { fake.Write(file, text); }
		void Through(File file) override {
			std::this_thread::sleep_for(20ms);
			fake.Through(file);
			++*throughs;
		}
		FakeDrive fake;
		std::shared_ptr<std::atomic<int>> throughs;
	};
	constexpr int LINES = 1000;
	const auto disk = std::make_shared<Disk>();
	const auto throughs = std::make_shared<std::atomic<int>>(0);
	FlightLog log(std::make_unique<SlowDrive>(disk, throughs), [] { return std::string("beat"); }, 1h);
	for (int i = 0; i < LINES; ++i) log.Put(LOG_FILE, "x", false);
	log.Put(STAGE_FILE, "stage", true);
	KT1_CHECK_EQ(disk->Safe(LOG_FILE).size(), static_cast<size_t>(LINES * 2));
	KT1_CHECK_EQ(disk->Safe(STAGE_FILE), std::string("stage\n"));
	KT1_CHECK(*throughs < LINES / 10);
}

KT1_CASE("FLIGHT-BEAT", "the line each second comes without any other line, and also after a thread is stuck") {
	const auto disk = std::make_shared<Disk>();
	FlightLog log(std::make_unique<FakeDrive>(disk), [] { return std::string("beat"); }, 5ms);
	KT1_CHECK(Soon([&] { return disk->Safe(STAGE_FILE).size() >= 3 * 5; }));
}

KT1_CASE("FLIGHT-REPEAT", "a stage that begins again and again stops writing lines; another name still gets its own") {
	const auto disk = std::make_shared<Disk>();
	FlightLog log(std::make_unique<FakeDrive>(disk), [] { return std::string("beat"); }, 1h);
	int lines = 0;
	const char* name = nullptr;
	for (int i = 0; i < 100; ++i) {
		const auto [kept, line] = log.Seen("shader: water");
		KT1_CHECK(name == nullptr || name == kept);
		name = kept;
		lines += line ? 1 : 0;
	}
	KT1_CHECK_EQ(lines, FlightLog::SAME_LINE);
	KT1_CHECK_EQ(std::string(name), std::string("shader: water"));
	KT1_CHECK(log.Seen("shader: sky").second);
}

KT1_CASE("FLIGHT-STOP", "the end puts every waiting line through; a line after it is dropped, not written") {
	const auto disk = std::make_shared<Disk>();
	FlightLog log(std::make_unique<FakeDrive>(disk), [] { return std::string("beat"); }, 1h);
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) threads.emplace_back([&] { for (int i = 0; i < 500; ++i) log.Put(LOG_FILE, "x", (i % 50) == 0); });
	for (std::thread& t : threads) t.join();
	log.Stop();
	KT1_CHECK_EQ(disk->Safe(LOG_FILE).size(), static_cast<size_t>(4 * 500 * 2));
	log.Put(LOG_FILE, "late", true);
	KT1_CHECK_EQ(disk->Safe(LOG_FILE).size(), static_cast<size_t>(4 * 500 * 2));
}
