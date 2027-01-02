/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: structure and factory templates: names, icons, keys, the message to allies, another faction's equivalents and the stored
// form (hud_templates.lua, tpl_manage.lua; UIA-048, BLD-TPL). Engine-free.

#ifndef KT1_CORE_HUDTEMPLATES_TEMPLATES_H
#define KT1_CORE_HUDTEMPLATES_TEMPLATES_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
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
inline const std::string PREFIX = "tpl2"; // the message header of a sent template (2: with the player it is for)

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
// PARITY: a converted template's icon is converted too: the offered unit at the place of the stored icon's unit
inline std::string OfferIcon(const Template& t, const std::vector<Part>& offered) {
	const auto icon = IconOf(t);
	const auto at = std::find_if(t.parts.begin(), t.parts.end(), [&](const Part& p) { return p.name == icon; });
	const auto i = static_cast<size_t>(at - t.parts.begin());
	return at != t.parts.end() && offered.size() == t.parts.size() ? offered[i].name : icon;
}
inline void NextIcon(Template& t) {
	const auto c = IconChoices(t);
	const auto at = std::find(c.begin(), c.end(), IconOf(t));
	if (at != c.end()) t.icon = c[(static_cast<size_t>(at - c.begin()) + 1) % c.size()];
}
// PARITY: one letter a-z, stored upper case, never B (the build key); empty clears it; none: refused
inline std::optional<std::string> CleanKey(const std::string& text) {
	if (text.empty()) return text;
	char c = text[0];
	if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
	if (text.size() != 1 || c < 'A' || c > 'Z' || c == 'B') return std::nullopt;
	return std::string(1, c);
}
// a stored key matches a pressed letter in either case (profiles written before keys were stored upper case)
inline bool KeyIs(const std::string& key, char pressed) {
	const auto up = [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; };
	return key.size() == 1 && up(key[0]) == up(pressed);
}

using List = std::vector<Template>;
enum class KeyRefusal { None, Letter, B, Used };
struct Keyed { bool ok = false; KeyRefusal why = KeyRefusal::None; std::string by; };   // by: the template that already uses the key
// PARITY: a key another template of the same list uses is refused ("already used"); nothing moves
inline Keyed SetKey(List& all, int handle, const std::string& text) {
	const auto it = std::find_if(all.begin(), all.end(), [&](const Template& t) { return t.handle == handle; });
	if (it == all.end()) return {};
	const auto key = CleanKey(text);
	if (!key) return {false, text.size() == 1 && (text[0] == 'b' || text[0] == 'B') ? KeyRefusal::B : KeyRefusal::Letter, {}};
	if (!key->empty()) {
		for (const auto& o: all) {
			if (o.handle != handle && o.prod == it->prod && KeyIs(o.key, (*key)[0])) return {false, KeyRefusal::Used, o.name};
		}
	}
	it->key = *key;
	return {true, KeyRefusal::None, {}};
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

// PARITY: the message goes to one chosen player; none and a reason when it is too large
inline std::optional<std::string> Encode(const Template& t, int to, std::string& why) {
	if (t.parts.empty()) { why = "nothing to send"; return std::nullopt; }
	long long total = 0;
	for (const auto& p: t.parts) total += t.prod ? p.n : 1;
	if (total > MAX_SEND) {
		why = "more than " + std::to_string(MAX_SEND) + (t.prod ? " items" : " structures");
		return std::nullopt;
	}
	return PREFIX + "|" + std::to_string(to) + "|" + (t.prod ? "p" : "s") + "|" + CleanName(t.name).value_or("template") + "|" + t.faction + "|" + PartsText(t);
}
// none as well when the message is addressed to another player than me
inline std::optional<Template> Decode(const std::string& msg, int me) {
	const auto f = Split(msg, '|');
	enum { HEAD, TO, KIND, NAME, FACTION, BODY, FIELDS };
	if (f.size() < FIELDS || f[HEAD] != PREFIX || (f[KIND] != "s" && f[KIND] != "p")) return std::nullopt;
	if (const auto to = Whole(f[TO], false); !to || *to != me) return std::nullopt;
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

// OPT-TPLFACTION: the parts for builders that can build the names; another faction's unit is replaced by the same unit of theirs
// (Ident::Line). None: a part has no equivalent
using IdentOf = std::function<Ident::Unit(const std::string&)>;
inline std::map<Ident::Line, std::string> ByLine(const std::set<std::string>& can, const IdentOf& identOf) {
	std::map<Ident::Line, std::string> out;
	for (const auto& name: can) if (const auto line = Ident::LineOf(identOf(name)); line.Listed()) out.emplace(line, name);
	return out;
}
inline std::optional<std::vector<Part>> Convert(const std::vector<Part>& parts, const std::set<std::string>& can, const IdentOf& identOf, bool convert) {
	const auto byLine = ByLine(can, identOf);
	auto out = parts;
	for (auto& p: out) {
		if (can.contains(p.name)) continue;
		const auto line = convert ? Ident::LineOf(identOf(p.name)) : Ident::Line{};
		const auto it = byLine.find(line);
		if (!line.Listed() || it == byLine.end()) return std::nullopt;
		p.name = it->second;
	}
	return out;
}
// the faction's letter in a saved template; "": none
inline std::string FactionLetter(Ident::Race race) {
	const char letter = Ident::Letter(race);
	return letter == 0 ? std::string() : std::string(1, static_cast<char>(letter - 'a' + 'A'));   // capitals in the template file
}

// PARITY: a factory template fits while the factories make each entry; at the first they cannot, it still fits when an earlier
// entry is an upgrade (the upgraded factory makes the higher tech entries that follow)
using PartTest = std::function<bool(const Part&)>;
inline bool QueueFits(const std::vector<Part>& parts, const PartTest& makes, const PartTest& upgrade) {
	for (size_t i = 0; i < parts.size(); ++i) {
		if (makes(parts[i])) continue;
		return std::any_of(parts.begin(), parts.begin() + static_cast<std::ptrdiff_t>(i), upgrade);
	}
	return !parts.empty();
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
