/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: ReplayMark (Q07). The demo header's game time is 0 for demos the engine closes on a quit, so every game writes
// its own line into LuaUI/Config/replay_marks.txt, "<start time, unix seconds>\t<game seconds>\t<ended 0|1>", every 30 game seconds, at
// game over and at the end. It also writes what happened in the match (ReplayEvents.h). The replay browser matches a demo to the nearest start time. Replays write nothing.
//
// Replaces:   code/LuaUI/Widgets/replay_marker.lua
// Switch:     mod option kt1_replaymark. Unsynced
// Reads:      the game frame

#include "Game/KT1/UI/ReplayMark/ReplayEvents.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"
#include "Game/KT1/Core/Common/Utf8File.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <ctime>
#include <fstream>

namespace KT1 {
namespace {

namespace M = HudMatch;

constexpr const char* FILE_PATH = "LuaUI/Config/replay_marks.txt";
constexpr size_t KEEP = 300;              // DESIGN: lines kept (oldest dropped)
constexpr float LOOK = 1.0f;              // DESIGN: seconds between two looks for events
constexpr float EVERY = 0.5f * 60.0f;            // DESIGN: game seconds

class ReplayMark final: public HudKit::Panel {
public:
	ReplayMark(): Panel(PanelInfo("ReplayMark", "LuaUI/Widgets/replay_marker.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {0, {{"callin", "GameOver", "over"}, {"shutdown", "", "write"}}};
	}
	void Update(float dt) override {
		const int frame = M::Frame();
		if (frame <= 0 || M::Replay()) return;
		const float second = M::FramesPerSecond();
		if (start == 0) start = static_cast<long long>(std::time(nullptr)) - static_cast<long long>(static_cast<float>(frame) / second);
		if (written < 0 || static_cast<float>(frame - written) >= EVERY * second) Write();
		since += dt;
		if (since >= LOOK) Events();
	}
	int Event(const std::string& name) override {
		if (name == "over") ended = true;
		if (!M::Replay()) {
			Write();
			Events();
		}
		return 0;
	}

private:
	void Events() {
		since = 0.0f;
		if (start == 0 || !ReplayEvents::Scan(events, beaten)) return;
		if (!ReplayEvents::Save(events, M::DemoName())) LOG("[REPLAY-MARK] cannot write %s", ReplayEvents::FILE_PATH);
	}
	void Write() {
		if (start == 0) return;
		const auto key = std::to_string(start);
		std::vector<std::string> lines;
		{
			std::ifstream in;
			::KT1::Core::Utf8File::OpenRead(in, dataDirsAccess.LocateFile(FILE_PATH, FileQueryFlags::WRITE));
			for (std::string line; std::getline(in, line);) {
				if (!line.empty() && line.back() == '\r') line.pop_back();
				const auto tab = line.find('\t');
				if (tab != std::string::npos && tab > 0 && line.substr(0, tab) != key) lines.push_back(line);
			}
		}
		if (lines.size() >= KEEP) lines.erase(lines.begin(), lines.end() - (KEEP - 1));
		FileSystem::CreateDirectory("LuaUI/Config");
		std::ofstream out;
		if (!::KT1::Core::Utf8File::OpenWrite(out, dataDirsAccess.LocateFile(FILE_PATH, FileQueryFlags::WRITE))) {
			LOG("[REPLAY-MARK] cannot write %s", FILE_PATH);
			return;
		}
		for (const auto& line: lines) out << line << '\n';
		out << key << '\t' << static_cast<int>(M::Seconds()) << '\t' << (ended ? 1 : 0) << '\n';
		if (written < 0) LOG("[REPLAY-MARK] first line written to %s, start %s", FILE_PATH, key.c_str());
		written = M::Frame();
	}

	long long start = 0;                  // unix seconds, 0: not known
	int written = -1;                     // the frame of the last line
	bool ended = false;
	float since = 0.0f;                   // the last look for events
	Core::HudSpecbar::Marks events;
	std::set<int> beaten;
};

} // namespace

KT1_REGISTER_SYSTEM(ReplayMark, 8091, ReplayMark)

} // namespace KT1
