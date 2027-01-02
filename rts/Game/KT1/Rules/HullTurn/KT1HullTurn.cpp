/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: HullTurn (version 1). A unit whose target is outside every weapon's arc turns its hull to bring it in
// (REQ MOV-005 v4 R6, R7). Ported from cmb_hullturn.lua as the Lua has it (LUA-FREE S19; port, then correct).
//
// Replaces:   LuaRules/Gadgets/cmb_hullturn.lua (it runs when this rule is off or in check mode)
// Switch:     mod option kt1_hullturn = 0 (default) / 1 / check
// Config:     none: HullTurnConfig.h has the values and labels
// Phases:     FrameStart  tracks finished and destroyed units. The visit of the due ones (turning, or (f + id) % check == 0)
//             runs from cmb_hullturn's GameFrame (layer 10: Spring.KT1.HullTurn.Step) once it calls CallsStep, else here
// State:      per unit: turning, free (Core/HullTurn); in the sync checksum when on
// Saved game: Persist::Saved (LUA-FREE H06), Core/HullTurn/HullTurnSave.h: each tracked unit's def, turning and free,
//             switchOK, and CallsStep as the gadget set it. Rebuilt, not saved: the def specs, params and move type kinds (the
//             engine saves the heading and supcomHeadingFree). A load in check mode is refused
// Writes:     CSolidObject::ForcedSpin (as Spring.SetUnitDirection); CSupComGroundMoveType::SetHeadingFree (as
//             Spring.MoveCtrl.SetGroundMoveTypeData "supcomHeadingFree"); both through c.Write, skipped in check
// Check:      Check::Native "face" (the heading, radians) and "turning" per visited unit; the gadget answers the same
//             visit with Spring.KT1.Check.Answer("HullTurn", "face" | "turning", unitID, 0, 0, value)
// Lua:        Spring.KT1.HullTurn.Turning(unitID), .Tracked(unitID): GG.HullTurn's two readers
// Determinism: visits in ascending unit id (the Lua's list order cannot reach a result: a visit writes only its own
//             unit's heading and reads no other unit's); maths in Core in the Lua's order, trig from the engine.
// Doc:        game-build docs/engine/rules/hullturn.md

#include "Game/KT1/Data/Check.h"
#include "HullTurnConfig.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "Game/KT1/Core/HullTurn/HullTurnCore.h"
#include "Game/KT1/Core/HullTurn/HullTurnSave.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SyncState.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/AMove/AMoveApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace HT = Core::HullTurn;
using Core::SimHost::Event;
using Core::SimHost::EventType;
using Core::SimHost::MaskOf;
using Core::SimHost::Phase;

constexpr const char* NAME = "HullTurn";
constexpr int PHASE_ORDER = 100;            // DESIGN: after Targeting (0) in FrameStart: the Lua gadget had layer 10, the gun gadget 0
constexpr float FULL_ARC_DEG = 180;          // DESIGN: a weapon with no yaw_range turns all round (the Lua default)
constexpr float FIRE_TOLERANCE_DEG = 2;      // DESIGN: the Lua default fire_tolerance
constexpr float SLAVED_ARC_DEG = 1;          // the original's SlavedToBodyArcRange default (RUnitBlueprint)
constexpr float ANGLE_UNITS = 65536;         // DESIGN (engine fact): the turn rate counts a full turn as 65536 angle units
constexpr int32_t GROUND_PARAMS = 3;         // DESIGN (engine fact): a command with x, y, z is a ground point
constexpr int32_t KIND_POS = 2;              // DESIGN (engine fact): the Lua weapon-target kind of a ground point (Target_Pos)

float EngAtan2(float y, float x) { return math::atan2(y, x); }
float EngSin(float a) { return math::sin(a); }
float EngCos(float a) { return math::cos(a); }

// Lua: tonumber(cp[key] or def): a string becomes a number by strtod, then the Lua number (float)
float ParamNum(const spring::unordered_map<std::string, std::string>& cp, const char* key, float def) {
	const auto it = cp.find(key);
	if (it == cp.end()) return def;
	return static_cast<float>(std::strtod(it->second.c_str(), nullptr));
}

