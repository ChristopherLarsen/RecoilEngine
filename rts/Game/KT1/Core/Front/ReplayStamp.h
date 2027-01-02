/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: a replay plays with the versions it recorded (port row 25-004, MCH-008). The stamp is what the demo header
// already holds for good: the engine's version string (DemoFileHeader::versionString) and the start script's gametype.
// The resolver finds an installed engine folder of that version; the plan says whether this engine plays it, another
// installed engine is started with it, or it is refused. No engine include.

#ifndef KT1_CORE_FRONT_REPLAY_STAMP_H
#define KT1_CORE_FRONT_REPLAY_STAMP_H

#include "Demo.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::Front {

// the versions a recording was made with; its text form is one line, "kt1-replay-stamp/1|<engine>|<game>"
struct ReplayStamp {
	static constexpr const char* TAG = "kt1-replay-stamp/1";   // DESIGN: the form's name and revision
	std::string engine, game;                                  // game: "" when the script named none

	static std::optional<ReplayStamp> Of(const DemoInfo& info) {
		if (info.engine.empty()) return std::nullopt;
		return ReplayStamp{info.engine, info.game};
	}
	std::string Write() const { return std::string(TAG) + "|" + engine + "|" + game; }
	static std::optional<ReplayStamp> Read(std::string_view text) {
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.remove_suffix(1);
		const std::string_view tag(TAG);
		if (!text.starts_with(tag) || text.size() <= tag.size() || text[tag.size()] != '|') return std::nullopt;
		text.remove_prefix(tag.size() + 1);
		const size_t bar = text.find('|');
		if (bar == std::string_view::npos || bar == 0 || text.find('|', bar + 1) != std::string_view::npos) return std::nullopt;
		return ReplayStamp{std::string(text.substr(0, bar)), std::string(text.substr(bar + 1))};
	}
	// the commit in "<tag>-<n>-g<hex>[ <branch>]"; "" when the version names none
	std::string Commit() const {
		const size_t end = std::min(engine.find(' '), engine.size());
		const size_t g = engine.rfind("-g", end);
		if (g == std::string::npos || g + 2 >= end) return {};
		const std::string hex = engine.substr(g + 2, end - g - 2);
		for (const char c: hex) if (std::isxdigit(static_cast<unsigned char>(c)) == 0) return {};
		return Lower(hex);
	}
	bool operator==(const ReplayStamp&) const = default;
};

// an installed engine: its folder name and, when the folder has one, its version file's text (VERSION_FILE)
struct EngineFolder {
	std::string name, version;
};
inline constexpr const char* VERSION_FILE = "kt1-engine-version.txt";   // DESIGN: written by an install, one line
inline constexpr const char* FOLDER_PREFIX = "recoil-fork-";            // DESIGN: engine/recoil-fork-<commit>

inline std::string Trimmed(std::string s) {
	while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) s.pop_back();
	size_t a = 0;
	while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
	return s.substr(a);
}
// the folder that runs the stamp's engine: a version file saying exactly that version first; else the one folder named
// after the stamp's commit (and with no version file saying otherwise). None when unknown or ambiguous.
inline std::optional<std::string> ResolveEngine(const ReplayStamp& stamp, const std::vector<EngineFolder>& folders) {
	for (const auto& f: folders) if (!f.version.empty() && Trimmed(f.version) == stamp.engine) return f.name;
	const auto commit = stamp.Commit();
	if (commit.size() < 7) return std::nullopt;                 // DESIGN: git's shortest abbreviation in the stamp
	std::optional<std::string> found;
	for (const auto& f: folders) {
		if (!f.name.starts_with(FOLDER_PREFIX) || !f.version.empty()) continue;
		const auto hex = Lower(f.name.substr(std::string_view(FOLDER_PREFIX).size()));
		if (hex.size() < 7 || !(hex.starts_with(commit) || commit.starts_with(hex))) continue;   // DESIGN: 7 as above
		if (found) return std::nullopt;                          // two folders claim it
		found = f.name;
	}
	return found;
}

// what the replays screen does with a recording
struct ReplayPlan {
	enum class Kind { Here, Relaunch, Refuse };
	Kind kind = Kind::Refuse;
	std::string folder;                   // Relaunch: the engine folder to start
	std::string failed;                   // Refuse: as DemoDecision::failed
};
// decided: Decide()'s verdict for this engine; engineFolder: ResolveEngine's; gameInstalled: the recorded game is installed
inline ReplayPlan PlanReplay(const DemoDecision& decided, const std::optional<std::string>& engineFolder, bool gameInstalled) {
	if (decided.outcome != DemoDecision::Outcome::Refuse) return {ReplayPlan::Kind::Here, "", ""};
	if (decided.failed == "game") return gameInstalled ? ReplayPlan{ReplayPlan::Kind::Here, "", ""} : ReplayPlan{ReplayPlan::Kind::Refuse, "", "game"};
	// another rate is another engine: the recorded one plays it when it is installed
	if ((decided.failed == "engine" || decided.failed == "rate") && engineFolder) {
		if (!gameInstalled) return {ReplayPlan::Kind::Refuse, "", "game"};
		return {ReplayPlan::Kind::Relaunch, *engineFolder, ""};
	}
	// "amounts" too: its engine may be installed, but the game data of its time is not
	return {ReplayPlan::Kind::Refuse, "", decided.failed};
}

// the command line of the engine started with the replay: the same data folder and settings, the script last
inline std::vector<std::string> RelaunchArgs(const std::string& exe, const std::string& writeDir, const std::string& config, const std::string& script) {
	std::vector<std::string> out{exe, "--isolation", "--write-dir", writeDir};
	if (!config.empty()) {
		out.push_back("--config");
		out.push_back(config);
	}
	out.push_back(script);
	return out;
}

} // namespace KT1::Core::Front

#endif
