/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Commander: Spring.KT1.Commander, synced callers only (unit_cmd_core, unit_cmd_shot, unit_cmd_move, unit_cmd_death).
//   Values({ numbers: the order of Core/Commander/CommanderState.h Values })  Def(def, command, mobile, structure, death scale, regen)
//   Created(u)  Destroyed(u)  Allow(u, cmd, player) -> allowed  BaseStores(team)  Frame(f, income a settle, extra mass, extra energy)
//   MoveAllow(u, cmd, params, shift) -> allowed  MoveFrame(f)  ShotAllow(u, team) -> allowed  Auto(u, on)  ShotCreated(pro, owner)  ShotGone(pro)
//   Impact(pro, x, y, z, attacker | nil)  ShotFrame(f)  Forget(u)  Died(u)  Gone(u)  Unit(u) -> born, team, arriving, at start, dead | nil  Notes()

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/Commander/CommanderRule.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "System/FileSystem/VFSModes.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

namespace CO = Core::Commander;
enum Arg { A1 = 1, A2, A3, A4, A5, A6 };

Commander* Self(lua_State* L) {
	Commander* r = CLuaHandle::GetHandleSynced(L) ? Commander::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.Commander is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }
float Num(lua_State* L, int i) { return luaL_checkfloat(L, i); }
bool Bool(lua_State* L, int i) { return lua_toboolean(L, i) != 0; }
int Yes(lua_State* L, bool v) { lua_pushboolean(L, v); return 1; }
std::vector<float> Numbers(lua_State* L, int t) {
	std::vector<float> out;
	const int n = lua_istable(L, t) ? static_cast<int>(lua_objlen(L, t)) : 0;
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, t, i);
		out.push_back(lua_tofloat(L, -1));
		lua_pop(L, 1);
	}
	return out;
}
struct Take {                       // the values in their structs' order
	const std::vector<float>& from;
	size_t at = 0;
	void One(float& v) { v = at < from.size() ? from[at] : 0.0f; ++at; }
	template<class T> void One(T& v) { v.Walk(*this); }
	template<class... T> void operator()(T&... v) { (One(v), ...); }
};

void ReadValues(CO::Values& values, const std::vector<float>& list, size_t& taken) {
	Take take{list};
	values.Walk(take);
	taken = take.at;
}

int LValues(lua_State* L) {
	Commander* r = Self(L);
	const std::vector<float> list = Numbers(L, A1);
	size_t taken = 0;
	ReadValues(r->state.values, list, taken);
	if (taken != list.size()) luaL_error(L, "KT1.Commander.Values: %d numbers, not %d", static_cast<int>(list.size()), static_cast<int>(taken));
	return 0;
}
int LDef(lua_State* L) {
	CO::Def& d = Self(L)->state.defs[Int(L, A1)];
	d.command = Bool(L, A2);
	d.mobile = Bool(L, A3);
	d.structure = Bool(L, A4);
	d.deathScale = Num(L, A5);
	d.regen = Num(L, A6);
	return 0;
}
int LCreated(lua_State* L) { Self(L)->Created(Int(L, A1)); return 0; }
int LDestroyed(lua_State* L) { Self(L)->Destroyed(Int(L, A1)); return 0; }
int LAllow(lua_State* L) { return Yes(L, Self(L)->Allow(Int(L, A1), Int(L, A2), Bool(L, A3))); }
int LBaseStores(lua_State* L) { Self(L)->BaseStores(Int(L, A1)); return 0; }
int LFrame(lua_State* L) {
	Commander* r = Self(L);
	ScopedTimer t(hashString("KT1::Commander"));
	r->Frame(Int(L, A1), Num(L, A2), Num(L, A3), Num(L, A4));
	return 0;
}
int LMoveAllow(lua_State* L) { return Yes(L, Self(L)->MoveAllow(Int(L, A1), Int(L, A2), Numbers(L, A3), Bool(L, A4))); }
int LMoveFrame(lua_State* L) { Self(L)->MoveFrame(Int(L, A1)); return 0; }
int LShotAllow(lua_State* L) { return Yes(L, Self(L)->ShotAllow(Int(L, A1), Int(L, A2))); }
int LShotCreated(lua_State* L) { Self(L)->ShotCreated(Int(L, A1), Int(L, A2)); return 0; }
int LShotGone(lua_State* L) { Self(L)->ShotGone(Int(L, A1)); return 0; }
int LImpact(lua_State* L) {
	const float p[3] = {Num(L, A2), Num(L, A3), Num(L, A4)};
	Self(L)->Impact(Int(L, A1), p, lua_isnumber(L, A5) ? lua_toint(L, A5) : Doors::NO_UNIT);
	return 0;
}
int LShotFrame(lua_State* L) { Self(L)->ShotFrame(Int(L, A1)); return 0; }
int LForget(lua_State* L) {
	Commander* r = Self(L);
	r->ShotForget(Int(L, A1));
	return 0;
}
int LMoveForget(lua_State* L) { Self(L)->state.direct.erase(Int(L, A1)); return 0; }
// a command unit removed without dying: the look's mark alone
int LGone(lua_State* L) {
	Core::Fx::CommanderBlast m;
	m.unit = Int(L, A1);
	m.killStep = gs->GetLuaSimFrame();
	m.noBlast = 1;
	DisplayEvents::Send(m);
	return 0;
}
int LDied(lua_State* L) { Self(L)->Died(Int(L, A1)); return 0; }
int LUnit(lua_State* L) {
	const Commander* r = Self(L);
	const auto it = r->state.units.find(Int(L, A1));
	if (it == r->state.units.end()) return 0;
	const CO::Unit& c = it->second;
	lua_pushnumber(L, static_cast<float>(c.born));
	lua_pushnumber(L, static_cast<float>(c.team));
	lua_pushboolean(L, c.arriving);
	lua_pushboolean(L, c.atStart);
	lua_pushboolean(L, c.dead);
	return 5;   // DESIGN: the values pushed
}
int LNotes(lua_State* L) { Self(L)->takes = true; return Doors::PushNotes(L, Self(L)->notes); }

