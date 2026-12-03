/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: a stored Lua table (the HUD profile) as a tree: read from its text without running it, and written as
// code/LuaUI/lib/profile_migrate.lua writes it (sorted keys, tabs). No engine include.

#ifndef KT1_CORE_FRONT_LUA_TEXT_H
#define KT1_CORE_FRONT_LUA_TEXT_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::Front {

struct Value {
	enum class Kind { Nil, Bool, Number, String, Table };
	Kind kind = Kind::Nil;
	bool b = false;
	float n = 0.0f;
	std::string s;                                  // a string; a number as its text
	std::vector<std::pair<Value, Value>> entries;   // a table: key, value

	Value() = default;
	Value(bool v): kind(Kind::Bool), b(v) {}
	Value(int v): kind(Kind::Number), n(static_cast<float>(v)), s(std::to_string(v)) {}
	Value(std::string v): kind(Kind::String), s(std::move(v)) {}
	Value(const char* v): kind(Kind::String), s(v) {}
	static Value Table() {
		Value v;
		v.kind = Kind::Table;
		return v;
	}
	static Value Float(float f) {
		Value v;
		v.kind = Kind::Number;
		v.n = f;
		char text[64];
		if (f == std::floor(f) && std::fabs(f) < 1e7f) std::snprintf(text, sizeof(text), "%d", static_cast<int>(f));
		else std::snprintf(text, sizeof(text), "%.9g", f);   // round-trips a float
		v.s = text;
		return v;
	}

	bool IsNil() const { return kind == Kind::Nil; }
	bool IsTable() const { return kind == Kind::Table; }
	bool Truthy() const { return kind != Kind::Nil && !(kind == Kind::Bool && !b); }
	// Lua ==, but tables by content
	bool operator==(const Value& o) const {
		if (kind != o.kind) return false;
		switch (kind) {
			case Kind::Nil: return true;
			case Kind::Bool: return b == o.b;
			case Kind::Number: return n == o.n;
			case Kind::String: return s == o.s;
			case Kind::Table: return entries == o.entries;
		}
		return false;
	}
	std::string Text() const {                      // tostring
		switch (kind) {
			case Kind::Nil: return "nil";
			case Kind::Bool: return b ? "true" : "false";
			case Kind::Table: return "table";
			default: return s;
		}
	}
	int Int(int def) const {
		if (kind == Kind::Number) return static_cast<int>(n);
		if (kind != Kind::String) return def;
		char* end = nullptr;
		const float f = std::strtof(s.c_str(), &end);
		return end == s.c_str() ? def : static_cast<int>(f);
	}
	std::string Str(const std::string& def = {}) const { return kind == Kind::String ? s : def; }

	const Value* Find(const Value& key) const {
		for (const auto& [k, v]: entries) if (k == key) return &v;
		return nullptr;
	}
	const Value& At(const Value& key) const {
		static const Value nil;
		const auto* v = Find(key);
		return v == nullptr ? nil : *v;
	}
	void Set(const Value& key, Value value) {       // nil takes the key out
		for (auto it = entries.begin(); it != entries.end(); ++it) {
			if (!(it->first == key)) continue;
			if (value.IsNil()) entries.erase(it);
			else it->second = std::move(value);
			return;
		}
		if (!value.IsNil()) entries.emplace_back(key, std::move(value));
	}
	int Length() const {                            // # of a list
		int i = 0;
		while (Find(Value(i + 1)) != nullptr) ++i;
		return i;
	}
};