// a flag customParam: "1" or "true" (a def's Lua boolean reaches customParams as "true")
bool ParamOn(const spring::unordered_map<std::string, std::string>& cp, const char* key) {
	const auto it = cp.find(key);
	return it != cp.end() && (it->second == "true" || std::strtod(it->second.c_str(), nullptr) != 0);
}

constexpr double PASS_LAYER = 10;   // KT1 lint: allow double,number-label cmb_hullturn's layer

class HullTurn : public Rule {
public:
	void LuaPasses(std::vector<LuaPass>& out) const override { out.push_back({"Hull turn to aim", PASS_LAYER, {}}); }   // H07: cmb_hullturn's place
	void RunPass(const std::string&, int) override {
		if (!luaSteps) return;
		const Core::SimHost::EventBatch none;
		const bool check = SwitchMode() == Mode::Check;
		const SimContext c{gs->frameNum, Phase::FrameStart, Core::SimHost::IdRange::All(), none, check};
		const Check::Running running(NAME, check);
		const ScopedTimer timer(hashString(TimerName().c_str()));   // the visit's cost stays under KT1::HullTurn
		Visit(c);
	}
	HullTurn() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_hullturn.lua", false, true, false, Core::Registry::Persist::Saved}) {}

	void LoadConfig(const LuaTable& cfg) override {
		config.check_s = cfg.GetFloat("check_s", config.check_s);
		config.rest_speed_s = cfg.GetFloat("rest_speed_s", config.rest_speed_s);
		config.done_rad = cfg.GetFloat("done_rad", config.done_rad);
		config.axis_rad = cfg.GetFloat("axis_rad", config.axis_rad);
		config.attack_move_cmd = cfg.GetInt("attack_move_cmd", config.attack_move_cmd);
		checkSteps = Core::Rate::Every(config.check_s);
		// per step in float: the bits of the Lua's per-frame literal at 30 steps per second
		params.rest = config.rest_speed_s / static_cast<float>(Core::Rate::StepsPerSecond());
		params.done = config.done_rad;
		params.axis = config.axis_rad;
		trig = {EngAtan2, EngSin, EngCos, math::PI};
		units.assign(MAX_UNITS, Unit{});
		RegisterPhases();
		if (SwitchMode() != Mode::Check) RegisterSync();
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("check_s", config.check_s);
		v.Add("rest_speed_s", config.rest_speed_s);
		v.Add("done_rad", config.done_rad);
		v.Add("axis_rad", config.axis_rad);
	}

	void Start() override { ReadDefs(); }

	uint32_t SaveVersion() const override { return HT::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		HT::Saved saved;
		saved.luaSteps = luaSteps;
		saved.shared = shared;
		for (const int32_t id : ids) saved.units.push_back({id, units[id].def, units[id].s});
		HT::SaveHullTurn(saved, out);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		HT::Saved saved;
		if ((version != HT::SAVE_VERSION && version != 1) || SwitchMode() != Mode::On || !ids.empty()) return false;
		if (!HT::LoadHullTurn(saved, units.size(), has, in, version)) return false;
		luaSteps = saved.luaSteps;
		shared = saved.shared;
		for (const HT::SavedUnit& u : saved.units) {
			Add(u.id, u.def);
			units[u.id].s = u.s;
		}
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Turning", LTurning);
		LuaPushRawNamedCFunc(L, "Tracked", LTracked);
		LuaPushRawNamedCFunc(L, "CallsStep", LCallsStep);
		LuaPushRawNamedCFunc(L, "Step", LStep);
	}

private:
	bool luaSteps = true;   // false: the pass at cmb_hullturn's layer is off: Visit runs there, not at FrameStart
	struct Unit {
		bool tracked = false;
		int32_t def = 0;
		HT::UnitState s;
		bool groundMove = false;   // its own move type, read once when tracked; MoveCtrl swaps in a script move type for a
		bool supComMove = false;   // while (anm_hold.lua), so each visit also asks UsingScriptMoveType()
	};