constexpr const char* CORE = "Command unit core";
constexpr const char* DEATH = "Command unit death blast";
constexpr const char* MOVES = "Command unit order latency";
constexpr const char* SHOTS = "Command unit special shot";
constexpr int32_t SHOT_AUTO = Commander::SHOT_AUTO;
constexpr const char* AUTO_OFF = "Auto shot off";
constexpr const char* AUTO_ON = "Auto shot on";

int LAuto(lua_State* L) {
	Self(L)->SetAuto(Int(L, A1), lua_isnumber(L, A2) ? Num(L, A2) != 0 : Bool(L, A2));
	return 0;
}
int LCoreAllow(lua_State* L) {   // u, cmd, numeric player (including zero), fromLua
	Commander* r = Self(L);
	return Yes(L, r->Allow(Int(L, A1), Int(L, A2), CO::PlayerOrder(r->playerOrder, Int(L, A3), Bool(L, A4))));
}
int LPod(lua_State* L) {         // the pod and the dropships never take damage
	if (!Self(L)->Untouchable(Int(L, A1))) return 0;
	lua_pushnumber(L, 0.0f);
	lua_pushnumber(L, 0.0f);
	return 2;   // DESIGN: the values pushed
}
int LDeath(lua_State* L) {       // u, its def
	Commander* r = Self(L);
	if (!r->state.IsCommand(Int(L, A2))) return 0;
	const int u = Int(L, A1);
	if (!EcoFrameApi::HasNoBlast(u)) {
		r->Died(u);
		return 0;
	}
	EcoFrameApi::NoBlast(u, false);
	r->ShooterGone(u);   // the mark is cleared here, perhaps before ShotForget reads it
	return LGone(L);
}
int LMoveOrder(lua_State* L) {   // u, cmd, params, options
	lua_getfield(L, A4, "shift");
	const bool shift = Bool(L, -1);
	return Yes(L, Self(L)->MoveAllow(Int(L, A1), Int(L, A2), Numbers(L, A3), shift));
}
int LShotDesc(lua_State* L) {    // u, its def
	CUnit* u = Doors::Unit(Int(L, A1));
	if (u == nullptr || Self(L)->ShotOfDef(Int(L, A2)) == nullptr) return 0;
	SCommandDescription d;
	d.id = SHOT_AUTO;
	d.type = CMDTYPE_ICON_MODE;
	d.name = "Auto shot";
	d.action = "cmd_shot_auto";
	d.tooltip = "Special shot automatic mode (REQ CMD-005 v3 R1)";
	d.params = {"0", AUTO_OFF, AUTO_ON};
	d.disabled = !Self(L)->ShotOpen(*u);
	Doors::InsertDesc(*u, std::move(d));
	return 0;
}
int LShotOrder(lua_State* L) {   // u, its def, team, cmd, params
	Commander* r = Self(L);
	const int cmd = Int(L, A4);
	if ((cmd != SHOT_AUTO && cmd != CMD_MANUALFIRE) || r->ShotOfDef(Int(L, A2)) == nullptr) return Yes(L, true);
	const int u = Int(L, A1);
	if (const CUnit* unit = Doors::Unit(u); unit != nullptr && !r->ShotOpen(*unit)) return Yes(L, false);   // the upgrade is not fitted
	if (cmd == CMD_MANUALFIRE) return Yes(L, r->ShotAllow(u, Int(L, A3)));
	const std::vector<float> params = Numbers(L, A5);
	const bool on = !params.empty() && params[0] == 1.0f;
	r->SetAuto(u, on);
	return Yes(L, false);
}
bool IsShot(lua_State* L, int i) { return lua_isnumber(L, i) && Self(L)->IsShotWeapon(lua_toint(L, i)); }
int LShotMade(lua_State* L) {    // projectile, owner, weapon def
	if (IsShot(L, A3) && lua_isnumber(L, A2)) Self(L)->ShotCreated(Int(L, A1), Int(L, A2));
	return 0;
}
int LShotBlast(lua_State* L) {   // weapon def, x, y, z, attacker, projectile
	if (!IsShot(L, A1)) return Yes(L, false);
	const float p[3] = {Num(L, A2), Num(L, A3), Num(L, A4)};
	Self(L)->Impact(luaL_optint(L, A6, Doors::NO_UNIT), p, lua_isnumber(L, A5) ? lua_toint(L, A5) : Doors::NO_UNIT, lua_toint(L, A1));
	return Yes(L, false);
}

