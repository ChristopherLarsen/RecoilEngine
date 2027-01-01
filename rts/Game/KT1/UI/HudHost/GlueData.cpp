/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The values the panels take from the game's data (gamedata tables), and the WG functions still-Lua widgets call of the range
// filters, the build keys and the sound manager.

#include "Glue.h"

#include "../Front/FrontData.h"
#include "../Front/ScoreReads.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Core/HudKit/UnitText.h"
#include "Game/KT1/Core/HudRangeFilters/Panel.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"

#include <algorithm>
#include <cmath>

namespace KT1::HudGlue {
namespace {

namespace M = HudMatch;
using Data::Node;

const Node* At(const Node* n, std::initializer_list<const char*> path) {
	for (const char* key: path) n = n == nullptr ? nullptr : n->Find(key);
	return n;
}
float Number(const Node* n, float def) {
	float out = def;
	if (n != nullptr) Data::ReadNumber(n->text, out);
	return out;
}
std::string Word(const Node* n, const char* key) {
	const auto* f = n == nullptr ? nullptr : n->Find(key);
	return f == nullptr || f->kind == Node::Kind::Null ? std::string() : f->text;
}
const Node* Values() { return HudData::Table("gamedata/hud_values"); }   // of the match's data set
void SendValue(lua_State* L, const char* panel, const char* event, const Node* v) {
	if (v == nullptr) lua_pushnil(L);
	else Push(L, *v);
	Send(L, panel, event, 1);
}

// ---- the replay bar's numbers (gamedata/rpl_values where the build has it) ----
struct Replay { int range = 0; float live = 0, replay = 0, inset = 0; std::vector<float> speeds; };
Replay ReplayValues() {
	constexpr float RANGE = 10.0f, ROW_LIVE = 18.0f, ROW_REPLAY = 44.0f, INSET = 24.0f;   // REQ (the brief): -10..+10; DESIGN the rest: dp
	const auto* v = HudData::Table("gamedata/rpl_values");
	const auto get = [&](const char* key, float def) { return Number(At(v, {key}), def); };
	Replay out;
	out.range = static_cast<int>(get("pos_max", RANGE));
	out.live = get("row_height_live", ROW_LIVE);
	out.replay = get("row_height_replay", ROW_REPLAY);
	out.inset = get("slider_right_inset", INSET);
	const float base = get("rate_log_base", 0.0f), step = get("rate_log_step", 0.0f);
	for (int p = -out.range; p <= out.range; ++p) out.speeds.push_back(Core::HudSpecbar::RateAt(p, out.range, base, step));
	return out;
}
void PushReplayLength(lua_State* L) {              // nil: not a replay, or not known
	if (!M::Replay()) return lua_pushnil(L);
	if (Send(L, "FrontGame", "replaylength", 0) > 0) return;
	Spring(L, "GetReplayLength");
	if (lua_isfunction(L, -1)) lua_call(L, 0, 1);
	if (!lua_isnumber(L, -1) || lua_tonumber(L, -1) <= 0) {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
}

// ---- the range filters' table the ring drawing reads ----
int LRangeState(lua_State* L) {                    // upvalue: the table
	lua_pushvalue(L, lua_upvalueindex(1));
	return 1;
}
int LRangeSet(lua_State* L) {                      // "on.radar", value; upvalue: the table
	const std::string path = luaL_checkstring(L, 1);
	const auto dot = path.find('.');
	if (dot == std::string::npos) return 0;
	lua_getfield(L, lua_upvalueindex(1), path.substr(0, dot).c_str());
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, 2);                       // DESIGN: the value
		lua_setfield(L, -2, path.substr(dot + 1).c_str());
	}
	Wg(L, "hud.profile");
	if (!lua_istable(L, -1)) return 0;
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_setfield(L, -2, "rangefilters");
	return 0;
}

// the looks of config/ring_palette.lua the samples draw: role, width, dash (0: solid), period, the two schemes' colours
struct Look { const char* role; float width; int on, period; unsigned now, old; };
constexpr Look LOOKS[] = {                         // DESIGN (2026-11-10, UI-GAP-017): ring styles and colours
	{"direct", 1.6f, 0, 0, 0xFF8A1F, 0xFF4738}, {"indirect", 1.0f, 4, 6, 0xFFB866, 0xFF991A}, {"antiair", 1.0f, 1, 3, 0xF04BC8, 0xCCFF26},   // DESIGN
	{"antinaval", 1.3f, 5, 8, 0xD9772B, 0xFF59CC}, {"defence", 1.6f, 4, 6, 0xC9A86B, 0xFFE073}, {"build", 0.7f, 0, 0, 0xEBDCB2, 0x40FF8C},   // DESIGN
	{"radar", 1.3f, 0, 0, 0x33C8E0, 0x26E6FF}, {"sonar", 0.7f, 4, 6, 0x2EA0E0, 0x5973FF}, {"omni", 1.6f, 1, 3, 0xBFEFF5, 0xCC73FF},          // DESIGN
	{"stealth_radar", 0.7f, 1, 3, 0xC7A6F2, 0x9E9E9E}};                                                                                    // DESIGN

// ---- the build keys' groups (data/tables/design/ui/build_groups, with the roles the table does not carry) ----
struct Group { std::string id, key, label, action, structures, units; };
struct Tokens { const char* id; const char* key; const char* label; const char* structures; const char* units; };
constexpr Tokens TOKENS[] = {                      // PLACEHOLDER (playtest): INT-61's groups, structures for builders, units for factories
	{"power", "l", "Power", "PGEN HYDRO", "ENG ENG-COMBAT"}, {"extraction", "x", "Extraction", "MEX MFAB", ""}, {"defence", "z", "Defence", "PD WALL TORP ARTY EGG-ARTY", "TANK HOVER AMPH BOT"},
	{"antiair", ";", "Anti-air", "AA EGG-AA", "AA"}, {"intel", "=", "Intel", "RADAR SONAR OMNI OPTICS JAM", ""},
	{"factory", "o", "Factories", "FAC-LAND FAC-AIR FAC-NAV ANNEX-LAND ANNEX-AIR ANNEX-NAV GATE AIRPAD ENGSTN", "ENG ENG-COMBAT"}, {"storage", "k", "Storage", "MSTOR PSTOR", ""}, {"shields", "h", "Shields", "SHIELD", "SHIELD"},
	{"strategic", "u", "Strategic", "TML TMD SMD SML", "ARTY GIANT"}, {"naval", "y", "Naval", "FAC-NAV ANNEX-NAV", "NAV TORP"}};
const Node* Wiring() {
	const auto* t = HudData::Table("design/ui/build_groups");
	return t != nullptr && t->Find("groups") != nullptr && t->Find("units") != nullptr ? t : nullptr;
}
std::vector<Group> Groups() {
	std::vector<Group> out;
	const auto* wiring = Wiring();
	if (wiring == nullptr) {
		for (const auto& t: TOKENS) out.push_back({t.id, t.key, t.label, "", t.structures, t.units});
		return out;
	}
	for (const auto& g: wiring->Find("groups")->items) {
		Group n{Word(&g, "id"), Word(&g, "key"), Word(&g, "label"), Word(&g, "action"), "", ""};
		for (const auto& t: TOKENS) {
			if (n.id != t.id) continue;
			n.structures = t.structures;
			n.units = t.units;
		}
		out.push_back(std::move(n));
	}
	return out;
}
int LBuildKey(lua_State* L) {                      // upvalues: the group, the other way round
	lua_settop(L, 0);
	const bool back = lua_toboolean(L, lua_upvalueindex(2)) != 0;
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushboolean(L, back);
	lua_pushboolean(L, !back && HudUnits::Keys().shift);
	CallWg(L, "hudBuildKeys.Press", 3, 0);         // DESIGN: group, back, Shift
	return 0;
}
int LKeyFor(lua_State* L) {
	lua_settop(L, 1);
	if (Send(L, "HudBuildKeys", "groupof", 1) < 1 || !lua_isstring(L, -1)) return 0;
	const auto key = HudActions::KeyName(std::string("buildgrp_") + lua_tostring(L, -1));
	if (key.empty()) return 0;
	Push(L, key);
	return 1;
}
int LCandidates(lua_State* L) {                    // a group, units: the path, the items
	lua_settop(L, 2);                              // DESIGN: the two arguments
	const auto units = Ids(L, 2);                  // DESIGN: the second
	Push(L, Text(L, 1, "id"));
	lua_checkstack(L, static_cast<int>(units.size()) + LUA_MINSTACK);
	for (const int u: units) lua_pushinteger(L, u);
	const int n = Send(L, "HudBuildKeys", "candidates", static_cast<int>(units.size()) + 1);
	if (n < 2) {                                   // DESIGN: the path and the items
		lua_pushnil(L);
		lua_newtable(L);
		return 2;                                  // DESIGN: results
	}
	const auto ids = Ids(L, lua_gettop(L));
	lua_pop(L, 1);
	lua_newtable(L);
	for (size_t i = 0; i < ids.size(); ++i) {
		lua_createtable(L, 0, 1);
		lua_pushinteger(L, ids[i]);
		lua_setfield(L, -2, "id");
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 2;                                      // DESIGN: results
}

// ---- WG.sound: a subject table and the options become plain arguments (SoundManager) ----
void Field(lua_State* L, int table, const char* key) {
	if (lua_istable(L, table)) lua_getfield(L, table, key);
	else lua_pushnil(L);
}
void Either(lua_State* L, int table, int place, const char* key) {   // table[place], else table[key]
	if (lua_istable(L, table)) {
		lua_rawgeti(L, table, place);
		if (!lua_isnil(L, -1)) return;
		lua_pop(L, 1);
	}
	Field(L, table, key);
}
int LSoundPlay(lua_State* L) {                     // event, subject (a unit or a table), options
	enum { EVENT = 1, SUBJECT, OPTIONS, POS };     // DESIGN: places
	lua_settop(L, OPTIONS);
	Field(L, OPTIONS, "pos");
	lua_pushvalue(L, EVENT);
	lua_pushnumber(L, lua_type(L, SUBJECT) == LUA_TNUMBER ? lua_tonumber(L, SUBJECT) : 0);
	Field(L, SUBJECT, "defID");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_pushinteger(L, 0);
	}
	Field(L, SUBJECT, "team");
	int place = 0;
	for (const char* axis: {"x", "y", "z"}) {
		Either(L, POS, ++place, axis);
		if (!lua_isnil(L, -1)) continue;
		lua_pop(L, 1);
		Field(L, SUBJECT, axis);
	}
	for (const char* option: {"variant", "volume", "seen", "flat"}) Field(L, OPTIONS, option);
	return CallWg(L, "soundNative.Play", lua_gettop(L) - POS, 1) ? 1 : 0;
}
int LSoundUi(lua_State* L) {
	const std::string name = luaL_checkstring(L, 1);
	Push(L, "ui_" + name);
	return CallWg(L, "soundNative.Play", 1, 1) ? 1 : 0;
}
int LSoundAlert(lua_State* L) {
	lua_settop(L, 1);
	CallWg(L, "soundNative.Alert", 1, 0);
	return 0;
}
int LSoundRequest(lua_State* L) {                  // { kind, severity, pos }
	constexpr int X = 1, Z = 3;                    // DESIGN: a place's parts
	lua_settop(L, 1);
	Field(L, 1, "pos");
	const int pos = lua_gettop(L);
	Field(L, 1, "kind");
	Field(L, 1, "severity");
	for (const auto& [place, axis]: {std::pair{X, "x"}, {Z, "z"}}) {
		Field(L, pos, axis);
		if (!lua_isnil(L, -1) || !lua_istable(L, pos)) continue;
		lua_pop(L, 1);
		lua_rawgeti(L, pos, place);
	}
	CallWg(L, "soundNative.Alert", lua_gettop(L) - pos, 0);
	return 0;
}
int LOnVoice(lua_State* L) {                       // upvalue: the listeners
	lua_settop(L, 1);
	lua_rawseti(L, lua_upvalueindex(1), static_cast<int>(lua_objlen(L, lua_upvalueindex(1))) + 1);
	return 0;
}
int LVoice(lua_State* L) {                         // speaker, text, seconds; upvalue: the listeners
	lua_settop(L, 3);                              // DESIGN: the arguments
	const int count = static_cast<int>(lua_objlen(L, lua_upvalueindex(1)));
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, lua_upvalueindex(1), i);
		lua_newtable(L);
		int place = 0;
		for (const char* field: {"speaker", "text", "seconds"}) {
			lua_pushvalue(L, ++place);
			lua_setfield(L, -2, field);
		}
		lua_call(L, 1, 0);
	}
	return 0;
}

} // namespace

