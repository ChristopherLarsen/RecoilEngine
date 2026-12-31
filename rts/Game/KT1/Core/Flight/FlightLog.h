/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 flight recorder, the part without the engine: lines from any thread into two files, each line put through to the drive.
// A caller that may wait returns when its line is on the drive. A caller that may not (a worker) only puts its line in a list,
// under a lock that is never held during a write; the recorder's own thread writes it at once.

#ifndef KT1_CORE_FLIGHT_LOG_H
#define KT1_CORE_FLIGHT_LOG_H

#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace KT1::Core::Flight {

enum File { STAGE_FILE, LOG_FILE, FILES };

struct Drive {
	virtual ~Drive() = default;
	virtual void Write(File file, const std::string& text) = 0;
	virtual void Through(File file) = 0;                    // returns when all that was written is on the drive itself
};

class FlightLog {
public:
	using Clock = std::chrono::steady_clock;

	static constexpr int SAME_LINE = 3;                         // a stage of the same name again and again: no more lines after these
	static constexpr size_t MOST_WAITING = 200000;              // lines; a drive that hangs must not fill the memory

	// beat: the text of the line written every `every`, by the recorder's thread, also while all the others hang
	FlightLog(std::unique_ptr<Drive> to, std::function<std::string()> beat, Clock::duration every)
		: drive(std::move(to)), beatText(std::move(beat)), beatEvery(every), writer([this] { Run(); }) {}
	~FlightLog() { Stop(); }
	FlightLog(const FlightLog&) = delete;
	FlightLog& operator=(const FlightLog&) = delete;

	void Put(File file, std::string line, bool wait) {
		{
			const Lock lock(listMutex, LONGEST);                // a crash report may come from inside this very lock: then the line is lost
			if (!lock.owns_lock() || stopped) return;
			if (waiting.size() >= MOST_WAITING) {
				++lost;
				return;
			}
			line += '\n';
			waiting.emplace_back(file, std::move(line));
		}
		if (wait) {
			WriteAll();
		} else {
			wake.notify_one();
		}
	}

	// the name to keep for this stage (lives as long as the log), and whether it still gets a line
	std::pair<const char*, bool> Seen(const std::string& stage) {
		const Lock lock(listMutex, LONGEST);
		if (!lock.owns_lock()) return {"", false};
		const auto it = seen.try_emplace(stage, 0).first;
		if (it->second < SAME_LINE) ++it->second; else return {it->first.c_str(), false};
		return {it->first.c_str(), true};
	}

	// all lines out, the thread gone; lines after this are dropped
	void Stop() {
		{
			const Lock lock(listMutex, LONGEST);
			if (stopped) return;
			stopped = true;
		}
		wake.notify_one();
		if (writer.joinable()) writer.join();
		WriteAll();
	}

private:
	using Lock = std::unique_lock<std::timed_mutex>;
	static constexpr std::chrono::seconds LONGEST{2};

	void WriteAll() {
		const std::lock_guard<std::recursive_mutex> only(driveMutex);  // recursive: a crash inside a write is itself logged
		std::vector<std::pair<File, std::string>> now;
		size_t gone = 0;
		{
			const Lock lock(listMutex, LONGEST);
			if (!lock.owns_lock()) return;
			now.swap(waiting);
			std::swap(gone, lost);
		}
		if (gone > 0) now.emplace_back(LOG_FILE, "[KT1Flight] lines lost: " + std::to_string(gone) + "\n");
		bool wrote[FILES] = {};
		for (const auto& [file, text] : now) {
			drive->Write(file, text);
			wrote[file] = true;
		}
		for (int f = 0; f < FILES; ++f) if (wrote[f]) drive->Through(static_cast<File>(f));
	}

	void Run() {
		Clock::time_point next = Clock::now() + beatEvery;
		while (true) {
			{
				Lock lock(listMutex);
				wake.wait_until(lock, next, [this] { return stopped || !waiting.empty(); });
				if (stopped) return;
			}
			if (Clock::now() >= next) {
				next = Clock::now() + beatEvery;
				Put(STAGE_FILE, beatText(), false);
			}
			WriteAll();
		}
	}

	std::unique_ptr<Drive> drive;
	std::function<std::string()> beatText;
	Clock::duration beatEvery;
	std::timed_mutex listMutex;                                 // held for a moment only, never during a write
	std::recursive_mutex driveMutex;
	std::condition_variable_any wake;
	std::vector<std::pair<File, std::string>> waiting;
	std::map<std::string, int> seen;
	size_t lost = 0;
	bool stopped = false;
	std::thread writer;                                         // last: it uses all of the above
};

} // namespace KT1::Core::Flight

#endif
