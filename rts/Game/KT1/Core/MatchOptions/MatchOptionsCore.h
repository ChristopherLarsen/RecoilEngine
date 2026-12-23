/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchOptions: the match option set and the setup's game options, engine-free (LUA-FREE S27 M1; game-build
// docs/engine/families/MATCH.md section 11, docs/engine/rules/matchoptions.md). A port of today's Lua, bugs included:
//   game/gamedata/mch_logic.lua     Index, Coerce, InDomain, ValidateConfig, Rated, SimText, CompareClients (MCH-001 v1)
//   LuaRules/Gadgets/mch_options    the submitted set from the mod options (ids, opt_<id>, legacy keys), development runs
//   LuaRules/Gadgets/game_options   the restricted unit defs, upgrade targets, the opening truce
//   gamedata/unit_categories.lua    Of(ud): the categories of a unit def
//   LuaRules/Gadgets/game_mapopts   which scenery features a props density keeps
// Values follow the engine's Lua: nil, boolean, number (lua_Number is float in Recoil) or string; == as Lua has it.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/MatchOptions/UnitPresets.h"

namespace KT1::Core::MatchOptions {

// a Lua value as the option code uses it
struct Value {
	enum class Kind : uint8_t { Nil, Bool, Number, String };
	Kind kind = Kind::Nil;
	bool b = false;
	DetMath::LuaNumber n = 0;
	std::string s;

	static Value Nil() { return {}; }
	static Value Bool(bool v) { Value x; x.kind = Kind::Bool; x.b = v; return x; }
	static Value Number(DetMath::LuaNumber v) { Value x; x.kind = Kind::Number; x.n = v; return x; }
	static Value String(std::string v) { Value x; x.kind = Kind::String; x.s = std::move(v); return x; }

	bool IsNil() const { return kind == Kind::Nil; }
	bool operator==(const Value& o) const {   // Lua ==: same type and value
		if (kind != o.kind) return false;
		switch (kind) {
			case Kind::Nil: return true;
			case Kind::Bool: return b == o.b;
			case Kind::Number: return n == o.n;
			case Kind::String: return s == o.s;
		}
		return false;
	}
	bool operator!=(const Value& o) const { return !(*this == o); }
};

// The engine adapter supplies the same number formatter that the Lua VM uses.
using FormatNumber = void (*)(DetMath::LuaNumber, char*);

inline std::string Text(const Value& v, FormatNumber format = nullptr) {
	switch (v.kind) {
		case Value::Kind::Nil: return "nil";
		case Value::Kind::Bool: return v.b ? "true" : "false";
		case Value::Kind::Number: {
			char buf[64];
			if (format != nullptr) {
				format(v.n, buf);
				return buf;
			}
			// Standalone Core callers have no linked Lua VM.
			const int x = static_cast<int>(v.n);
			if (static_cast<DetMath::LuaNumber>(x) == v.n) std::snprintf(buf, sizeof(buf), "%i", x);
			else std::snprintf(buf, sizeof(buf), "%.7g", static_cast<double>(v.n));   // KT1 lint: allow double (printf of an option value)
			return buf;
		}
		case Value::Kind::String: return v.s;
	}
	return "nil";
}

inline bool IsLuaSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

// Lua 5.1 tonumber of a string: strtod (decimal, or hexadecimal "0x"), surrounding spaces allowed, nothing else after;
// then once to lua_Number (float), as lua_str2number
inline bool LuaToNumber(const std::string& s, DetMath::LuaNumber& out) {
	const char* b = s.c_str();
	char* end = nullptr;
	double v = std::strtod(b, &end);   // KT1 lint: allow double (strtod text parse of a mod option, unsynced input)
	if (end == b) return false;
	if (*end == 'x' || *end == 'X') {   // "0x10": Lua reads it as hexadecimal
		v = static_cast<double>(std::strtoul(b, &end, 16));   // KT1 lint: allow double (strtoul text parse of a mod option, unsynced input)
	}
	while (*end != '\0' && IsLuaSpace(*end)) ++end;
	if (*end != '\0') return false;
	out = static_cast<DetMath::LuaNumber>(v);
	return true;
}

enum class OptionKind : uint8_t { Enum, IntList, Bool };

struct Requires {
	std::string id;                  // the other option
	std::vector<Value> in;           // its allowed values
	std::vector<Value> whenValue;    // empty: any value other than the default needs it
	bool hasWhenValue = false;
};

struct Option {
	std::string id;
	OptionKind kind = OptionKind::Enum;
	std::vector<Value> domain;
	Value def;
	Value fallback;                  // MCH-001 v2 R3: the value an out-of-domain one becomes; Nil: the default
	bool sim = false;
	bool locks = false;
	bool unrated = false;
	bool runtime = false;
	bool hasRequires = false;
	Requires req;
};

// mch_values.legacy: an older key and how its values map onto a registry option
struct Legacy {
	std::string key;
	std::string id;
	bool first = false;
	bool hasMap = false;
	std::map<std::string, Value> map;   // by the key's text: the mod option value is always a string (DESIGN, MATCH.md 11)
};

struct Registry {
	std::vector<Option> options;   // registry order
	std::vector<Legacy> legacy;
	FormatNumber formatNumber = nullptr;