void Economy(lua_State* L) { SendValue(L, "HudEconomy", "limit", At(Values(), {"flow_display_max"})); }
void Session(lua_State* L) { SendValue(L, "HudSession", "allowance", At(Values(), {"pauses_few"})); }
void UnitValues(lua_State* L) {                    // the regeneration and water rules the unit lines show
	for (const char* panel: {"HudHelp", "HudBuild"}) {
		lua_pushnumber(L, Number(At(HudData::Table("gamedata/cmd_values"), {"dur", "regen"}), 0.0f));
		const auto* water = At(Values(), {"req_water"});
		lua_pushboolean(L, water != nullptr && water->boolean);
		Send(L, panel, "values", 2);               // DESIGN: the regeneration, the water
	}
}
// UI-171: an upgrade's effect in our own words, from the values the rules use
std::string UpgradeEffect(const Node* u) {
	Core::HudBuild::UpgradeEffects out;
	const auto value = [&](const char* key) { return Number(At(u, {key}), 0.0f); };
	out.Change("health", value("health_add"));
	out.Change("regeneration", value("regen_add"), "/s");
	out.Change("gun damage", value("damage_add"));
	out.Change("Material", value("mass_add"), "/s");
	out.Change("Power", value("energy_add"), "/s");
	out.Targets(value("range_up"), value("rate"));
	if (const auto* buffs = At(u, {"buffs"})) {
		for (const auto& row: buffs->items)
			out.Buff(Word(&row, "affect"), Number(row.Find("add"), 0.0f), Number(row.Find("mult"), 1.0f));
	}
	if (const auto toggles = Word(u, "toggles"); !toggles.empty()) out.Append("enables " + toggles);
	if (value("flat") > 0.0f) out.Append("enables teleportation");
	if (Word(u, "kind") == "drone") out.Append("adds a drone");
	return out.text;
}