// a deputy's overcharge weapon
bool DeputyShot(const WeaponDef& wd) {
	const auto it = wd.customParams.find("cmd_shot");
	return it != wd.customParams.end() && it->second == "1";
}

} // namespace

void Commander::SetAuto(int32_t id, bool on) {
	CUnit* u = Doors::Living(id);
	if (u == nullptr || ShotOfDef(u->unitDef->id) == nullptr) return;
	if (on) state.automatic[id] = 1;
	else state.automatic.erase(id);
	Doors::EditDescParams(*u, SHOT_AUTO, {on ? "1" : "0", AUTO_OFF, AUTO_ON});
}

void Commander::LoadConfig(const LuaTable& t) {
	const LuaTable v = t.SubTable("values");
	for (int i = 1; i <= v.GetLength(); ++i) list.push_back(v.GetFloat(i, 0.0f));
	const LuaTable b = t.SubTable("arrival_full");
	for (int i = 1; i <= b.GetLength(); ++i) beats.push_back(b.GetFloat(i, 0.0f));
	const LuaTable a = t.SubTable("death_blast");
	std::vector<std::string> classes;
	a.GetKeys(classes);
	for (const std::string& c : classes) deathScale[c] = a.GetFloat(c, 1.0f);
	regen = t.GetFloat("regen", 0.0f);
	incomeTick = t.GetFloat("income_tick", 0.0f);
}

