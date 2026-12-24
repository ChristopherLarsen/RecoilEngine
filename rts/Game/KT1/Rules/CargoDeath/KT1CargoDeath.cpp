/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: CargoDeath (version 1; LUA-FREE S13). Cargo of a destroyed transport (REQ ORD-014; the gadget's header says each rule).
//
// Replaces:   LuaRules/Gadgets/ord_cargo_death.lua. While it is on that gadget hands its call-ins over at its own place, credits the
//             killer and releases the wrecks.
// Switch:     mod option kt1_cargodeath (default off); needs kt1_carry on
// Config:     gamedata/kt1/cargodeath.lua: the carry list; the rest from the unit defs' custom params
// Timer:      KT1::CargoDeath
// Lua:        Spring.KT1.CargoDeath (CargoDeathLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: the [CARGO] trace lines are left out.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cstdlib>

#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/CargoDeath/CargoKiller.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Veterancy/VetApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Lua/LuaParser.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace CD = Core::CargoDeath;

namespace {
constexpr const char* NAME = "CargoDeath";
}

CargoDeath::CargoDeath() : Rule({NAME, 1, true, "LuaRules/Gadgets/ord_cargo_death.lua", false, false, true, Core::Registry::Persist::Saved}) {}

CargoDeath* CargoDeath::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<CargoDeath*>(r) : nullptr;
}

void CargoDeath::Start() {
	CTimeProfiler::RegisterTimer("KT1::CargoDeath");
	BuildDefs();
	if (Carry::Find() != nullptr) return;
	LOG_L(L_FATAL, "[KT1] kt1_cargodeath needs kt1_carry on");
	std::abort();
}

void CargoDeath::LoadConfig(const LuaTable& t) {
	const auto list = [&t](const char* key) {
		std::vector<std::string> out;
		const LuaTable l = t.SubTable(key);
		for (int i = 1; i <= l.GetLength(); ++i) out.push_back(l.GetString(i, ""));
		return out;
	};
	insideCodes = list("inside");
	outsideCodes = list("outside");
}

// REQ ORD-014 R0: the carry list by code, else inside when it has internal storage
void CargoDeath::BuildDefs() {
	const auto has = [](const std::vector<std::string>& l, const std::string& c) { return std::find(l.begin(), l.end(), c) != l.end(); };
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {
		if (ud.id <= 0) continue;
		const auto param = [&ud](const char* key) {
			const auto it = ud.customParams.find(key);
			return it != ud.customParams.end() ? it->second : std::string();
		};
		const std::string code = param("eco_code");
		const bool inside = has(insideCodes, code) || (!has(outsideCodes, code) && ud.customParams.find("spc_carry_storage_slots") != ud.customParams.end());
		if (inside) state.inside.insert(ud.id);
		if (param("command_unit") == "1") state.command.insert(ud.id);
	}
}

void CargoDeath::LuaPasses(std::vector<LuaPass>& out) const {
	out.push_back({"Cargo death", 1, {"GameFrame", "UnitDamaged", "UnitLoaded", "UnitUnloaded", "UnitDestroyed", "UnitCreated"}, {}, {}});
}
void CargoDeath::RunPass(const std::string&, int frame) {
	Frame(frame);
	Flush();
}

bool CargoDeath::NoBlast(int32_t unit, int32_t weaponDef) {
	const CD::Fate* f = FateOf(unit, weaponDef);
	Flush();
	return f != nullptr && f->kind != CD::COMMAND;   // R3 keeps it
}

void CargoDeath::FallStarted(int32_t t, int32_t team, int32_t attacker, int32_t attackerTeam) {
	if (FallBegins(t)) Veterancy::CreditCargo(t, team, attacker, attackerTeam);   // R5, before the cargo goes
	const CargoKiller::Scope killer(attackerTeam);
	Fall(t);
	Flush();
}

void CargoDeath::Flush() {
	std::vector<Doors::Note> list;
	list.swap(notes);
	for (Doors::Note& n : list) {
		if (n.kind == "log") {
			if (takes) notes.push_back(std::move(n));
			continue;
		}
		const std::vector<float>& v = n.values;   // unit, x, y, z, step
		Wrecks::ReleaseAt(static_cast<int>(v[0]), v[1], v[2], v[3], static_cast<int>(v[4]));   // DESIGN: the note's values
	}
}