void BuildTables(lua_State* L) {                   // the command unit's upgrades: name, slot, the one before, and the hover card's figures
	constexpr int FIELDS = Core::HudBuild::UPGRADE_FIELDS;
	if (const auto* all = At(HudData::Table("gamedata/cmd_values"), {"upgrades"})) {
		std::vector<std::string> names = all->keys;
		std::sort(names.begin(), names.end());
		lua_checkstack(L, static_cast<int>(names.size()) * FIELDS + LUA_MINSTACK);
		for (const auto& n: names) {
			const auto* u = all->Find(n);
			for (const auto& text: {n, Word(u, "slot"), Word(u, "requires"), Word(u, "kind"), UpgradeEffect(u)}) Push(L, text);
			for (const char* key: {"work", "mass", "energy", "shield", "rate"}) lua_pushnumber(L, Number(At(u, {key}), 0.0f));
		}
		Send(L, "HudBuild", "upgrades", static_cast<int>(names.size()) * FIELDS);
	}
	if (const auto* codes = At(HudData::Table("gamedata/cmd_values"), {"unit_upgrades"})) {   // leaf 17-009: deputies' sets, by unit code
		for (const auto& code: codes->keys) {
			const auto* set = codes->Find(code);
			if (set == nullptr) continue;
			std::vector<std::string> names = set->keys;
			std::sort(names.begin(), names.end());
			lua_checkstack(L, static_cast<int>(names.size()) * FIELDS + 1 + LUA_MINSTACK);
			Push(L, code);
			for (const auto& n: names) {
				const auto* u = set->Find(n);
				for (const auto& text: {n, Word(u, "slot"), Word(u, "requires"), Word(u, "kind"), UpgradeEffect(u)}) Push(L, text);
				for (const char* key: {"work", "mass", "energy", "shield", "rate"}) lua_pushnumber(L, Number(At(u, {key}), 0.0f));
			}
			Send(L, "HudBuild", "unitupgrades", static_cast<int>(names.size()) * FIELDS + 1);
		}
	}
	UnitValues(L);
}

