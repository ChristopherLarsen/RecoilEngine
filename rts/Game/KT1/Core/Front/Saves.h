/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the names of saved games and the note beside one (code/LuaUI/hud/save_rules.lua, the savemeta kind of
// LuaUI/lib/profile_migrate.lua). No engine include.

#ifndef KT1_CORE_FRONT_SAVES_H
#define KT1_CORE_FRONT_SAVES_H

#include "Launch.h"
#include <string_view>
#include <vector>

namespace KT1::Core::Front {

constexpr const char* QUICK_SAVE = "quicksave";   // DESIGN: the quick save's file name

// The browser scans the absolute write directory. Profiles and commands use relative names.
inline std::vector<std::string> DialogFiles(const std::string& dir, const std::vector<std::string>& files, const std::string& recording = {}) {
	std::vector<std::string> out;
	for (const auto& file: files) {
		const auto name = file.substr(file.find_last_of("/\\") + 1);
		if (name.empty() || name == recording) continue;
		out.push_back(dir + name);
	}
	return out;
}

struct Saves {
	static constexpr size_t LONGEST = 30;         // KT1 lint: allow frame-literal letters (REQ #31)
	// why a name cannot be used, empty: it can (REQ #31)
	static std::string Wrong(const std::string& name) {
		if (name.empty()) return "empty";
		if (name.size() > LONGEST) return "long";
		const auto edge = [](char c) { return c == ' ' || c == '.'; };
		if (edge(name.front()) || edge(name.back())) return "edge";
		if (name.find_first_of("/\\:*?<>|\"'.") != std::string::npos) return "chars";
		for (const unsigned char c: name)
			if (c == ';' || c < 32 || c == 127) return "chars"; // command and setup file delimiters
		if (name.find(' ') != std::string::npos) return "space";   // DESIGN: the engine takes the name as one console argument
		const auto base = Lower(name);
		for (const char* r: {"con", "prn", "aux", "nul"}) if (base == r) return "reserved";
		if (base.size() == 4 && (base.starts_with("com") || base.starts_with("lpt")) && std::isdigit(static_cast<unsigned char>(base[3])) != 0) return "reserved";
		return {};
	}
	// The default should work unchanged, even for a versioned map title.
	static std::string ReplaySuggestion(const std::string& map) {
		std::string name;
		for (const unsigned char c: map) {
			if (name.size() == LONGEST) break;
			if (std::isalnum(c) || c == '-' || c == '_') name += static_cast<char>(c);
			else if (!name.empty() && name.back() != '_') name += '_';
		}
		while (!name.empty() && name.back() == '_') name.pop_back();
		return Wrong(name).empty() ? name : "Replay";
	}
	// A locked save must keep both its build stamp and its UI state.
	static bool Remove(const std::string& path, const auto& erase) {
		if (!path.ends_with(".ssf") || !erase(path, true)) return false;
		const auto base = path.substr(0, path.size() - std::string_view(".ssf").size());
		const bool meta = erase(base + ".meta.lua", false);
		return erase(base + ".ui.lua", false) && meta;
	}
	// #32: single player only, and no save after the end
	static bool CanSave(bool several, bool ended, bool replay) { return !several && !ended && !replay; }
	static bool CanLoad(bool several, bool replay) { return !several && !replay; }
};

// what wrote a save: an engine save loads only in the same build
struct SaveNote {
	static constexpr int VERSION = 1;             // profile_migrate.lua CURRENT.savemeta
	std::string game, version, engine;
	std::string Write() const {
		Value t = Value::Table();
		t.Set(Value("game"), Value(game));
		t.Set(Value("version"), Value(version));
		t.Set(Value("engine"), Value(engine));
		t.Set(Value("_v"), Value(VERSION));
		return WriteTable(t);
	}
	// no note: nothing is known, the engine decides
	bool Fits(const std::optional<std::string>& text) const {
		if (!text) return true;
		const auto note = LuaReader::Read(*text);
		if (!note || !note->IsTable()) return false;
		const Value stamp = note->At(Value("_v"));
		if (!stamp.IsNil() && (stamp.kind != Value::Kind::Number || stamp.n < 0.0f || stamp.n > VERSION || stamp.n != std::floor(stamp.n))) return false;
		for (const auto& [key, mine]: {std::pair{"game", &game}, std::pair{"version", &version}, std::pair{"engine", &engine}}) {
			const Value v = note->At(Value(key));
			if (v.IsNil()) continue;
			const std::string saved = v.Text();
			// a headless build and a windowed one of the same version write the same saves
			if (&*mine == &engine ? BuildStamp::PlainVersion(saved) != BuildStamp::PlainVersion(*mine) : saved != *mine) return false;
		}
		return true;
	}
};

} // namespace KT1::Core::Front

#endif