void Commander::BuildDefs() {
	size_t taken = 0;
	if (!list.empty()) ReadValues(state.values, list, taken);
	if (taken != list.size()) LOG_L(L_ERROR, "[KT1] Commander: %d values, not %d", static_cast<int>(list.size()), static_cast<int>(taken));
	ReadLong();
	const auto weapon = [](const char* name) {
		const WeaponDef* wd = weaponDefHandler->GetWeaponDef(name);
		return wd != nullptr ? static_cast<float>(wd->id) : static_cast<float>(Doors::NO_UNIT);
	};
	const UnitDef* pod = unitDefHandler->GetUnitDefByName("m1_droppod");
	state.values.arrival.podDef = pod != nullptr ? static_cast<float>(pod->id) : static_cast<float>(Doors::NO_UNIT);
	state.values.shot.weapon = weapon("hum_cmd_shot");
	state.values.death.weapon = weapon("hum_cmd_deathfx");
	shots.clear();
	shotDefs.clear();
	for (const WeaponDef& wd : weaponDefHandler->GetWeaponDefsVec()) {
		if (!DeputyShot(wd)) continue;
		shots[wd.id] = CO::ShotOf(state.values.shot, wd.id, wd.range, state.values.death.elmosPerMu, Core::Rate::StepsPerSecond(), [&wd](const char* key) -> std::optional<float> {
			const auto it = wd.customParams.find(key);
			return it != wd.customParams.end() && !it->second.empty() ? std::optional<float>(std::strtof(it->second.c_str(), nullptr)) : std::nullopt;
		});
	}
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0) continue;
		for (size_t i = 0; i < ud.NumWeapons(); ++i)
			if (const WeaponDef* wd = ud.GetWeapon(i).def; wd != nullptr && shots.count(wd->id) != 0) shotDefs[ud.id] = wd->id;
		const auto param = [&ud](const char* key) {
			const auto it = ud.customParams.find(key);
			return it != ud.customParams.end() ? it->second : std::string();
		};
		std::string cls = param("armour_class");
		if (cls.empty()) cls = "default";
		auto scale = deathScale.find(cls);
		if (scale == deathScale.end()) scale = deathScale.find("default");
		CO::Def& d = state.defs[ud.id];
		d.command = param("command_unit") == "1";
		d.mobile = ud.canmove && ud.speed > 0;
		d.structure = cls == "structure";
		d.experimental = d.mobile && param("eco_tier") == "4" && !ud.IsAirUnit() && !ud.floatOnWater;   // PARITY: EXPERIMENTAL * LAND * MOBILE
		d.size = static_cast<float>(std::min(ud.xsize, ud.zsize)) * 4.0f;   // DESIGN: xsize counts half squares of 8 elmos
		d.deathScale = scale != deathScale.end() ? scale->second : 1.0f;
		const std::string own = param("cmd_regen");
		d.regen = own.empty() ? regen : std::strtof(own.c_str(), nullptr);
		const UnitDef* ship = d.command && !param("drop_ship").empty() ? unitDefHandler->GetUnitDefByName(param("drop_ship")) : nullptr;
		d.ship = ship != nullptr ? ship->id : CO::NONE;
	}
	ships.clear();
	for (const auto& [id, d] : state.defs)
		if (d.ship != CO::NONE && !IsShip(d.ship)) LoadShip(d.ship);
}

