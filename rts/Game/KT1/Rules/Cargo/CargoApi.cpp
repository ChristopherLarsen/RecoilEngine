/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Cargo: CargoApi.h over Core/Cargo/CargoRoom (LUA-FREE S12).

#include "CargoApi.h"

#include <cmath>
#include <cstdlib>
#include <string>

#include "Game/KT1/Core/Cargo/CargoRoom.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/FileSystem/VFSModes.h"

namespace KT1::Cargo {

namespace CC = Core::Cargo;

namespace {

constexpr const char* CONFIG = "gamedata/kt1/cargo.lua";
constexpr int MAX_CLASS_KEY = 32;          // DESIGN: carry_class keys looked at in size_of_class (the pack uses 1-10)
constexpr float NOTE_JOIN_S = 2;           // PLACEHOLDER (spc_cargo.lua NOTE_JOIN = 2 * FPS)

struct Def {
	bool hasSlots = false;
	CC::Room slots{};
	int32_t capacity = 1;
	int32_t size = CC::NO_SIZE;
	bool command = false;
	bool carriesCommand = false;
	float mass = 0;                        // LoadMass
};

CC::RoomModel model;
std::vector<Def> defs;                     // by unit def id

// Lua tonumber(x) or 0
float Num(const spring::unordered_map<std::string, std::string>& cp, const char* key) {
	const auto it = cp.find(key);
	if (it == cp.end()) return 0;
	char* end = nullptr;
	const double d = std::strtod(it->second.c_str(), &end);   // KT1 lint: allow double Lua tonumber reads the text with strtod
	return (end == it->second.c_str()) ? 0 : static_cast<float>(d);
}

void ReadRows(const LuaTable& t, std::array<CC::Room, CC::CLASSES>& rows) {
	for (int z = 0; z < CC::CLASSES; ++z) {
		const LuaTable row = t.SubTable(z + 1);
		for (int k = 0; k < CC::CLASSES; ++k) rows[z][k] = row.GetFloat(k + 1, 0);
	}
}

CC::Transport ViewOf(const CUnit* t) {
	CC::Transport v;
	const Def& d = defs[t->unitDef->id];
	v.hasSlots = d.hasSlots;
	v.slots = d.slots;
	v.capacity = d.capacity;
	v.carriesCommand = d.carriesCommand;
	for (const CUnit::TransportedUnit& tu : t->transportedUnits)
		v.aboard.push_back(tu.unit != nullptr ? defs[tu.unit->unitDef->id].size : CC::NO_SIZE);
	return v;
}

bool Known(const CUnit* u) { return u != nullptr && u->unitDef->id >= 0 && static_cast<size_t>(u->unitDef->id) < defs.size(); }

} // namespace

void Init() {
	LuaParser parser(CONFIG, SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	KT1::Data::AddModOptions(parser);
	parser.Execute();
	const LuaTable root = parser.GetRoot();
	model = CC::RoomModel{};
	ReadRows(root.SubTable("need"), model.need);
	ReadRows(root.SubTable("use"), model.use);
	const LuaTable size = root.SubTable("size_of_class");
	const auto masses = MatchFacts::Design() ? std::nullopt : MatchFacts::Table("gamedata/ord_load_mass");
	const int n = unitDefHandler->NumUnitDefs();
	defs.assign(n + 1, Def{});
	for (int id = 1; id <= n; ++id) {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud == nullptr) continue;
		const auto& cp = ud->customParams;
		Def& d = defs[id];
		const auto flag = [&cp](const char* key) {
			const auto it = cp.find(key);
			return it != cp.end() && (it->second == "1" || it->second == "true");
		};
		// by def name, else by the roster code it stands for (a test unit of that kind)
		const auto code = cp.find("eco_code");
		std::string kind = code != cp.end() ? code->second : std::string();
		for (char& c : kind) c = c == '-' ? '_' : (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
		const Data::Node* named = MatchFacts::At(masses ? &*masses : nullptr, ud->name.c_str());
		d.mass = MatchFacts::Number(named != nullptr ? named : MatchFacts::At(masses ? &*masses : nullptr, kind.c_str()), ud->mass);
		d.command = flag("command_unit");
		d.carriesCommand = flag("spc_carries_command");
		d.hasSlots = cp.count("spc_slots_small") || cp.count("spc_slots_medium") || cp.count("spc_slots_large");
		d.slots = {Num(cp, "spc_slots_small"), Num(cp, "spc_slots_medium"), Num(cp, "spc_slots_large")};
		d.capacity = ud->transportCapacity;   // the Lua's `or 1` only applies to a missing field; the engine always has one
		const int cls = static_cast<int>(Num(cp, "carry_class"));
		if (cls >= 1 && cls <= MAX_CLASS_KEY) {
			const int z = size.GetInt(cls, 0);
			d.size = (z >= 1 && z <= CC::CLASSES) ? z - 1 : CC::NO_SIZE;
		}
	}
}

float LoadMass(int32_t def) { return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[def].mass : 0.0f; }

void SelectLoad(int32_t transport, std::span<const int32_t> cands, std::vector<int32_t>& taken, std::vector<int32_t>& left, std::span<const int32_t> reserved) {
	taken.clear();
	left.clear();
	const CUnit* t = unitHandler.GetUnit(transport);
	if (!Known(t)) return;
	const auto sizeOf = [t](const CUnit* u) {
		const bool allowed = Known(u) && (!defs[u->unitDef->id].command || defs[t->unitDef->id].carriesCommand);
		return allowed ? defs[u->unitDef->id].size : CC::NO_SIZE;
	};
	CC::Transport view = ViewOf(t);
	for (const int32_t r : reserved)
		if (const CUnit* u = unitHandler.GetUnit(r); u != nullptr && u->GetTransporter() == nullptr) CC::TakePlace(view, sizeOf(u), model);
	std::vector<int32_t> given;
	std::vector<float> mass, dist2;
	for (const int32_t c : cands) {
		const CUnit* u = unitHandler.GetUnit(c);
		given.push_back(sizeOf(u));
		mass.push_back(u != nullptr ? LoadMass(u->unitDef->id) : 0.0f);
		dist2.push_back(u != nullptr ? u->pos.SqDistance2D(t->pos) : 0.0f);
	}
	const std::vector<int32_t> order = CC::LoadOrder(mass, dist2);
	std::vector<int32_t> sizes, ti, li;
	for (const int32_t i : order) sizes.push_back(given[i]);
	CC::SelectLoad(view, sizes, model, ti, li);
	for (const int32_t i : ti) taken.push_back(cands[order[i]]);
	for (const int32_t i : li) left.push_back(cands[order[i]]);
}

bool Full(int32_t transport) {
	const CUnit* t = unitHandler.GetUnit(transport);
	return Known(t) && CC::Full(ViewOf(t), model);
}

bool Ready() { return !defs.empty(); }

std::vector<Lift> Spread(std::span<const int32_t> transports, std::span<const int32_t> riders) {
	std::vector<Lift> out;
	std::vector<const CUnit*> ts;
	std::vector<CC::Transport> views;
	float mx = 0, mz = 0;
	for (const int32_t id : transports) {
		const CUnit* t = unitHandler.GetUnit(id);
		if (!Known(t)) continue;
		ts.push_back(t);
		views.push_back(ViewOf(t));
		mx += t->pos.x;
		mz += t->pos.z;
	}
	if (ts.empty()) return out;
	mx /= static_cast<float>(ts.size());
	mz /= static_cast<float>(ts.size());
	std::vector<const CUnit*> us;
	std::vector<CC::LoadUnit> loads;
	for (const int32_t id : riders) {
		const CUnit* u = unitHandler.GetUnit(id);
		if (!Known(u)) continue;
		const float dx = u->pos.x - mx, dz = u->pos.z - mz;
		us.push_back(u);
		loads.push_back({defs[u->unitDef->id].size, dx * dx + dz * dz, defs[u->unitDef->id].command});
	}
	const std::vector<int32_t> at = CC::SpreadLoad(views, loads, model);
	for (size_t i = 0; i < at.size(); ++i) if (at[i] >= 0) out.push_back({ts[at[i]]->id, us[i]->id});
	return out;
}

// Lua GG.SpcCargo.NoteRefused(t, n, add)
void NoteRefused(int32_t transport, int32_t n, bool add, int32_t frame) {
	CUnit* t = unitHandler.GetUnit(transport);
	if (n <= 0 || t == nullptr || !Check::MayWrite()) return;
	if (add) {
		// the last note, from the same rules params spc_cargo.lua writes
		const auto pn = t->modParams.find("cargo_refused_n");
		const auto pf = t->modParams.find("cargo_refused_f");
		if (pn != t->modParams.end() && pf != t->modParams.end()) {
			const float* nv = std::get_if<float>(&pn->second.value);
			const float* fv = std::get_if<float>(&pf->second.value);
			const float join = NOTE_JOIN_S * static_cast<float>(Core::Rate::StepsPerSecond());
			if (nv != nullptr && fv != nullptr && static_cast<float>(frame) - *fv <= join) n = n + static_cast<int32_t>(*nv);
		}
	}
	// Lua: Spring.SetUnitRulesParam(t, key, value, { allied = true })
	auto& rn = t->modParams["cargo_refused_n"];
	rn.value.emplace<float>(static_cast<float>(n));
	rn.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
	auto& rf = t->modParams["cargo_refused_f"];
	rf.value.emplace<float>(static_cast<float>(frame));
	rf.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
}

} // namespace KT1::Cargo
