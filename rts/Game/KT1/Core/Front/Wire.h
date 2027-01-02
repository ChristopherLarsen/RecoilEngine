/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the lobby's wire format (code/LuaUI/frontend/lobby/wire.lua; game-build docs/net/LOBBY.md): one JSON value
// a line. Strings, numbers, booleans, null, arrays and objects; nothing from the network is run. No engine include.

#ifndef KT1_CORE_FRONT_WIRE_H
#define KT1_CORE_FRONT_WIRE_H

#include "LuaText.h"

namespace KT1::Core::Front {

class Wire {
public:
	static std::string Encode(const Value& v) {
		switch (v.kind) {
			case Value::Kind::Nil: return "null";
			case Value::Kind::Bool: return v.b ? "true" : "false";
			case Value::Kind::Number: return v.s;
			case Value::Kind::String: return Text(v.s);
			case Value::Kind::Table: return Table(v);
		}
		return "null";
	}
	// nothing: not one whole value
	static std::optional<Value> Decode(std::string_view line) {
		if (line.size() > LONGEST) return std::nullopt;
		Wire w(line);
		Value out;
		if (!w.Any(out, 0)) return std::nullopt;
		w.Space();
		if (w.at < line.size()) return std::nullopt;
		return out;
	}

private:
	static constexpr size_t LONGEST = 65536;
	static constexpr int DEEPEST = 16;
	explicit Wire(std::string_view t): text(t) {}

	static std::string Text(const std::string& s) {
		std::string out = "\"";
		for (const char c: s) {
			const auto u = static_cast<unsigned char>(c);
			if (c == '"' || c == '\\') (out += '\\') += c;
			else if (c == '\n') out += "\\n";
			else if (c == '\r') out += "\\r";
			else if (c == '\t') out += "\\t";
			else if (u < 32 || u == 127) {
				char code[8];
				std::snprintf(code, sizeof(code), "\\u%04x", u);
				out += code;
			} else out += c;
		}
		return out + "\"";
	}
	static std::string Table(const Value& v) {
		std::string out;
		const int n = v.Length();
		if (n == static_cast<int>(v.entries.size())) {
			for (int i = 1; i <= n; ++i) out += (i > 1 ? "," : "") + Encode(v.At(i));
			return "[" + out + "]";
		}
		std::vector<std::pair<std::string, const Value*>> keys;
		for (const auto& [key, value]: v.entries) keys.emplace_back(key.Text(), &value);
		std::sort(keys.begin(), keys.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
		for (const auto& [key, value]: keys) out += (out.empty() ? "" : ",") + Text(key) + ":" + Encode(*value);
		return "{" + out + "}";
	}

	void Space() {
		while (at < text.size() && std::string_view(" \t\r\n").find(text[at]) != std::string_view::npos) ++at;
	}
	bool Is(char c) {
		Space();
		if (at >= text.size() || text[at] != c) return false;
		++at;
		return true;
	}
	bool Word(std::string_view w) {
		if (!text.substr(at).starts_with(w)) return false;
		at += w.size();
		return true;
	}
	bool Quoted(std::string& out) {                  // at: after the quote
		while (at < text.size()) {
			const char c = text[at++];
			if (c == '"') return true;
			if (c != '\\') {
				out += c;
				continue;
			}
			if (at >= text.size()) return false;
			const char n = text[at++];
			if (n == 'u') {
				const std::string digits(text.substr(at, 4));
				char* end = nullptr;
				const long code = std::strtol(digits.c_str(), &end, 16);
				out += !digits.empty() && *end == '\0' && code >= 0 && code < 128 ? static_cast<char>(code) : '?';
				at = std::min(at + 4, text.size());
			} else out += n == 'n' ? '\n' : n == 'r' ? '\r' : n == 't' ? '\t' : n == 'b' ? '\b' : n == 'f' ? '\f' : n;
		}
		return false;
	}
	bool Object(Value& out, int depth) {
		out = Value::Table();
		if (Is('}')) return true;
		while (true) {
			std::string key;
			Value value;
			if (!Is('"') || !Quoted(key) || !Is(':') || !Any(value, depth + 1)) return false;
			if (out.entries.size() >= MOST) return false;
			out.Set(Value(key), std::move(value));
			if (Is('}')) return true;
			if (!Is(',')) return false;
		}
	}
	static constexpr int MOST = 256;   // DESIGN: entries of one list or object; a longer one from the network would hold up the window
	bool Array(Value& out, int depth) {
		out = Value::Table();
		if (Is(']')) return true;
		int n = 0;
		while (true) {
			Value value;
			if (!Any(value, depth + 1)) return false;
			if (n >= MOST) return false;
			if (!value.IsNil()) out.entries.emplace_back(Value(++n), std::move(value));
			if (Is(']')) return true;
			if (!Is(',')) return false;
		}
	}
	bool Digits() {
		const size_t from = at;
		while (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at])) != 0) ++at;
		return at > from;
	}
	bool Number(Value& out) {
		const size_t start = at;
		if (text[at] == '-') ++at;
		if (!Digits()) return false;
		if (at < text.size() && text[at] == '.') {
			++at;
			Digits();
		}
		if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
			++at;
			if (at < text.size() && (text[at] == '+' || text[at] == '-')) ++at;
			if (!Digits()) return false;
		}
		out = Value::Float(std::strtof(std::string(text.substr(start, at - start)).c_str(), nullptr));
		return std::isfinite(out.n);
	}
	bool Any(Value& out, int depth) {
		Space();
		if (depth > DEEPEST || at >= text.size()) return false;
		if (Is('{')) return Object(out, depth);
		if (Is('[')) return Array(out, depth);
		if (Is('"')) {
			out = Value("");
			return Quoted(out.s);
		}
		if (Word("true")) return out = Value(true), true;
		if (Word("false")) return out = Value(false), true;
		if (Word("null")) return out = Value(), true;
		return Number(out);
	}

	std::string_view text;
	size_t at = 0;
};

} // namespace KT1::Core::Front

#endif