// a dropship's numbers and its CargoBay clip, read once at load (a LuaParser of the archive, not the match's Lua)
void Commander::LoadShip(int32_t def) {
	const UnitDef* ud = unitDefHandler->GetUnitDefByID(def);
	if (ud == nullptr) return;
	const auto num = [ud](const char* key, float fallback) {
		const auto it = ud->customParams.find(key);
		return it != ud->customParams.end() ? std::strtof(it->second.c_str(), nullptr) : fallback;
	};
	Ship& s = ships[def];
	const char letter = Core::Ident::Letter(ud->ident.race);
	s.race = letter == 0 ? std::string() : std::string(1, letter);
	s.descend = num("drop_descend_s", 2.0f);   // DESIGN defaults; the unit def's customParams label them
	s.height = num("drop_height", 600.0f);
	s.open = num("drop_open_s", 2.0f);
	s.hold = num("drop_hold_s", 1.0f);
	s.climb = num("drop_climb", 300.0f);
	s.gone = num("drop_gone", 1200.0f);
	s.seconds = s.open + s.hold + num("drop_close_s", 1.6f);
	s.footX = num("drop_foot_x", 0.0f);
	s.footZ = num("drop_foot_z", -30.0f);
	s.away = num("drop_away", 30.0f);
	s.inside = std::max(0.0f, num("drop_inside", 0.0f));
	const auto bay = ud->customParams.find("drop_bay_piece");
	s.bayPiece = bay != ud->customParams.end() ? bay->second : "apron";
	const auto file = ud->customParams.find("drop_clips");
	if (file == ud->customParams.end()) return;
	LuaParser clips("scripts/clips/" + file->second, SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	clips.SetLowerKeys(false);
	clips.SetLowerCppKeys(false);
	if (!clips.Execute()) {
		LOG_L(L_ERROR, "[KT1] Commander: %s: %s", file->second.c_str(), clips.GetErrorLog().c_str());
		return;
	}
	const auto read = [&clips, &file](const char* name, Clip& into) {
		const LuaTable clip = clips.GetRoot().SubTable(name);
		if (!clip.IsValid()) {
			LOG_L(L_WARNING, "[KT1] Commander: %s has no %s clip", file->second.c_str(), name);
			return;
		}
		into.seconds = clip.GetFloat("seconds", 0.0f);
		const LuaTable pieces = clip.SubTable("pieces");
		std::vector<std::string> names;
		pieces.GetKeys(names);
		std::sort(names.begin(), names.end());   // a fixed order: synced
		for (const std::string& piece : names) {
			const LuaTable track = pieces.SubTable(piece);
			const std::string kind = track.GetString("kind", ""), axis = track.GetString("axis", "");
			if ((kind != "turn" && kind != "move") || axis.size() != 1 || axis[0] < 'x' || axis[0] > 'z') continue;
			Track t{piece, axis[0] - 'x', kind == "turn", {}};
			const LuaTable keys = track.SubTable("keys");
			for (int i = 1; i <= keys.GetLength(); ++i) {
				const LuaTable key = keys.SubTable(i);
				t.keys.push_back({key.GetFloat(1, 0.0f), key.GetFloat(2, 0.0f)});
			}
			if (!t.keys.empty()) into.tracks.push_back(std::move(t));
		}
	};
	read("Landing", s.landing);
	read("CargoBay", s.cargo);
	read("Takeoff", s.takeoff);
	s.seconds = std::max(s.seconds, s.cargo.seconds);
	CO::OpenSpan(s.cargo.tracks, s.cargo.seconds, s.doorLead, s.doorRest);
}

void Commander::LuaPasses(std::vector<LuaPass>& out) const {
	// the registry lists the passes before Start() (BuildDefs): read the shot's weapon now, or the shot pass is never listed and no shot is
	// watched (CMD-005 B to J, CMD-011-C, ORD-010-K: no impact, no hit; as AirAttack, MOV-016)
	const WeaponDef* wd = weaponDefHandler->GetWeaponDef("hum_cmd_shot");
	std::vector<int32_t> shot;
	if (wd != nullptr) shot.push_back(static_cast<int32_t>(wd->id));
	for (const WeaponDef& own : weaponDefHandler->GetWeaponDefsVec())
		if (DeputyShot(own)) shot.push_back(own.id);
	out.push_back({CORE, -10, {"GameFrame", "UnitCreated", "UnitDestroyed", "AllowCommand", "UnitPreDamaged"}, {}, {}});   // DESIGN: the gadget layer
	out.push_back({DEATH, 0, {"UnitDestroyed"}, {}, {}});
	out.push_back({MOVES, 0, {"GameFrame", "AllowCommand", "UnitDestroyed"}, {}, {}});
	if (shot.empty()) return;
	out.push_back({SHOTS, 0, {"GameFrame", "UnitCreated", "UnitDestroyed", "AllowCommand", "ProjectileCreated", "ProjectileDestroyed", "Explosion"}, shot, shot});
}

void Commander::RunPass(const std::string& name, int frame) {
	if (name == MOVES) MoveFrame(frame);
	if (name == SHOTS) ShotFrame(frame);
	if (name != CORE) return;
	if (!takes) notes.clear();
	ScopedTimer t(hashString("KT1::Commander"));
	float mass = 0, energy = 0;
	std::tie(mass, energy) = MatchOptionsApi::StartExtra();
	Frame(frame, incomeTick, mass, energy);
}

OrderAnswer Commander::PassAllow(const std::string& name, const OrderAsk& ask) {
	const int32_t cmd = ask.Id();
	if (name == CORE) return OrderSays(Allow(ask.unit, cmd, CO::PlayerOrder(playerOrder, ask.player, ask.fromLua)));
	if (name == MOVES) return OrderSays(MoveAllow(ask.unit, cmd, ask.params, ask.Shift()));
	return cmd == SHOT_AUTO || cmd == CMD_MANUALFIRE ? OrderAnswer::Ask : OrderAnswer::Nothing;
}

bool Commander::PassShot(const std::string&, bool made, int projectile, int owner, int weapon) {
	if (!made) ShotGone(projectile);
	else if (IsShotWeapon(weapon)) ShotCreated(projectile, owner);
	return true;
}

bool Commander::PassBlow(const std::string&, Blow& blow) {
	if (Untouchable(blow.def)) blow.damage = blow.push = 0;
	return true;
}
bool Commander::PassBlast(const std::string&, int weapon, const float (&at)[3], int owner, int projectile) {
	if (IsShotWeapon(weapon)) Impact(projectile, at, owner != NONE_THERE ? owner : Doors::NO_UNIT, weapon);
	return true;
}

int Commander::PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) {
	using PassDoors::Answer;
	if (name == CORE) return Answer(L, first, callin, {{"UnitCreated", LCreated, {0}}, {"UnitDestroyed", LDestroyed, {0}}, {"AllowCommand", LCoreAllow, {0, 3, 7, 9}}, {"UnitPreDamaged", LPod, {1}}});   // DESIGN: the call-ins' arguments
	if (name == DEATH) return Answer(L, first, callin, {{"UnitDestroyed", LDeath, {0, 1}}});
	if (name == MOVES) return Answer(L, first, callin, {{"AllowCommand", LMoveOrder, {0, 3, 4, 5}}, {"UnitDestroyed", LMoveForget, {0}}});   // DESIGN: the call-ins' arguments
	return Answer(L, first, callin, {{"UnitCreated", LShotDesc, {0, 1}}, {"UnitDestroyed", LForget, {0}}, {"AllowCommand", LShotOrder, {0, 1, 2, 3, 4}},   // DESIGN: the call-ins' arguments
		{"ProjectileCreated", LShotMade, {0, 1, 2}}, {"ProjectileDestroyed", LShotGone, {0}}, {"Explosion", LShotBlast, {0, 1, 2, 3, 4, 5}}});   // DESIGN: the call-ins' arguments
}

