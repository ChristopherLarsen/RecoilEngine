/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What happened in a match (a commander lost, an army beaten), found as it is played or watched. A recording holds orders and no
// events, so a match writes them to LuaUI/Config/replay_events.txt, a line "<recording>|<second>:<kind>:<army>,...", for the replay bar.

#ifndef KT1_UI_REPLAY_EVENTS_H
#define KT1_UI_REPLAY_EVENTS_H

#include "Game/KT1/Core/Common/Utf8File.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"

#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace KT1::ReplayEvents {

constexpr const char* FILE_PATH = "LuaUI/Config/replay_events.txt";
constexpr size_t KEEP = 300;              // DESIGN: matches kept (oldest dropped)

// true: something new
inline bool Scan(Core::HudSpecbar::Marks& marks, std::set<int>& beaten) {
	namespace M = HudMatch;
	bool added = false;
	const auto count = M::GameParam("st_cmdkills");
	for (int i = 1; i <= static_cast<int>(M::Float(count, 0.0f)); ++i) {
		const auto value = M::String(M::GameParam(("st_cmdkill_" + std::to_string(i)).c_str()));
		int frame = 0, victim = 0;
		if (std::sscanf(value.c_str(), "%d,%d", &frame, &victim) == 2) added |= marks.Add(frame / M::FramesPerSecond(), "commander", victim);   // DESIGN: argument place or text format
	}
	for (const auto& army: M::Armies()) {
		if (army.gaia || !army.dead || !beaten.insert(army.team).second) continue;
		added |= marks.Add(M::Seconds(), "army", army.team);
	}
	return added;
}

// the lines of every recording but `but`
inline std::vector<std::string> Lines(const std::string& but) {
	std::vector<std::string> out;
	std::ifstream in;
	Core::Utf8File::OpenRead(in, dataDirsAccess.LocateFile(FILE_PATH, FileQueryFlags::WRITE));
	for (std::string line; std::getline(in, line);) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		const auto bar = line.find('|');
		if (bar != std::string::npos && bar > 0 && line.substr(0, bar) != but) out.push_back(line);
	}
	return out;
}
inline void Load(Core::HudSpecbar::Marks& marks, const std::string& path) {
	const auto name = path.substr(path.find_last_of("/\\") + 1);
	if (name.empty()) return;
	for (const auto& line: Lines({})) marks.Load(line, name);
}
inline bool Save(const Core::HudSpecbar::Marks& marks, const std::string& name) {
	if (name.empty()) return true;        // no recording is made
	auto lines = Lines(name);
	if (lines.size() >= KEEP) lines.erase(lines.begin(), lines.end() - (KEEP - 1));
	FileSystem::CreateDirectory("LuaUI/Config");
	std::ofstream out;
	if (!Core::Utf8File::OpenWrite(out, dataDirsAccess.LocateFile(FILE_PATH, FileQueryFlags::WRITE))) return false;
	for (const auto& line: lines) out << line << '\n';
	out << marks.Saved(name) << '\n';
	return true;
}

} // namespace KT1::ReplayEvents

#endif