	const Option* Find(const std::string& id) const {
		for (const Option& o : options) if (o.id == id) return &o;
		return nullptr;
	}
};

inline bool Contains(const std::vector<Value>& list, const Value& v) {
	for (const Value& d : list) if (d == v) return true;
	return false;
}

// mch_logic L.Coerce: the raw value as the option's kind; nil when it does not fit
inline Value Coerce(const Option& opt, const Value& raw) {
	if (opt.kind == OptionKind::Bool) {
		if (raw.kind == Value::Kind::Bool) return raw;
		if ((raw.kind == Value::Kind::Number && raw.n == 1) || (raw.kind == Value::Kind::String && (raw.s == "1" || raw.s == "true"))) return Value::Bool(true);
		if ((raw.kind == Value::Kind::Number && raw.n == 0) || (raw.kind == Value::Kind::String && (raw.s == "0" || raw.s == "false"))) return Value::Bool(false);
		return Value::Nil();
	}
	if (opt.kind == OptionKind::IntList) {   // tonumber(raw)
		if (raw.kind == Value::Kind::Number) return raw;
		DetMath::LuaNumber n = 0;
		if (raw.kind == Value::Kind::String && LuaToNumber(raw.s, n)) return Value::Number(n);
		return Value::Nil();
	}
	if (raw.kind == Value::Kind::String) return raw;
	return Value::Nil();
}

// mch_logic InDomain
inline bool InDomain(const Option& opt, const Value& v) {
	if (opt.kind == OptionKind::Bool) return v.kind == Value::Kind::Bool;
	return !v.IsNil() && Contains(opt.domain, v);
}

using Config = std::map<std::string, Value>;      // option id -> value
using Submitted = std::map<std::string, Value>;   // ordered by id: mch_logic SortedKeys (byte order of the ids)

struct Error {
	std::string option;
	std::string depends;
	std::string reason;
};

struct Result {
	bool ok = false;
	Error err;
	Config config;
	bool rated = false;
	Config unknown;                  // MCH-001 v2 R3: ids the registry does not know, stored with no effect
};

// table.concat of values using the VM's numeric spelling.
inline std::string Concat(const std::vector<Value>& list, const char* sep, FormatNumber format) {
	std::string out;
	for (std::size_t i = 0; i < list.size(); ++i) {
		if (i > 0) out += sep;
		out += Text(list[i], format);
	}
	return out;
}

// mch_logic L.Rated (R7) with an empty context: no unrated option away from its default
inline bool Rated(const Registry& r, const Config& config) {
	for (const Option& o : r.options) {
		if (!o.unrated) continue;
		const auto it = config.find(o.id);
		const Value v = it == config.end() ? Value::Nil() : it->second;
		if (v != o.def) return false;
	}
	return true;
}

// mch_logic L.ValidateConfig (MCH-001 v2 R2..R4, code-read LUA-MCH-01): no configuration is ever refused. An unknown id is
// stored with no effect; a value outside its option's domain becomes the option's fallback (its default when it has none),
// each option on its own; a dependent option whose dependency is not met is kept and simply has no effect (R4).
inline Result ValidateConfig(const Registry& r, const Submitted& submitted, bool lenient) {
	Result res;
	Config staged;
	for (const auto& [id, raw] : submitted) {
		const Option* opt = r.Find(id);
		if (opt == nullptr) { res.unknown[id] = raw; continue; }
		const Value v = Coerce(*opt, raw);
		if (InDomain(*opt, v) || (lenient && !v.IsNil())) staged[id] = v;
		else staged[id] = opt->fallback.IsNil() ? opt->def : opt->fallback;
	}
	Config config;
	for (const Option& o : r.options) {
		const auto it = staged.find(o.id);
		config[o.id] = (it != staged.end() && !it->second.IsNil()) ? it->second : o.def;   // R2
	}
	res.ok = true;
	res.rated = Rated(r, config);
	res.config = std::move(config);
	return res;
}

// mch_logic L.SimText (R6): the sim-affecting options as one sorted text
inline std::string SimText(const Registry& r, const Config& config) {
	std::vector<std::string> t;
	for (const Option& o : r.options) {
		if (!o.sim) continue;
		const auto it = config.find(o.id);
		t.push_back(o.id + "=" + Text(it == config.end() ? Value::Nil() : it->second, r.formatNumber));
	}
	std::sort(t.begin(), t.end());
	std::string out;
	for (std::size_t i = 0; i < t.size(); ++i) { if (i > 0) out += ";"; out += t[i]; }
	return out;
}

// mch_logic L.CompareClients (R6): the first sim option, in registry order, that differs; "" when none
inline std::string CompareClients(const Registry& r, const Config& host, const Config& client) {
	for (const Option& o : r.options) {
		if (!o.sim) continue;
		const auto h = host.find(o.id);
		const auto c = client.find(o.id);
		const Value hv = h == host.end() ? Value::Nil() : h->second;
		const Value cv = c == client.end() ? Value::Nil() : c->second;
		if (hv != cv) return o.id;
	}
	return "";
}

using ModOptions = std::map<std::string, std::string>;

// mch_options Raw: the key, else opt_<key>; an empty string counts as not given
inline bool Raw(const ModOptions& opts, const std::string& key, std::string& out) {
	auto it = opts.find(key);
	if (it == opts.end() || it->second.empty()) it = opts.find("opt_" + key);
	if (it == opts.end() || it->second.empty()) return false;
	out = it->second;
	return true;
}

inline bool EndsWith(const std::string& s, const char* tail) {
	const std::string t(tail);
	return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

// what mch_options works out once, at load
struct Resolved {
	Submitted submitted;               // after the development-run filter
	std::map<std::string, std::string> how;   // id -> the key it came from
	bool devRun = false;
	bool lenient = false;
	std::vector<std::string> dropped;  // development run: "<id>=<value>" replaced by the default, in id order
	Result result;                     // result.ok false: config holds every default, rated false
};

inline Resolved Resolve(const Registry& r, const ModOptions& opts) {
	Resolved out;
	for (const auto& [k, v] : opts) {
		(void)v;
		if (EndsWith(k, "_test") || k == "m0_autotest") out.devRun = true;
	}
	for (const Option& o : r.options) {
		std::string v;
		if (Raw(opts, o.id, v)) { out.submitted[o.id] = Value::String(v); out.how[o.id] = o.id; }
	}
	std::vector<const Legacy*> keys;
	for (const Legacy& l : r.legacy) keys.push_back(&l);
	std::sort(keys.begin(), keys.end(), [](const Legacy* a, const Legacy* b) {   // a key marked first wins
		const int fa = a->first ? 0 : 1, fb = b->first ? 0 : 1;
		if (fa != fb) return fa < fb;
		return a->key < b->key;
	});
	for (const Legacy* m : keys) {
		std::string raw;
		if (!Raw(opts, m->key, raw) || out.submitted.count(m->id) != 0) continue;
		Value v = Value::String(raw);
		if (m->hasMap) {
			const auto it = m->map.find(raw);   // map[v], then map[tostring(v)]: the same key for a string
			if (it != m->map.end() && !it->second.IsNil()) v = it->second;
		}
		out.submitted[m->id] = v;
		out.how[m->id] = m->key;
	}
	const auto len = opts.find("mch_lenient");
	out.lenient = out.devRun && len != opts.end() && len->second == "1";
	if (out.devRun && !out.lenient) {
		for (auto it = out.submitted.begin(); it != out.submitted.end();) {
			const Option* opt = r.Find(it->first);
			const Value c = opt != nullptr ? Coerce(*opt, it->second) : Value::Nil();
			if (opt == nullptr || c.IsNil() || !InDomain(*opt, c)) {
				out.dropped.push_back(it->first + "=" + Text(it->second, r.formatNumber));
				it = out.submitted.erase(it);
			} else ++it;
		}
	}
	out.result = ValidateConfig(r, out.submitted, out.lenient);
	if (!out.result.ok) {   // R3: every default, never rated
		out.result.config.clear();
		for (const Option& o : r.options) out.result.config[o.id] = o.def;
		out.result.rated = false;
	}
	return out;
}

// ---------------------------------------------------------------------------------------------- the setup's restrictions

// the facts of a unit def that game_options and unit_categories read
struct DefFacts {
	int32_t id = -1;
	std::string name;
	std::string tierText;      // customParams.tier, else eco_tier, else "1"
	bool commandUnit = false;  // customParams.command_unit == "1"
	std::string ecoCode;       // customParams.eco_code
	std::string ecoMode;       // customParams.eco_mode
	bool canMove = false;
	bool canFly = false;
	bool isFactory = false;
	std::string upgradeTo;     // customParams.eco_upgrade_to (a def name), "" none
};

// tonumber(cp.tier or cp.eco_tier or "1") or 1
inline DetMath::LuaNumber Tier(const DefFacts& d) {
	DetMath::LuaNumber t = 0;
	return LuaToNumber(d.tierText, t) ? t : 1;
}

inline bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// unit_categories.lua C.Of(ud)
inline std::set<std::string> Categories(const DefFacts& d, FormatNumber format = nullptr) {
	std::set<std::string> s;
	const DetMath::LuaNumber tier = Tier(d);
	if (tier >= 4) s.insert("experimental"); else s.insert("tier" + Text(Value::Number(tier), format));
	const bool mobile = d.canMove || d.canFly;
	const std::string& code = d.ecoCode;
	const std::string& mode = d.ecoMode;
	if (!mobile) {
		s.insert("structure");
		// REQ SPC-008 R2: an engineering station assists builds despite its engine factory flag.
		if (Has(code, "FAC-") || (d.isFactory && !Has(code, "-ENGSTN-"))) s.insert("factory");
		if (Has(code, "-PD-") || Has(code, "-AA-") || Has(code, "TORP") || Has(code, "SHIELD") || Has(code, "ABM")) s.insert("defence");
		if (Has(code, "MEX") || Has(code, "PGEN") || Has(code, "STOR") || Has(code, "MFAB") || Has(code, "HYDRO")) s.insert("economy");
		if (Has(code, "RADAR") || Has(code, "SONAR")) s.insert("intel");
	} else if (d.canFly || mode == "aircraft") {
		s.insert("air");
	} else if (mode == "surface ship" || mode == "submarine") {
		s.insert("naval");
	} else if (mode == "hover" || mode == "floating amphibious") {
		s.insert("hover");
	} else if (mode == "amphibious") {
		s.insert("amphibious");
	} else {
		s.insert("land");
	}
	if (Has(code, "-ENG-")) s.insert("engineer");
	return s;
}

// gmatch("[^,%s]+")
inline std::vector<std::string> Words(const std::string& s) {
	std::vector<std::string> out;
	std::string cur;
	for (const char c : s) {
		if (c == ',' || IsLuaSpace(c)) { if (!cur.empty()) { out.push_back(cur); cur.clear(); } }
		else cur += c;
	}
	if (!cur.empty()) out.push_back(cur);
	return out;
}

inline std::string Lower(std::string s) {
	for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return s;
}

// match_values: the presets of the setup screen
struct SetupValues {
	std::map<std::string, DetMath::LuaNumber> restrictionMaxTier;                          // restrictions[name].max_tier
	std::map<std::string, std::pair<DetMath::LuaNumber, DetMath::LuaNumber>> startResources;   // start_resources[name] = { mass, energy }
};

constexpr int32_t CMD_UPGRADE = 39300;   // eco_upgrade.lua (ECO-011), as game_options has it

struct Setup {
	bool restrict = false;          // game_options' RESTRICT is set (a preset, or categories or names given)
	std::set<int32_t> restricted;   // def ids
	std::map<int32_t, int32_t> upgradeTo;
	DetMath::LuaNumber truceUntil = 0;   // frames: truce * Game.gameSpeed
	bool hasStartExtra = false;
	std::pair<DetMath::LuaNumber, DetMath::LuaNumber> startExtra{0, 0};
};

// PARITY:MR6 whether the match bans a command unit's or deputy's upgrade: by its name in restrict_units (port 10-042), or through a named preset
inline bool UpgradeBanned(const ModOptions& opts, const std::string& upgrade) {
	const std::string name = Lower(upgrade);
	const auto in = [&name](const std::string& list) {
		const std::vector<std::string> words = Words(list);
		return std::any_of(words.begin(), words.end(), [&name](const std::string& w) { return Lower(w) == name; });
	};
	std::string raw;
	if (Raw(opts, "restrict_units", raw) && in(raw)) return true;
	if (!Raw(opts, "restrict_presets", raw)) return false;
	const std::vector<std::string> presets = Words(raw);
	return std::any_of(presets.begin(), presets.end(), [&in](const std::string& key) {
		const UnitPreset* p = FindUnitPreset(key);
		return p != nullptr && in(p->upgrades);
	});
}

// game_options' load: defs in UnitDefs order (the set is the same in any order)
inline Setup MakeSetup(const SetupValues& mv, const ModOptions& opts, const std::vector<DefFacts>& defs, int32_t gameSpeed, FormatNumber format = nullptr) {
	Setup s;
	std::string raw;
	const std::string startKey = Raw(opts, "start_resources", raw) ? raw : "";
	const auto sr = mv.startResources.find(startKey);
	if (sr != mv.startResources.end()) { s.hasStartExtra = true; s.startExtra = sr->second; }
	const std::string restrictKey = Raw(opts, "restrictions", raw) ? raw : "";
	const auto preset = mv.restrictionMaxTier.find(restrictKey);
	DetMath::LuaNumber maxTier = 0;
	if (preset != mv.restrictionMaxTier.end()) {
		s.restrict = true;
		maxTier = preset->second;
		// PARITY:MR6 (UnitsRestrictions.lua:47-51): a tier ban leaves engineers alone, below tier 4 also factories and the economy
		for (const DefFacts& d : defs) {
			if (Tier(d) <= maxTier || d.commandUnit) continue;
			const std::set<std::string> of = Categories(d, format);
			if (of.count("engineer") != 0 || (Tier(d) < 4 && (of.count("factory") != 0 || of.count("economy") != 0))) continue;
			s.restricted.insert(d.id);
		}
	}
	std::set<std::string> cats, names;
	for (const std::string& w : Words(Raw(opts, "restrict_categories", raw) ? raw : "")) cats.insert(w);
	for (const std::string& w : Words(Raw(opts, "restrict_units", raw) ? raw : "")) names.insert(Lower(w));
	std::set<std::string> codes;   // 15-070: unit families, picked one by one or through a named preset
	for (const std::string& w : Words(Raw(opts, "restrict_codes", raw) ? raw : "")) codes.insert(w);
	for (const std::string& w : Words(Raw(opts, "restrict_presets", raw) ? raw : ""))
		if (const UnitPreset* p = FindUnitPreset(w)) {
			const std::vector<std::string> bans = Words(p->cats), keeps = Words(p->keep);
			for (const DefFacts& d : defs) {
				if (d.commandUnit || bans.empty()) continue;
				const std::set<std::string> of = Categories(d, format);
				const bool kept = std::any_of(keeps.begin(), keeps.end(), [&](const std::string& k) { return of.count(k) != 0 || InFamily(d.ecoCode, k); });
				if (!kept && std::any_of(bans.begin(), bans.end(), [&](const std::string& c) { return of.count(c) != 0; })) s.restricted.insert(d.id);
			}
			s.restrict = true;
			for (const std::string& c : Words(p->codes)) codes.insert(c);
		}
	if (!cats.empty() || !names.empty() || !codes.empty()) {
		for (const DefFacts& d : defs) {
			if (d.commandUnit) continue;
			if (names.count(d.name) != 0) s.restricted.insert(d.id);
			for (const std::string& f : codes) if (InFamily(d.ecoCode, f)) s.restricted.insert(d.id);
			for (const std::string& c : Categories(d, format)) if (cats.count(c) != 0) s.restricted.insert(d.id);
		}
		s.restrict = true;   // RESTRICT or { max_tier = math.huge }
	}
	std::map<std::string, int32_t> byName;
	for (const DefFacts& d : defs) byName[d.name] = d.id;
	for (const DefFacts& d : defs) {
		if (d.upgradeTo.empty()) continue;
		const auto it = byName.find(d.upgradeTo);
		if (it != byName.end()) s.upgradeTo[d.id] = it->second;
	}
	DetMath::LuaNumber truce = 0;
	if (!(Raw(opts, "truce", raw) && LuaToNumber(raw, truce))) truce = 0;   // tonumber(O.Raw or "") or 0
	s.truceUntil = truce * static_cast<DetMath::LuaNumber>(gameSpeed);
	return s;
}

inline bool Restricted(const Setup& s, int32_t defID) { return s.restricted.count(defID) != 0; }

// game_options AllowUnitCreation
inline bool AllowUnitCreation(const Setup& s, int32_t defID) { return !Restricted(s, defID); }

// game_options AllowCommand
inline bool AllowCommand(const Setup& s, int32_t defID, int32_t cmdID) {
	if (cmdID < 0 && Restricted(s, -cmdID)) return false;
	if (cmdID == CMD_UPGRADE) {
		const auto it = s.upgradeTo.find(defID);
		if (it != s.upgradeTo.end() && Restricted(s, it->second)) return false;
	}
	return true;
}

// GG.Options.Truce: both teams given, before the truce's end, not allied (frame compared as the Lua: a number)
// Spring.AreTeamsAllied(attacker, target) reads the Lua stack from the top.
// The alliance matrix is directional, so reproduce that lookup order.
template<typename AlliedTeams>
inline bool TruceAllied(int attacker, int target, AlliedTeams alliedTeams) {
	return alliedTeams(target, attacker);
}

inline bool Truce(const Setup& s, bool bothTeams, bool allied, int32_t frame) {
	return bothTeams && static_cast<DetMath::LuaNumber>(frame) < s.truceUntil && !allied;
}

// ------------------------------------------------------------------------------------------------- map props (game_mapopts)

// KEEP[choice], unknown 1.0 (Lua numbers: 0.30 and 0.60 as float)
inline DetMath::LuaNumber PropsKeep(const std::string& choice) {
	if (choice == "none") return 0;
	if (choice == "sparse") return static_cast<DetMath::LuaNumber>(0.30);
	if (choice == "normal") return static_cast<DetMath::LuaNumber>(0.60);
	return 1;   // dense, or an unknown choice
}

// whether a scenery feature at (x, z) is removed under keep: game_mapopts' hash op for op in lua_Number (float), as the
// Lua computes it (its comment says "integer arithmetic"; in float the large products round, and the port keeps that)
inline bool PropRemoved(DetMath::LuaNumber x, DetMath::LuaNumber z, DetMath::LuaNumber keep) {
	using N = DetMath::LuaNumber;
	const N h1 = DetMath::Mod(DetMath::Floor(x) * N(7919) + DetMath::Floor(z) * N(104729), N(65521));
	const N a = DetMath::Mod(h1 * N(48271) + N(11), N(2147483647));
	const N b = DetMath::Mod(a * N(16807), N(2147483647));
	const N r = b / N(2147483647);
	return r >= keep;
}

// game_mapopts: a feature def name it treats as scenery
inline bool IsScenery(const std::string& name) { return name.rfind("ta_", 0) == 0 || name.rfind("bf_", 0) == 0; }

} // namespace KT1::Core::MatchOptions