void CargoDeath::Save(Core::Registry::Writer& w) const {
	CD::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool CargoDeath::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != CD::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

const char* CargoDeath::Name(int32_t kind) {
	switch (kind) {
		case CD::HOLD: return "hold";
		case CD::COMMAND: return "command";
		case CD::REMOVE: return "remove";
		default: return "landed";
	}
}

void CargoDeath::Note(int32_t c, int32_t t, const char* kind, float x, float z) {
	notes.push_back({"log", {static_cast<float>(gs->GetLuaSimFrame()), static_cast<float>(c), static_cast<float>(t), x, z}, kind});
}

// ------------------------------------------------------------------ what is aboard
int32_t CargoDeath::Transporter(int32_t id) const {
	const CUnit* u = Doors::Unit(id);
	if (u != nullptr && u->GetTransporter() != nullptr) return u->GetTransporter()->id;
	const auto it = state.carrier.find(id);   // the engine clears the link before the cargo's death
	return it != state.carrier.end() ? it->second : Doors::NO_UNIT;
}

bool CargoDeath::Inside(int32_t t) const {
	const CUnit* u = Doors::Unit(t);
	return u != nullptr && state.inside.count(u->unitDef->id) > 0;
}

std::vector<int32_t> CargoDeath::Aboard(int32_t t) const {
	std::vector<int32_t> out;
	if (const CUnit* u = Doors::Unit(t))
		for (const CUnit::TransportedUnit& c : u->transportedUnits) out.push_back(c.unit->id);
	return out;
}

std::vector<int32_t> CargoDeath::Stored(int32_t t) const {
	const Carry* c = Carry::Find();
	if (c == nullptr) return {};
	const auto it = c->state.stored.find(t);
	return it != c->state.stored.end() ? it->second : std::vector<int32_t>();
}

std::vector<CD::Place> CargoDeath::Offsets(int32_t t, const std::vector<int32_t>& list) const {
	const CUnit* u = Doors::Unit(t);
	std::vector<std::pair<float, float>> off;
	for (const int32_t id : list) {
		const CUnit* c = Doors::Unit(id);
		if (c != nullptr && u != nullptr) off.emplace_back(c->pos.x - u->pos.x, c->pos.z - u->pos.z);
		else off.emplace_back(0.0f, 0.0f);
	}
	CD::Cut(off);
	std::vector<CD::Place> out;
	for (size_t i = 0; i < list.size(); ++i) out.push_back({list[i], off[i].first, off[i].second});
	return out;
}

// ------------------------------------------------------------------ fates
void CargoDeath::RemoveTree(int32_t id, int32_t t) {   // R4: deepest first
	for (const int32_t n : Aboard(id)) RemoveTree(n, id);
	CD::Fate f;
	f.kind = CD::REMOVE;
	f.frame = gs->GetLuaSimFrame();
	state.fate[id] = f;
	Note(id, t, "remove");
	if (CUnit* u = Doors::Unit(id)) Doors::Kill(*u, false, true);
}

int32_t CargoDeath::RemoveStored(int32_t t) {   // R4: a carrier's stored aircraft
	const std::vector<int32_t> list = Stored(t);
	for (const int32_t a : list) {
		if (Doors::Living(a) == nullptr || state.fate.count(a) > 0) continue;
		state.carrier[a] = t;                              // veterancy credits it to the carrier's killer
		RemoveTree(a, t);
		if (Doors::Living(a) != nullptr) state.orphans.push_back(a);
	}
	return static_cast<int32_t>(list.size());
}

CargoDeath::Fate CargoDeath::Decide(int32_t c, int32_t t) {
	CD::Fate f;
	f.frame = gs->GetLuaSimFrame();
	if (Transporter(t) != Doors::NO_UNIT || Inside(t)) {   // R4
		f.kind = CD::REMOVE;
		return f;
	}
	const CUnit* u = Doors::Unit(c);
	if (u != nullptr && state.command.count(u->unitDef->id) > 0) {   // R3
		f.kind = CD::COMMAND;
		return f;
	}
	const auto it = state.places.find(t);
	if (it == state.places.end() || it->second.frame != f.frame) {   // this death's offsets, once
		std::vector<int32_t> list = Aboard(t);
		if (std::find(list.begin(), list.end(), c) == list.end()) list.insert(list.begin(), c);
		state.places[t] = {f.frame, Offsets(t, list)};
	}
	float dx = 0, dz = 0;
	for (const CD::Place& p : state.places[t].list) if (p.unit == c) { dx = p.dx; dz = p.dz; }
	const CUnit* transport = Doors::Unit(t);
	f.kind = CD::LANDED;                                   // R7, D1
	f.x = (transport != nullptr ? transport->pos.x : 0.0f) + dx;
	f.z = (transport != nullptr ? transport->pos.z : 0.0f) + dz;
	return f;
}

const CargoDeath::Fate* CargoDeath::FateOf(int32_t id, int32_t weaponDef) {
	const auto it = state.fate.find(id);
	if (it != state.fate.end()) return &it->second;
	const int32_t t = Transporter(id);
	if (t == Doors::NO_UNIT) return nullptr;
	const CUnit* u = Doors::Unit(t);
	const bool dying = weaponDef == -CSolidObject::DAMAGE_TRANSPORT_KILLED || (u != nullptr && (u->isDead || u->health <= 0));
	if (!dying) return nullptr;                            // killed alone: CMB-008 R4
	const Fate f = Decide(id, t);
	state.fate[id] = f;
	if (f.kind != CD::HOLD) Note(id, t, Name(f.kind), f.x, f.z);
	return &state.fate[id];
}

// ------------------------------------------------------------------ a transport's death
bool CargoDeath::FallBegins(int32_t t) {
	return state.handled.count(t) == 0 && (!Aboard(t).empty() || !Stored(t).empty());
}

// R1 to R4 for a transport whose killing hit starts its fall, while the cargo is still aboard
void CargoDeath::Fall(int32_t t) {
	if (state.handled.count(t) > 0) return;
	const int32_t f = gs->GetLuaSimFrame();
	state.handled[t] = f;
	const std::vector<int32_t> cargo = Aboard(t);
	if (cargo.empty() && Stored(t).empty()) return;
	RemoveStored(t);
	if (cargo.empty()) return;
	if (Inside(t)) {
		for (const int32_t c : cargo) RemoveTree(c, t);
		return;
	}
	const std::vector<CD::Place> off = Offsets(t, cargo);
	state.deferred[t] = {f, {}};
	std::vector<int32_t> command;
	for (const CD::Place& p : off) {                       // the other cargo first: a command blast finds none of it alive
		for (const int32_t n : Aboard(p.unit)) RemoveTree(n, p.unit);
		CUnit* u = Doors::Unit(p.unit);
		if (u != nullptr && state.command.count(u->unitDef->id) > 0) {
			command.push_back(p.unit);
			continue;
		}
		state.fate[p.unit] = {CD::HOLD, f, 0, 0};
		state.deferred[t].list.push_back(p);
		Note(p.unit, t, "killed");
		if (u != nullptr) Doors::Kill(*u, false, false);   // R2: dead now, its sequence at the contact
	}
	for (const int32_t c : command) {                      // R3: its death sequence now, with its blast
		state.fate[c] = {CD::COMMAND, f, 0, 0};
		Note(c, t, "command");
		if (CUnit* u = Doors::Unit(c)) Doors::Kill(*u, false, false);
	}
}

bool CargoDeath::Lethal(int32_t id) const {
	const CUnit* u = Doors::Unit(id);
	return u != nullptr && u->health <= 0 && state.handled.count(id) == 0 && (!u->transportedUnits.empty() || !Stored(id).empty());
}

// R1, R3, R4, R7: the lethal hit of a transport that does not fall, before the engine's kill releases the cargo
void CargoDeath::GroundKill(int32_t t) {
	state.handled[t] = gs->GetLuaSimFrame();
	RemoveStored(t);
	for (const int32_t c : Aboard(t)) {
		if (state.fate.count(c) > 0 || Doors::Living(c) == nullptr) continue;
		const Fate s = Decide(c, t);
		if (s.kind == CD::REMOVE) {
			RemoveTree(c, t);
			continue;
		}
		for (const int32_t n : Aboard(c)) RemoveTree(n, c);
		state.fate[c] = s;
		Note(c, t, Name(s.kind), s.x, s.z);
		if (CUnit* u = Doors::Unit(c)) Doors::Kill(*u, false, false);
	}
}

void CargoDeath::Contact(int32_t t, int32_t f, float x, float y, float z, bool recorded) {   // R2, R8
	const auto it = state.deferred.find(t);
	if (it == state.deferred.end()) return;
	const CD::Places d = it->second;
	state.deferred.erase(it);
	const CUnit* u = Doors::Unit(t);
	if ((!recorded || f < d.frame) && u != nullptr) {
		f = gs->GetLuaSimFrame();
		x = u->pos.x; y = u->pos.y; z = u->pos.z;
	}
	for (const CD::Place& p : d.list) {
		Note(p.unit, t, "sequence", x + p.dx, z + p.dz);
		notes.push_back({"release", {static_cast<float>(p.unit), x + p.dx, y, z + p.dz, static_cast<float>(f)}, ""});
	}
}

void CargoDeath::Destroyed(int32_t t) {
	state.handled.erase(t);
	for (const int32_t c : Aboard(t)) {                    // the transport's event came before its cargo's
		if (state.fate.count(c) > 0) continue;
		const Fate s = Decide(c, t);
		if (s.kind == CD::REMOVE) {
			RemoveTree(c, t);
			continue;
		}
		state.fate[c] = s;
		Note(c, t, Name(s.kind), s.x, s.z);
		if (CUnit* u = Doors::Unit(c)) Doors::Kill(*u, false, false);
	}
}

void CargoDeath::Created(int32_t u) {
	state.fate.erase(u);
	state.handled.erase(u);
	state.deferred.erase(u);
	state.places.erase(u);
	state.carrier.erase(u);
}

void CargoDeath::Frame(int32_t f) {
	if (!state.orphans.empty()) {                          // stored aircraft, refused last frame
		std::vector<int32_t> list;
		list.swap(state.orphans);
		const CargoKiller::Scope killer(Doors::NO_UNIT);     // still lost; whose kill it was is not kept
		for (const int32_t a : list) if (CUnit* u = Doors::Living(a)) Doors::Kill(*u, false, true);
	}
	std::erase_if(state.fate, [f](const auto& e) { return e.second.frame < f - 1; });
	std::erase_if(state.places, [f](const auto& e) { return e.second.frame < f - 1; });
}

// ORDER: 4800, after Carry (4760), whose stored aircraft it reads
KT1_REGISTER_SYSTEM(CargoDeath, 4800, CargoDeath)

} // namespace KT1