void Score(lua_State* L) {
	const auto races = Front::Facts::Races();
	const auto armies = M::Armies();
	lua_checkstack(L, static_cast<int>(armies.size()) * 2 + LUA_MINSTACK);   // DESIGN: the side and its badge
	for (const auto& a: armies) {
		Push(L, a.side);
		Push(L, Front::Badge(races, a.side, "float: left;"));
	}
	Send(L, "HudScore", "badges", static_cast<int>(armies.size()) * 2);      // DESIGN: the side and its badge
	for (const auto& a: armies) {
		const auto* race = Core::Front::RaceOf(races.races, a.side);
		Push(L, a.side);
		Push(L, race != nullptr ? race->display : a.side);
	}
	Send(L, "HudScore", "races", static_cast<int>(armies.size()) * 2);       // DESIGN: the side and its name
	const auto shown = M::ModOption("score"), gift = M::ModOption("gift_units");
	const auto replay = ReplayValues();
	const int base = lua_gettop(L);
	lua_pushboolean(L, shown != "0" && shown != "false");
	const auto* v = At(Values(), {"score"});
	for (const char* key: {"part_weight", "energy_coefficient", "kill_mass_offset", "kill_energy_offset", "kill_bonus"}) {
		const auto* n = At(v, {key});
		if (n == nullptr) lua_pushnil(L);
		else lua_pushnumber(L, Number(n, 0.0f));
	}
	Push(L, gift.empty() ? "all" : gift);
	lua_getglobal(L, "Game");
	const int game = lua_gettop(L);
	const auto name = Text(L, game, "mapHumanName");
	Push(L, name.empty() ? M::MapName() : name);
	lua_remove(L, game);
	for (const char* size: {"mapSizeX", "mapSizeZ"}) {
		lua_getglobal(L, "Game");
		lua_getfield(L, -1, size);
		lua_remove(L, -2);                         // DESIGN: Game under the value
	}
	lua_pushboolean(L, Front::Facts::RatedMatch());
	for (const float f: {replay.live, replay.replay, replay.inset}) lua_pushnumber(L, f);
	lua_pushboolean(L, M::Cheating());
	Send(L, "HudScore", "setup", lua_gettop(L) - base);
}
void Specbar(lua_State* L) {
	const auto replay = ReplayValues();
	lua_checkstack(L, static_cast<int>(replay.speeds.size()) + LUA_MINSTACK);
	const int base = lua_gettop(L);
	PushReplayLength(L);
	lua_replace(L, base + 1);                      // the answer's handled flag and rest, if any
	lua_settop(L, base + 1);
	lua_pushinteger(L, replay.range);
	for (const float s: replay.speeds) lua_pushnumber(L, s);
	Send(L, "HudSpecbar", "setup", lua_gettop(L) - base);
	Send(L, "HudSpecbar", "refresh", 0);
}

