/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the game's command line (port leaf 26-056): start straight into a map, host or join a game, play a replay,
// load a save, or run windowed at a size. Switches are "--name value", "--name=value" or "/name value". No engine include.

#ifndef KT1_CORE_FRONT_CMD_LINE_H
#define KT1_CORE_FRONT_CMD_LINE_H

#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace KT1::Core::Front {

enum class StartKind { Menu, Map, Host, Join, Replay, Load };

struct CmdLine {
	StartKind kind = StartKind::Menu;
	std::string map;                 // Map: the skirmish map; Host: the map to host
	std::string target;              // Join: the address; Replay and Load: the file
	bool windowed = false, fullscreen = false;
	int width = 0, height = 0;       // 0: not given
	bool skipIntro = false;
	std::vector<std::string> unknown;  // kept, never fatal
	std::string error;               // empty: the line is usable

	// a lone width asks for a 16:9 window
	int HeightOrDefault() const { return height > 0 ? height : (width > 0 ? width * 9 / 16 : 0); }
};

inline bool AllDigits(const std::string& s) {
	if (s.empty()) return false;
	for (const char c: s) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
	return true;
}

inline CmdLine ParseCmdLine(const std::vector<std::string>& args) {
	CmdLine out;
	int exclusive = 0;
	for (size_t i = 0; i < args.size(); ++i) {
		std::string a = args[i];
		if (a.size() < 2 || (a[0] != '-' && a[0] != '/')) {
			out.unknown.push_back(a);
			continue;
		}
		a.erase(0, a[0] == '-' && a.size() > 1 && a[1] == '-' ? 2 : 1);
		std::string value;
		bool inline_ = false;
		if (const size_t eq = a.find('='); eq != std::string::npos) {
			value = a.substr(eq + 1);
			a.erase(eq);
			inline_ = true;
		}
		for (char& c: a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		auto take = [&]() -> bool {
			if (inline_) return true;
			if (i + 1 >= args.size()) return false;
			value = args[++i];
			return true;
		};
		auto need = [&](std::string& into, StartKind kind, bool counts) {
			if (!take() || value.empty()) {
				if (out.error.empty()) out.error = "cmdline.missing_value:" + a;
				return;
			}
			into = value;
			if (counts) {
				out.kind = kind;
				++exclusive;
			}
		};
		if (a == "map") {
			need(out.map, StartKind::Map, false);
			if (out.kind == StartKind::Menu && !out.map.empty()) out.kind = StartKind::Map;
		} else if (a == "host") {
			out.kind = StartKind::Host;
			++exclusive;
		} else if (a == "join") need(out.target, StartKind::Join, true);
		else if (a == "replay") need(out.target, StartKind::Replay, true);
		else if (a == "load") need(out.target, StartKind::Load, true);
		else if (a == "windowed") out.windowed = true;
		else if (a == "fullscreen") out.fullscreen = true;
		else if (a == "skip-intro") out.skipIntro = true;
		else if (a == "width" || a == "height") {
			std::string number;
			need(number, StartKind::Menu, false);
			if (!number.empty() && !AllDigits(number)) {
				if (out.error.empty()) out.error = "cmdline.bad_number:" + a;
			} else if (!number.empty()) (a == "width" ? out.width : out.height) = std::atoi(number.c_str());
		} else out.unknown.push_back(args[i]);
	}
	if (out.error.empty() && exclusive > 1) out.error = "cmdline.one_start";
	if (out.error.empty() && out.windowed && out.fullscreen) out.error = "cmdline.window_mode";
	if (out.error.empty() && out.height > 0 && out.width == 0) out.error = "cmdline.height_needs_width";
	return out;
}

} // namespace KT1::Core::Front

#endif