// "cmdorder:<unitID>:<cmdID>:<p1>,<p2>,...:<coded options>" (ui_select_command_unit): a player's order to his command unit
bool Commander::PlayerMessage(const std::string& msg, int player) {
	if (msg.compare(0, 9, "cmdorder:") != 0) return false;   // DESIGN: the text's length
	std::vector<std::string> part;
	size_t at = 9;                                           // DESIGN: the text's length
	for (size_t i = msg.find(':', at); i != std::string::npos; at = i + 1, i = msg.find(':', at)) part.push_back(msg.substr(at, i - at));
	part.push_back(msg.substr(at));
	const auto whole = [](const std::string& s) { return !s.empty() && s.find_first_not_of("0123456789", s[0] == '-' ? 1 : 0) == std::string::npos && s != "-"; };
	if (part.size() != 4 || !whole(part[0]) || !whole(part[1]) || !whole(part[3])) return true;   // DESIGN: the text's parts
	const int32_t id = std::atoi(part[0].c_str());
	CUnit* u = Doors::Unit(id);
	if (u == nullptr || state.units.count(id) == 0 || !playerHandler.IsValidPlayer(player)) return true;
	const CPlayer* p = playerHandler.Player(player);
	if (p->spectator || p->team != u->team) return true;
	std::vector<float> params;
	const char* s = part[2].c_str();   // DESIGN: the text's parts
	while (*s != '\0') {
		char* end = nullptr;
		const float v = std::strtof(s, &end);
		if (end != s) params.push_back(v);
		s = *end == ',' || (end == s && *end != '\0') ? end + 1 : end;
	}
	playerOrder = true;
	Doors::Order(*u, std::atoi(part[1].c_str()), params, std::atoi(part[3].c_str()));   // DESIGN: the text's parts
	playerOrder = false;
	return true;
}

void Commander::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"Values", LValues}, {"Def", LDef}, {"Created", LCreated}, {"Destroyed", LDestroyed}, {"Allow", LAllow},
		{"BaseStores", LBaseStores}, {"Frame", LFrame}, {"MoveAllow", LMoveAllow}, {"MoveFrame", LMoveFrame}, {"MoveForget", LMoveForget},
		{"ShotAllow", LShotAllow}, {"Auto", LAuto}, {"ShotCreated", LShotCreated}, {"ShotGone", LShotGone}, {"Impact", LImpact},
		{"ShotFrame", LShotFrame}, {"Forget", LForget}, {"Died", LDied}, {"Gone", LGone}, {"Unit", LUnit}, {"Notes", LNotes}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