	// Lua: the spec table, one entry per def that can turn and has a weapon with a limited arc
	void ReadDefs() {
		const int n = unitDefHandler->NumUnitDefs();
		specs.assign(n + 1, HT::DefSpec{});
		has.assign(n + 1, 0);
		const float pi = math::PI;
		const float tau = pi + pi;   // Lua: 2 * math.pi
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			if (ud == nullptr || !ud->canmove || ud->canfly || !(ud->turnRate > 0) || ud->weapons.empty()) continue;
			HT::DefSpec s;
			bool limited = false;
			for (const UnitDefWeapon& w : ud->weapons) {
				if (s.weapons >= HT::MAX_WEAPONS || w.def == nullptr) break;
				const float arc = ParamNum(w.def->customParams, "yaw_range", FULL_ARC_DEG) * math::DEG_TO_RAD;
				const float tol = ParamNum(w.def->customParams, "fire_tolerance", FIRE_TOLERANCE_DEG) * math::DEG_TO_RAD;
				const float centre = ParamNum(w.def->customParams, "yaw_center", 0) * math::DEG_TO_RAD;   // port 06-085
				// the original's SlavedToBody and SlavedToBodyArcRange (default 1 degree, RUnitBlueprint)
				const bool slaved = ParamOn(w.def->customParams, "slaved_to_body");
				const float slavedArc = ParamNum(w.def->customParams, "slaved_arc", SLAVED_ARC_DEG) * math::DEG_TO_RAD;
				s.w[s.weapons++] = {arc, tol, centre, slaved, slavedArc};
				if (arc < pi || (slaved && slavedArc < pi)) limited = true;
			}
			const MoveDef* md = (ud->pathType != -1U) ? moveDefHandler.GetMoveDefByPathType(ud->pathType) : nullptr;
			s.hover = (md != nullptr && md->name.find("hover") != std::string::npos)
				|| ud->customParams.find("supcom_hover_height") != ud->customParams.end();
			s.step = ud->turnRate * tau / ANGLE_UNITS;
			// recheck 03-112: a hover hull yaws at its facing rate (deg/s) when the def has one, as the move type turns its body
			const float facingDeg = ParamNum(ud->customParams, "supcom_turn_facing_rate", 0.0f);
			if (s.hover && facingDeg > 0.0f) s.step = facingDeg * math::DEG_TO_RAD / GAME_SPEED;
			if (limited) { specs[d] = s; has[d] = 1; }
		}
	}

	void RegisterPhases() {
		const auto mask = MaskOf(EventType::UnitFinished) | MaskOf(EventType::UnitDestroyed);
		// Track takes the unit events at FrameStart. Visit reads orders, fire states and weapon targets that Lua gadgets set
		// in their GameFrame, so it runs from cmb_hullturn's GameFrame (layer 10, the Lua's place: Spring.KT1.HullTurn.Step)
		// once the gadget says it calls Step; until then at FrameStart (docs/engine/LUA-FREE-RUN-ORDER.md)
		Phases::Add(NAME, Phase::FrameStart, PHASE_ORDER, mask, [this](const SimContext& c) { Track(c); if (!luaSteps) Visit(c); });
	}

	void RegisterSync() {
		SyncState::Add(NAME, "units", [this](Core::SimHost::StateHash& h) {
			for (const int32_t id : ids) {
				const Unit& u = units[id];
				h.Add(id);
				h.Add(static_cast<int32_t>(u.s.turning) | (static_cast<int32_t>(u.s.free) << 1));
			}
			h.Add(static_cast<int32_t>(shared.switchOK));
		});
	}

	void Track(const SimContext& c) {
		c.events.ForEachRaised([this](const Event& e) {
			if (e.id < 0 || e.id >= static_cast<int32_t>(units.size())) return;
			if (e.type == EventType::UnitFinished) Add(e.id, e.def);
			else Drop(e.id);
		});
	}

	void Add(int32_t id, int32_t def) {
		if (def < 0 || def >= static_cast<int32_t>(has.size()) || !has[def] || units[id].tracked) return;
		units[id] = Unit{true, def, {}};
		if (const CUnit* u = unitHandler.GetUnit(id)) {
			const AMoveType* own = u->UsingScriptMoveType() ? u->prevMoveType : u->moveType;   // the one MoveCtrl gives back
			units[id].groundMove = dynamic_cast<const CGroundMoveType*>(own) != nullptr;
			units[id].supComMove = dynamic_cast<const CSupComGroundMoveType*>(own) != nullptr;
		}
		ids.insert(std::lower_bound(ids.begin(), ids.end(), id), id);
	}

	void Drop(int32_t id) {
		if (!units[id].tracked) return;
		units[id] = Unit{};
		ids.erase(std::lower_bound(ids.begin(), ids.end(), id));
	}

	// KT1 hot
	void Visit(const SimContext& c) {
		for (const int32_t id : ids) {
			if (!c.ids.Contains(id)) continue;
			Unit& r = units[id];
			if (!HT::Due(r.s, c.frame, id, checkSteps)) continue;
			CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr || u->isDead) continue;
			if (u->IsStunned()) continue;   // recheck 03-112: a stunned unit keeps its hull where it is   // Lua UnitDestroyed: Drop(u) at once (a lower layer may kill it this step)
			const HT::DefSpec& s = specs[r.def];
			HT::View v;
			Read(u, s, v);
			const bool script = u->UsingScriptMoveType();   // Lua: dynamic_cast of the current move type
			v.groundMoveType = r.groundMove && !script;
			const HT::Out o = HT::Update(r.s, s, v, params, trig, shared);
			Apply(c, u, r.supComMove && !script, o);
			if (c.check) {
				if (o.face) Check::Native(NAME, "face", id, 0, 0, o.faceA);
				Check::Native(NAME, "turning", id, 0, 0, r.s.turning ? 1.0f : 0.0f);
			}
		}
	}

	// whether the order at the front leaves the unit standing now (HT::View::stands)
	void ReadStand(const CUnit* u, const Command& cmd, HT::View& v) const {
		const int id = cmd.GetID();
		if (id == config.attack_move_cmd) {
			const Core::AMove::State* moves = AMove::State();
			const int enemy = moves != nullptr ? moves->HeldOn(u->id, cmd.GetTag()) : Core::Orders::NO_UNIT;
			const CUnit* t = enemy != Core::Orders::NO_UNIT ? unitHandler.GetUnit(enemy) : nullptr;
			if (t == nullptr) return;
			v.stands = v.fights = true;
			v.fightX = t->pos.x; v.fightZ = t->pos.z;
		} else if (id == CMD_GUARD || id == Core::Orders::CUSTOM_GUARD_GROUND) {
			if (u->moveType->progressState == AMoveType::Active) return;
			const CUnit* charge = id == CMD_GUARD && v.nparams >= 1 ? unitHandler.GetUnit(static_cast<int>(v.p1)) : nullptr;
			v.stands = charge == nullptr || Core::Orders::StandsStill(charge->speed.x, charge->speed.z);   // it follows one under way
		}
	}

	// KT1 hot
	void Read(const CUnit* u, const HT::DefSpec& s, HT::View& v) const {
		const CCommandQueue& q = u->commandAI->commandQue;
		if (!q.empty()) {
			const Command& cmd = q.front();
			const int id = cmd.GetID();
			v.nparams = static_cast<int32_t>(cmd.GetNumParams());
			if (v.nparams >= 1) v.p1 = cmd.GetParam(0);
			if (v.nparams >= GROUND_PARAMS) v.p3 = cmd.GetParam(GROUND_PARAMS - 1);
			if (id == CMD_ATTACK) v.cmd = HT::Cmd::Attack;
			else if (id == CMD_MOVE || id == CMD_PATROL || id == CMD_FIGHT || id == config.attack_move_cmd) v.cmd = HT::Cmd::Moving;
			else v.cmd = HT::Cmd::Other;
			ReadStand(u, cmd, v);
			if (v.cmd == HT::Cmd::Attack && v.nparams >= 1 && v.nparams < GROUND_PARAMS) {
				const CUnit* t = unitHandler.GetUnit(static_cast<int>(v.p1));
				if (t != nullptr) { v.p1Unit = true; v.p1x = t->pos.x; v.p1z = t->pos.z; }
			}
		}
		v.fireState = u->fireState;
		v.vx = u->speed.x; v.vz = u->speed.z; v.speed = u->speed.w;
		v.ux = u->pos.x; v.uz = u->pos.z;
		v.dx = u->frontdir.x; v.dz = u->frontdir.z;
		v.weapons = static_cast<int32_t>(std::min<size_t>(u->weapons.size(), HT::MAX_WEAPONS));
		for (int32_t n = 0; n < v.weapons; ++n) {
			v.range[n] = u->weapons[n]->range;
			v.off[n] = u->weapons[n]->kt1Off;
		}
		for (int32_t n = 0; n < s.weapons && n < v.weapons && v.wkind == 0; ++n) {
			if (v.off[n]) continue;
			const SWeaponTarget& t = u->weapons[n]->GetCurrentTarget();
			if (t.type == Target_Unit && t.unit != nullptr) { v.wkind = 1; v.wx = t.unit->pos.x; v.wz = t.unit->pos.z; }
			else if (t.type == Target_Pos) { v.wkind = KIND_POS; v.wx = t.groundPos.x; v.wz = t.groundPos.z; }
		}
		for (int32_t n = 0; n < s.weapons && n < v.weapons && v.sw < 0; ++n) {
			if (!s.w[n].slaved || v.off[n]) continue;
			const SWeaponTarget& t = u->weapons[n]->GetCurrentTarget();
			if (t.type == Target_Unit && t.unit != nullptr) { v.sw = n; v.swx = t.unit->pos.x; v.swz = t.unit->pos.z; }
			else if (t.type == Target_Pos) { v.sw = n; v.swx = t.groundPos.x; v.swz = t.groundPos.z; }
		}
	}

	void Apply(const SimContext& c, CUnit* u, bool supCom, const HT::Out& o) const {
		for (int32_t i = 0; supCom && i < o.freeWrites; ++i) {
			const bool on = o.free[i];
			c.Write([u, on]() {
				static_cast<CSupComGroundMoveType*>(u->moveType)->SetHeadingFree(on);   // supCom: read when tracked
			});
		}
		if (o.face) {
			const float3 dir = float3(o.fx, 0, o.fz).SafeNormalize();
			c.Write([u, dir]() { u->ForcedSpin(dir); });
		}
	}

	static HullTurn* Self(lua_State* L) {
		HullTurn* r = static_cast<HullTurn*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static const Unit* Tracked(lua_State* L) {
		const HullTurn* r = Self(L);
		const int id = luaL_checkint(L, 1);
		if (r == nullptr || id < 0 || id >= static_cast<int>(r->units.size()) || !r->units[id].tracked) return nullptr;
		return &r->units[id];
	}
	static int LTurning(lua_State* L) {
		const Unit* u = Tracked(L);
		lua_pushboolean(L, u != nullptr && u->s.turning);
		return 1;
	}
	static int LTracked(lua_State* L) {
		lua_pushboolean(L, Tracked(L) != nullptr);
		return 1;
	}
	// cmb_hullturn's Initialize: it calls Step from its GameFrame from now on
	static int LCallsStep(lua_State* L) {
		HullTurn* r = Self(L);
		if (r != nullptr) r->luaSteps = luaL_optboolean(L, 1, true);   // false: the gadget's Shutdown
		lua_pushboolean(L, r != nullptr);
		return 1;
	}
	// cmb_hullturn's GameFrame: this step's visit, at the Lua's layer
	static int LStep(lua_State* L) {
		HullTurn* r = Self(L);
		if (r != nullptr) r->RunPass({}, gs->frameNum);
		return 0;
	}

	HullTurnConfig config;
	int32_t checkSteps = 1;
	HT::Params params;
	HT::Trig trig{};
	HT::Shared shared;
	std::vector<HT::DefSpec> specs;
	std::vector<uint8_t> has;
	std::vector<Unit> units;      // by unit id
	std::vector<int32_t> ids;     // tracked ids, ascending
};

} // namespace

// ORDER: 2100, phase "before move", after Targeting (2000)
KT1_REGISTER_SYSTEM(HullTurn, 2100, HullTurn)

} // namespace KT1