void RangeFilters(lua_State* L) {                  // saved settings over the defaults: a new filter stays on, an unknown key is dropped
	Wg(L, "hud.profile.rangefilters");
	const int saved = lua_gettop(L);
	lua_newtable(L);
	const int state = lua_gettop(L);
	const auto defaults = Core::HudRangeFilters::Defaults();
	Core::HudRangeFilters::VisitParts(defaults, [&](const char* part, const auto& values, auto keyOf) {
		lua_newtable(L);
		Field(L, saved, part);
		for (size_t i = 0; i < values.size(); ++i) {
			const char* key = keyOf(i);
			bool on = values[i];
			Field(L, state + 2, key);              // DESIGN: the saved part, after the new one
			if (!lua_isnil(L, -1)) on = lua_isboolean(L, -1) && lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_pushboolean(L, on);
			lua_setfield(L, state + 1, key);
		}
		lua_pop(L, 1);
		lua_setfield(L, state, part);
	});
	lua_newtable(L);
	for (const auto& [name, fn]: {std::pair<const char*, lua_CFunction>{"State", LRangeState}, {"Set", LRangeSet}}) {
		lua_pushvalue(L, state);
		lua_pushcclosure(L, fn, 1);
		lua_setfield(L, -2, name);
	}
	SetWg(L, "hudRangeFilters");
}
void RangeLooks(lua_State* L) {
	constexpr int FIELDS = 7, BYTE = 8;            // DESIGN: the values of one role; bits
	constexpr float FULL = 255.0f;                 // DESIGN: bytes
	const bool proposed = M::Config("HudRingScheme") != "0";
	lua_checkstack(L, static_cast<int>(std::size(LOOKS)) * FIELDS + LUA_MINSTACK);
	for (const auto& k: LOOKS) {
		lua_pushstring(L, k.role);
		lua_pushnumber(L, k.width);
		lua_pushinteger(L, k.on);
		lua_pushinteger(L, k.period);
		const unsigned c = proposed ? k.now : k.old;
		for (int shift = BYTE + BYTE; shift >= 0; shift -= BYTE) lua_pushnumber(L, static_cast<float>((c >> shift) & 0xFF) / FULL);   // DESIGN: a byte
	}
	Send(L, "HudRangeFilters", "looks", static_cast<int>(std::size(LOOKS)) * FIELDS);
}

