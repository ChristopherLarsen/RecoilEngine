/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The player's key file: a Lua table as text, read without running it, and written as code/LuaUI/lib/profile_migrate.lua
// writes it (kind "keys", version 1). No engine include.

#ifndef KT1_CORE_HUD_ACTIONS_KEY_FILE_H
#define KT1_CORE_HUD_ACTIONS_KEY_FILE_H

#include "Keys.h"

#include <cstdlib>
#include <string_view>

namespace KT1::Core::HudActions {

constexpr int KEYS_VERSION = 1;           // DESIGN: profile_migrate.lua CURRENT.keys

// a table of strings, numbers, booleans and tables; other things make the file invalid
struct LuaValue {
	enum class Kind { Other, Number, String, Table } kind = Kind::Other;
	std::string text;                     // a string
	float number = 0;
	std::vector<std::pair<LuaValue, LuaValue>> entries;   // key, value
};

class LuaText {
public:
	explicit LuaText(std::string_view t): text(t) {}
	std::optional<LuaValue> Read() {
		if (!Word("return")) return std::nullopt;
		LuaValue out;
		if (!Value(out) || out.kind != LuaValue::Kind::Table) return std::nullopt;
		Space();
		if (at < text.size() && text[at] == ';') ++at;
		Space();
		return at == text.size() ? std::optional<LuaValue>(std::move(out)) : std::nullopt;
	}

private:
	static bool Name(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
	void Space() {
		while (at < text.size()) {
			if (std::isspace(static_cast<unsigned char>(text[at]))) ++at;
			else if (text.substr(at).starts_with("--")) at = std::min(text.find('\n', at), text.size());
			else return;
		}
	}
	bool Is(char c) {
		Space();
		if (at >= text.size() || text[at] != c) return false;
		++at;
		return true;
	}
	bool Word(std::string_view w) {
		Space();
		if (!text.substr(at).starts_with(w) || (at + w.size() < text.size() && Name(text[at + w.size()]))) return false;
		at += w.size();
		return true;
	}
	bool String(std::string& out) {
		const char quote = text[at++];
		while (at < text.size() && text[at] != quote) {
			if (text[at] == '\\') ++at;
			if (at < text.size()) out += text[at++];
		}
		return at < text.size() && text[at++] == quote;
	}
	bool Value(LuaValue& out) {
		Space();
		if (at >= text.size()) return false;
		if (text[at] == '"' || text[at] == '\'') {
			out.kind = LuaValue::Kind::String;
			return String(out.text);
		}
		if (Is('{')) return Table(out);
		if (Word("true") || Word("false") || Word("nil")) return true;
		const std::string rest(text.substr(at));
		char* end = nullptr;
		out.number = std::strtof(rest.c_str(), &end);
		if (end == rest.c_str()) return false;
		at += static_cast<size_t>(end - rest.c_str());
		out.kind = LuaValue::Kind::Number;
		return true;
	}
	bool Table(LuaValue& out) {
		out.kind = LuaValue::Kind::Table;
		float next = 1.0f;                // DESIGN: Lua's first place
		while (!Is('}')) {
			LuaValue key, value;
			const size_t from = at;
			if (Is('[')) {
				if (!Value(key) || !Is(']') || !Is('=')) return false;
			} else {
				Space();
				size_t end = at;
				while (end < text.size() && Name(text[end])) ++end;
				key.text = text.substr(at, end - at);
				at = end;
				if (!key.text.empty() && Is('=')) key.kind = LuaValue::Kind::String;
				else {
					at = from;
					key = {LuaValue::Kind::Number, {}, next++, {}};
				}
			}
			if (!Value(value)) return false;
			out.entries.emplace_back(std::move(key), std::move(value));
			if (!Is(',') && !Is(';')) return Is('}');
		}
		return true;
	}

	std::string_view text;
	size_t at = 0;
};

enum class FileState { MISSING, CURRENT, MIGRATED, NEWER, INVALID };   // the last two are kept as they are
struct KeyFile { FileState state = FileState::MISSING; std::map<std::string, Specs> keys; };

inline KeyFile ReadKeys(std::string_view text) {
	using K = LuaValue::Kind;
	const auto root = LuaText(text).Read();
	if (!root) return {FileState::INVALID, {}};
	float version = 0.0f;
	for (const auto& [k, v]: root->entries) {
		if (k.kind != K::String || k.text != "_v") continue;
		if (v.kind != K::Number || v.number < 0.0f || v.number != static_cast<float>(static_cast<int>(v.number))) return {FileState::INVALID, {}};
		version = v.number;
	}
	if (version > KEYS_VERSION) return {FileState::NEWER, {}};
	KeyFile out{version < KEYS_VERSION ? FileState::MIGRATED : FileState::CURRENT, {}};
	for (const auto& [k, v]: root->entries) {
		if (k.kind != K::String || k.text.starts_with("_")) continue;
		if (v.kind == K::String) out.keys[k.text] = {v.text};
		if (v.kind != K::Table) continue;
		std::map<float, std::string> list;
		for (const auto& [place, spec]: v.entries) if (place.kind == K::Number && spec.kind == K::String && !spec.text.empty()) list[place.number] = spec.text;
		auto& keys = out.keys[k.text];
		keys.clear();
		for (const auto& [place, spec]: list) keys.push_back(spec);
	}
	return out;
}
inline std::string WriteKeys(const std::map<std::string, Specs>& keys) {
	std::string out = "return {\n\t[\"_v\"] = " + std::to_string(KEYS_VERSION) + ",\n";
	const auto quote = [](const std::string& s) {
		std::string q = "\"";
		for (const char c: s) {
			if (c == '"' || c == '\\') q += '\\';
			q += c;
		}
		return q + "\"";
	};
	for (const auto& [id, specs]: keys) {
		out += "\t[" + quote(id) + "] = {";
		for (size_t i = 0; i < specs.size(); ++i) out += (i == 0 ? "\n" : "") + std::string("\t\t[") + std::to_string(i + 1) + "] = " + quote(specs[i]) + ",\n";
		out += specs.empty() ? "},\n" : "\t},\n";
	}
	return out + "}\n";
}

} // namespace KT1::Core::HudActions

#endif
