/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: structure and factory templates: names, icons, keys, the message to allies, another faction's equivalents and the stored
// form (hud_templates.lua, tpl_manage.lua; UIA-048, BLD-TPL). Engine-free.

#ifndef KT1_CORE_HUDTEMPLATES_TEMPLATES_H
#define KT1_CORE_HUDTEMPLATES_TEMPLATES_H

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace KT1::Core::HudTemplates {

constexpr size_t NAME_MAX_CHARS = 24;     // DESIGN (2026-11-07): longest template name
constexpr int MAX_SEND = 20;              // REQ BLD-TPL: the owner's "up to about 20 structures"
constexpr char FIELD = '\x1f', RECORD = '\x1e';   // DESIGN: the stored form's separators
inline const std::string PREFIX = "tpl1"; // the message header of a sent template

// as the original, factory templates are off until the player turns them on
inline bool FactoryTemplatesOn(std::optional<bool> stored) { return stored.value_or(false); }

struct Part { std::string name; int dx = 0, dz = 0, facing = 0, n = 1; };   // n: a factory template's run
// The structures are already snapped. Their centres need not fall on the same grid.
inline int Offset(float delta) { return static_cast<int>(std::lround(delta)); }
struct Template {
	int handle = 0;                       // this match's
	bool prod = false;                    // a factory template
	std::string name, faction, icon, key, from;
	std::vector<Part> parts;
};

inline std::vector<std::string> Split(const std::string& text, char at) {
	std::vector<std::string> out(1);
	for (const char c: text) {
		if (c == at) out.emplace_back();
		else out.back() += c;
	}
	return out;
}
// no field separators, spaces trimmed and collapsed, cut; nothing left: none
inline std::optional<std::string> CleanName(const std::string& text) {
	std::string out;
	for (const char raw: text) {
		const auto u = static_cast<unsigned char>(raw);
		const bool space = raw == '|' || raw == ';' || raw == ',' || u <= ' ' || u == 127;   // DESIGN: the delete character is a control
		if (!space) out += raw;
		else if (!out.empty() && out.back() != ' ') out += ' ';
	}
	if (!out.empty() && out.back() == ' ') out.pop_back();
	size_t chars = 0;
	for (size_t i = 0; i < out.size(); ++i) {
		if ((static_cast<unsigned char>(out[i]) & 0xc0) == 0x80) continue;
		if (chars++ == NAME_MAX_CHARS) { out.resize(i); break; }
	}
	if (!out.empty() && out.back() == ' ') out.pop_back();
	if (out.empty()) return std::nullopt;
	return out;
}
inline bool Rename(Template& t, const std::string& input) {
	const auto name = CleanName(input);
	if (!name || *name == t.name) return false;
	t.name = *name;
	return true;
}

inline std::vector<std::string> IconChoices(const Template& t) {   // each unit of it once, in order
	std::vector<std::string> out;
	for (const auto& p: t.parts) if (std::find(out.begin(), out.end(), p.name) == out.end()) out.push_back(p.name);
	return out;
}
inline std::string IconOf(const Template& t) {     // the chosen one, else the first; empty: none
	const auto c = IconChoices(t);
	if (!t.icon.empty() && std::find(c.begin(), c.end(), t.icon) != c.end()) return t.icon;
	return c.empty() ? std::string() : c.front();
}
inline void NextIcon(Template& t) {
	const auto c = IconChoices(t);
	const auto at = std::find(c.begin(), c.end(), IconOf(t));
	if (at != c.end()) t.icon = c[(static_cast<size_t>(at - c.begin()) + 1) % c.size()];
}
// one letter or digit, lower case; empty clears it; none: refused
inline std::optional<std::string> CleanKey(const std::string& text) {
	if (text.empty()) return text;
	char c = text[0];
	if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	if (text.size() != 1 || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return std::nullopt;
	return std::string(1, c);
}

using List = std::vector<Template>;
struct Keyed { bool ok = false; std::string lost; };       // lost: the template of the same list that held the key
// one key, one template across both lists
inline Keyed SetKey(List& all, int handle, const std::string& text) {
	const auto key = CleanKey(text);
	if (!key) return {};
	Keyed out{true, {}};
	const auto it = std::find_if(all.begin(), all.end(), [&](const Template& t) { return t.handle == handle; });
	if (it == all.end()) return {};
	if (!key->empty()) {
		for (auto& o: all) {
			if (o.handle == handle || o.key != *key) continue;
			if (o.prod == it->prod) out.lost = o.name;
			o.key.clear();
		}
	}
	it->key = *key;
	return out;
}

inline std::string PartsText(const Template& t) {
	std::string out;
	for (const auto& p: t.parts) {
		if (!out.empty()) out += ';';
		out += p.name + "," + (t.prod ? std::to_string(p.n) : std::to_string(p.dx) + "," + std::to_string(p.dz) + "," + std::to_string(p.facing));
	}
	return out;
}
inline std::optional<int> Whole(const std::string& text, bool sign) {
	const size_t from = sign && !text.empty() && text[0] == '-' ? 1 : 0;
	if (text.size() == from || text.size() > 9) return std::nullopt;   // DESIGN: digits an int holds
	for (size_t i = from; i < text.size(); ++i) if (text[i] < '0' || text[i] > '9') return std::nullopt;
	return std::atoi(text.c_str());
}
inline std::optional<std::vector<Part>> ReadParts(const std::string& text, bool prod, size_t most) {
	std::vector<Part> out;
	for (const auto& part: Split(text, ';')) {
		if (part.empty()) continue;
		const auto f = Split(part, ',');
		Part p;
		p.name = f[0];
		const bool word = !p.name.empty() && std::all_of(p.name.begin(), p.name.end(), [](char c) {
			return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
		});
		if (!word || f.size() != (prod ? 2 : 4)) return std::nullopt;   // DESIGN: the fields
		if (prod) {
			const auto n = Whole(f[1], false);
			if (!n || *n == 0) return std::nullopt;
			p.n = *n;
		} else {
			const auto dx = Whole(f[1], true), dz = Whole(f[2], true), facing = Whole(f[3], false);   // DESIGN: the fields
			if (!dx || !dz || !facing || *facing > 3 || f[3].size() != 1) return std::nullopt;   // DESIGN: quarter turns
			p.dx = *dx; p.dz = *dz; p.facing = *facing;
		}
		out.push_back(std::move(p));
		if (out.size() > most) return std::nullopt;
	}
	return out;
}

// the message to allies; none and a reason when it is too large
inline std::optional<std::string> Encode(const Template& t, std::string& why) {
	if (t.parts.empty()) { why = "nothing to send"; return std::nullopt; }
	long long total = 0;
	for (const auto& p: t.parts) total += t.prod ? p.n : 1;
	if (total > MAX_SEND) {
		why = "more than " + std::to_string(MAX_SEND) + (t.prod ? " items" : " structures");
		return std::nullopt;
	}
	return PREFIX + "|" + (t.prod ? "p" : "s") + "|" + CleanName(t.name).value_or("template") + "|" + t.faction + "|" + PartsText(t);
}
inline std::optional<Template> Decode(const std::string& msg) {
	const auto f = Split(msg, '|');
	enum { HEAD, KIND, NAME, FACTION, BODY, FIELDS };
	if (f.size() < FIELDS || f[HEAD] != PREFIX || (f[KIND] != "s" && f[KIND] != "p")) return std::nullopt;
	Template t;
	t.prod = f[KIND] == "p";
	t.name = CleanName(f[NAME]).value_or("template");
	t.faction = f[FACTION];
	const auto parts = f.size() == FIELDS ? ReadParts(f[BODY], t.prod, MAX_SEND) : std::nullopt;
	if (!parts || parts->empty()) return std::nullopt;
	int remaining = MAX_SEND;
	for (const auto& p: *parts) {
		if (p.n > remaining) return std::nullopt;   // count factory runs before the order list is expanded
		remaining -= p.n;
	}
	t.parts = *parts;
	return t;
}

// OPT-TPLFACTION: the parts for builders that can build the names; another faction's unit is replaced by what they can build of the
// same code ("T<tier>-<family>-<faction letter>"). None: a part has no equivalent
using CodeOf = std::function<std::string(const std::string&)>;
inline std::string Base(const std::string& code) {
	const auto n = code.size();
	return n > 2 && code[n - 2] == '-' && code[n - 1] >= 'A' && code[n - 1] <= 'Z' ? code.substr(0, n - 2) : std::string();   // DESIGN: the faction's two characters
}
inline std::optional<std::vector<Part>> Convert(const std::vector<Part>& parts, const std::set<std::string>& can, const CodeOf& codeOf, bool convert) {
	std::map<std::string, std::string> byBase;
	for (const auto& name: can) if (const auto b = Base(codeOf(name)); !b.empty()) byBase.emplace(b, name);
	auto out = parts;
	for (auto& p: out) {
		if (can.contains(p.name)) continue;
		const auto b = convert ? Base(codeOf(p.name)) : std::string();
		const auto it = byBase.find(b);
		if (b.empty() || it == byBase.end()) return std::nullopt;
		p.name = it->second;
	}
	return out;
}

// a received template gets a name free among its kind, the sender's mark, no key and no icon
inline void Receive(const List& all, Template& t, const std::string& from) {
	const auto base = t.name;
	const auto taken = [&](const std::string& s) {
		return std::any_of(all.begin(), all.end(), [&](const Template& o) { return o.prod == t.prod && o.name == s; });
	};
	for (int n = 2; taken(t.name); ++n) t.name = base + " (" + std::to_string(n) + ")";   // DESIGN: numbered from 2
	t.from = from;
	t.key.clear();
	t.icon.clear();
}

// the stored form of one kind's list
inline std::string Store(const List& all, bool prod) {
	std::string out;
	for (const auto& t: all) {
		if (t.prod != prod) continue;
		if (!out.empty()) out += RECORD;
		out += t.name + FIELD + t.faction + FIELD + t.icon + FIELD + t.key + FIELD + t.from + FIELD + PartsText(t);
	}
	return out;
}
// The HUD bridge unpacks this transient text into the profile's ordinary tables.
inline List StoredTemplates(const std::string& text, bool prod) {
	enum { TITLE, FACTION, ICON, KEY, FROM, PARTS, FIELDS };
	List out;
	for (const auto& row: Split(text, RECORD)) {
		const auto f = Split(row, FIELD);
		if (f.size() != FIELDS) continue;
		auto parts = ReadParts(f[PARTS], prod, std::string::npos);
		if (!parts || parts->empty()) continue;
		out.push_back({0, prod, f[TITLE], f[FACTION], f[ICON], f[KEY], f[FROM], std::move(*parts)});
	}
	return out;
}

} // namespace KT1::Core::HudTemplates

#endif