class LuaReader {
public:
	// "return { ... }": the table, or nothing when the text is anything else
	static std::optional<Value> Read(std::string_view text) {
		LuaReader r(text);
		Value out;
		if (!r.Word("return") || !r.Any(out, 0) || !out.IsTable()) return std::nullopt;
		r.Is(';');
		r.Space();
		if (r.at != text.size()) return std::nullopt;
		return out;
	}

private:
	explicit LuaReader(std::string_view t): text(t) {}
	static constexpr int DEEPEST = 64;              // DESIGN: a stored table nests a few levels
	static bool NameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; }
	static bool Digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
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
		if (!text.substr(at).starts_with(w) || (at + w.size() < text.size() && NameChar(text[at + w.size()]))) return false;
		at += w.size();
		return true;
	}
	bool Quoted(std::string& out) {
		const char quote = text[at++];
		while (at < text.size() && text[at] != quote) {
			if (text[at] != '\\') {
				out += text[at++];
				continue;
			}
			if (++at >= text.size()) return false;
			if (Digit(text[at])) {
				int code = 0;
				for (int i = 0; i < 3 && at < text.size() && Digit(text[at]); ++i) code = code * 10 + (text[at++] - '0');
				out += static_cast<char>(code);
				continue;
			}
			const char c = text[at++];
			out += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c;
		}
		if (at >= text.size()) return false;
		++at;
		return true;
	}
	bool Any(Value& out, int depth) {
		Space();
		if (at >= text.size() || depth > DEEPEST) return false;
		if (text[at] == '"' || text[at] == '\'') {
			out = Value(std::string());
			return Quoted(out.s);
		}
		if (Is('{')) return Fields(out, depth);
		if (Word("true")) return out = Value(true), true;
		if (Word("false")) return out = Value(false), true;
		if (Word("nil")) return out = Value(), true;
		const std::string rest(text.substr(at, 64));
		char* end = nullptr;
		const float n = std::strtof(rest.c_str(), &end);
		if (end == rest.c_str()) return false;
		out = Value::Float(n);
		out.s = rest.substr(0, end - rest.c_str());
		at += end - rest.c_str();
		return true;
	}
	bool Key(Value& key, int depth, int& next) {
		if (Is('[')) return Any(key, depth + 1) && !key.IsNil() && Is(']') && Is('=');
		Space();
		const size_t start = at;
		size_t end = at;
		while (end < text.size() && NameChar(text[end])) ++end;
		if (end > start && !Digit(text[start])) {
			at = end;
			if (Is('=')) {
				key = Value(std::string(text.substr(start, end - start)));
				return true;
			}
			at = start;
		}
		key = Value(next++);
		return true;
	}
	bool Fields(Value& out, int depth) {
		out = Value::Table();
		int next = 1;
		while (!Is('}')) {
			Value key, value;
			if (!Key(key, depth, next) || !Any(value, depth + 1)) return false;
			out.Set(key, std::move(value));
			if (!Is(',') && !Is(';')) return Is('}');
		}
		return true;
	}

	std::string_view text;
	size_t at = 0;
};

// string.format("%q")
inline std::string Quote(const std::string& s) {
	std::string out = "\"";
	for (const char c: s) {
		switch (c) {
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\\n"; break;
			case '\r': out += "\\r"; break;
			case '\0': out += "\\000"; break;
			default: out += c;
		}
	}
	return out + "\"";
}

inline std::string WriteValue(const Value& v, const std::string& indent = {}) {
	if (v.kind == Value::Kind::String) return Quote(v.s);
	if (!v.IsTable()) return v.Text();
	if (v.entries.empty()) return "{}";
	auto sorted = v.entries;
	std::stable_sort(sorted.begin(), sorted.end(), [](const auto& x, const auto& y) {   // by type name, then by key
		const Value& a = x.first;
		const Value& b = y.first;
		if (a.kind != b.kind) return a.kind < b.kind;   // boolean, number, string
		if (a.kind == Value::Kind::Number) return a.n < b.n;
		return a.s < b.s;
	});
	const std::string pad = indent + "\t";
	std::string out = "{\n";
	bool first = true;
	for (const auto& [key, value]: sorted) {
		if (!first) out += ",\n";
		first = false;
		out += pad + "[" + (key.kind == Value::Kind::String ? Quote(key.s) : key.Text()) + "] = " + WriteValue(value, pad);
	}
	return out + ",\n" + indent + "}";
}

inline std::string WriteTable(const Value& v) { return "return " + WriteValue(v) + "\n"; }

} // namespace KT1::Core::Front

#endif