void BuildKeys(lua_State* L) {
	const auto groups = Groups();
	Wg(L, "actions.Register");
	const bool input = lua_isfunction(L, -1);
	lua_pop(L, 1);
	for (const auto& g: groups) {
		if (!input || !g.action.empty()) continue;   // the command group's key is another action's
		for (const bool back: {false, true}) {
			Push(L, "buildgrp_" + g.id + (back ? "_back" : ""));
			Push(L, g.id);
			lua_pushboolean(L, back);
			lua_pushcclosure(L, LBuildKey, 2);     // DESIGN: upvalues
			CallWg(L, "actions.Register", 2, 0);   // DESIGN: the action and the function
		}
	}
	const int table = NewTable(L, {{"KeyFor", LKeyFor}, {"Candidates", LCandidates}});
	lua_newtable(L);
	int row = 0;
	for (const auto& g: groups) {
		lua_newtable(L);
		for (const auto& [field, text]: {std::pair{"id", g.id}, {"key", g.key}, {"label", g.label}, {"action", g.action}}) SetText(L, field, text);
		lua_rawseti(L, -2, ++row);
	}
	lua_setfield(L, table, "Groups");
	SetWg(L, "hudBuildKeys");
}
void BuildKeyTables(lua_State* L) {
	Send(L, "HudBuildKeys", "groups", 0);
	for (const auto& g: Groups()) {
		for (const auto& text: {g.id, g.label, g.structures, g.units}) Push(L, text);
		Send(L, "HudBuildKeys", "group", 4);       // DESIGN: its fields
	}
	const auto* wiring = Wiring();
	if (wiring == nullptr) return;
	for (const auto& u: wiring->Find("units")->items) {
		for (const char* field: {"def", "group", "path"}) Push(L, Word(&u, field));
		int count = 3;                             // DESIGN: its fields
		if (const auto* slot = u.Find("slot")) {
			Push(L, *slot);
			++count;
		}
		Send(L, "HudBuildKeys", "wired", count);
	}
}

void Sound(lua_State* L) {
	lua_newtable(L);
	const int listeners = lua_gettop(L);
	const int table = NewTable(L, {{"Play", LSoundPlay}, {"UI", LSoundUi}, {"Alert", LSoundAlert}, {"AlertRequest", LSoundRequest}});
	lua_pushvalue(L, listeners);
	lua_pushcclosure(L, LOnVoice, 1);
	lua_setfield(L, table, "OnVoice");
	SetWg(L, "sound");
	lua_pushvalue(L, listeners);
	lua_pushcclosure(L, LVoice, 1);
	SetWg(L, "soundVoice");
}
void Strategic(lua_State* L) {
	lua_newtable(L);
	const int table = lua_gettop(L);
	lua_pushboolean(L, true);
	lua_setfield(L, table, "ownsCommanderCue");
	Spring(L, "KT1");
	if (lua_istable(L, -1)) lua_getfield(L, -1, "StrategicFx");
	if (lua_istable(L, -1)) lua_getfield(L, -1, "NoBlast");
	else lua_pushnil(L);
	lua_setfield(L, table, "NoBlast");
	lua_settop(L, table);
	SetWg(L, "strategic");
}

} // namespace KT1::HudGlue
