/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Exp (version 1; LUA-FREE S15). Experimentals that build, carry and unfold (REQ SPC-015).
//
// Replaces:   LuaRules/Gadgets/spc_exp.lua. Its pass (ExpDefs.cpp) stands in that gadget's place.
// Switch:     mod option kt1_exp (default off); needs kt1_carry on
// Config:     gamedata/kt1/exp.lua: elmos_per_mu (8, the gadget's). Per-def data from the unit defs (ExpDefs.cpp), saved.
// Timer:      KT1::Exp
// Lua:        Spring.KT1.Exp (ExpLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: a remnant whose life ends is removed right after the pass, not inside it (no other remnant hits it meanwhile).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Exp/ExpApi.h"
#include "Game/KT1/Rules/Builders/BuildersApi.h"
#include "Game/KT1/Core/Builders/UnderwaterLock.h"
#include "Game/KT1/Rules/Exp/ExpRule.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Rally/RallyApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/TraceRay.h"
#include "Lua/LuaParser.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"   // KT1 lint: allow sim-draw-include the egg pieces are sim geometry
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace EX = Core::Exp;

namespace {
constexpr const char* NAME = "Exp";
constexpr size_t LOOK = 32;              // DESIGN (spc_exp.lua Busy): orders looked at for a queued build
constexpr float ROAM_S = 2;              // DESIGN (2026-11-21, spc_exp.lua): a new point every 2 s
constexpr float ROLL_OFF_MARGIN = 2;     // DESIGN: map units of clearance between a carrier and its rolled-off build

// a remnant's look (the game's gamedata/fx_eight.lua). Asked for as a hit: the budget drops no hit, and it has no other body
void Show(const char* effect, const float3& pos, const float3& dir) { Fx::Spawn(effect, pos, dir, Core::Fx::Priority::Hit); }
// over the ground or the water, not over the unit: it hovers at about that height itself
float3 GlowAt(const CUnit& u) {
	return {u.pos.x, std::max(u.pos.y, CGround::GetHeightAboveWater(u.pos.x, u.pos.z) + EX::GLOW_HEIGHT), u.pos.z};
}

bool Busy(const CUnit& u) {
	if (Doors::Building(u) != Doors::NO_UNIT) return true;
	size_t n = 0;
	for (const Command& c : Doors::Queue(u)) {
		if (n++ >= LOOK) break;
		if (c.GetID() < 0) return true;
	}
	return false;
}
bool IsCarrier(int32_t u) { const Carry* c = Carry::Find(); return c != nullptr && c->IsCarrier(u); }

// The hatched egg's look: petal1..petalN swung out about their own hinges by `open` (radians), the whole model
// lowered by `sink` elmos. A petal's hinge axis is up x its direction from the middle, as the radar's petals; the
// Euler angles are the engine's (R = Rz Rx Ry), turned as KT1::Core::UnitAnim::Set turns them.
void PoseEgg(CUnit& egg, float open, float sink) {
	for (LocalModelPiece& p : egg.localModel.pieces) {
		if (p.original == nullptr) continue;
		if (p.original->name.rfind("petal", 0) == 0) {
			const float3 d = float3(p.original->offset.x, 0.0f, p.original->offset.z).SafeNormalize();
			const float ax = d.z, ay = 0.0f, az = -d.x;
			const float co = math::cos(open), si = math::sin(open), C = 1.0f - co;
			const float m12 = ax * ay * C - az * si, m22 = co + ay * ay * C, m31 = ax * az * C - ay * si,
			            m32 = ay * az * C + ax * si, m33 = co + az * az * C;
			p.SetRotation(float3(-math::asin(m32), -math::atan2(-m31, m33), -math::atan2(-m12, m22)));
		} else if (p.original->name == "base") {
			float3 pos = p.original->offset;
			pos.y -= sink;
			p.SetPosition(pos);
		}
	}
}
} // namespace

Exp::Exp() : Rule({NAME, 1, true, "LuaRules/Gadgets/spc_exp.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Exp* Exp::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Exp*>(r) : nullptr;
}

bool ExpApi::QueueProduct(int builderDef, const Command& command) {
	const Exp* exp = Exp::Find();
	if (exp == nullptr || command.GetID() >= 0) return false;
	const UnitDef* product = unitDefHandler->GetUnitDefByID(-command.GetID());
	return exp->state.QueueProduct(builderDef, (command.GetOpts() & SHIFT_KEY) != 0, product != nullptr && !product->IsImmobileUnit());
}

bool ExpApi::MakesInside(int product, int maker) {
	const Exp* exp = Exp::Find();
	return exp != nullptr && exp->state.MakesInside(product, maker);
}
bool ExpApi::LostWithJob(int product, int maker, bool unfinished) {
	const Exp* exp = Exp::Find();
	return exp != nullptr && exp->state.LostWithJob(product, maker, unfinished);
}
void ExpApi::Kept(int product, int maker) {
	Exp* exp = Exp::Find();
	const CUnit* u = Doors::Unit(product);
	if (exp != nullptr && u != nullptr) exp->Created(product, u->unitDef->id, maker);
}
bool ExpApi::LettingOut(int maker) {
	const Exp* exp = Exp::Find();
	return exp != nullptr && exp->state.LettingOut(maker, gs->frameNum);
}
bool ExpApi::MobileFactory(int def) {
	const Exp* exp = Exp::Find();
	return exp != nullptr && exp->state.Of(def).builder;
}
void ExpApi::RallyEmptied(int maker) {
	if (Exp* exp = Exp::Find(); exp != nullptr) exp->RallyEmptied(maker);
}
bool ExpApi::Product(int builderDef, int command) {
	if (command >= 0 || !MobileFactory(builderDef)) return false;
	const UnitDef* product = unitDefHandler->GetUnitDefByID(-command);
	return product != nullptr && !product->IsImmobileUnit();
}

void Exp::Start() {
	CTimeProfiler::RegisterTimer("KT1::Exp");
	const Rule* carry = Registry::Get().Find("Carry");
	if (carry == nullptr || carry->SwitchMode() != Mode::On) {
		LOG_L(L_FATAL, "[KT1] kt1_exp needs kt1_carry on");
		std::abort();
	}
	BuildDefs();
	for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec()) {   // port 13-026: unit customParam spc_sink_rate
		const auto it = ud.customParams.find("spc_sink_rate");
		if (it != ud.customParams.end()) sinkers.emplace_back(ud.id, std::strtof(it->second.c_str(), nullptr));
		const auto os = ud.customParams.find("spc_one_shot");
		if (os != ud.customParams.end() && (os->second == "1" || os->second == "true")) oneShots.push_back(ud.id);
	}
}

void Exp::Save(Core::Registry::Writer& w) const {
	EX::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Exp::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version < EX::MIN_SAVE_VERSION || version > EX::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r, version);
	a(state);
	if (!a.Ok()) return false;
	state.LoadedFrom(version);
	// DS-000145: the engine does not save this flag; the units are already loaded here (CregLoadSaveHandler LoadGame)
	for (const int32_t id : state.RemnantUnits()) {
		CUnit* u = Doors::Unit(id);
		if (u != nullptr) u->noSelect = true;
	}
	return true;
}

static bool NoSlot(int32_t carrier) {
	const Carry* c = Carry::Find();
	return c == nullptr || c->LandingRoom(carrier, true) <= 0;
}

// port 13-093: a carrier flagged spc_auto_deploy acts as the original's: with its switch on (the unit active), or with no
// place left, an aircraft it finishes leaves at once instead of being stored
static bool AutoDeploys(const UnitDef& d) {
	const auto it = d.customParams.find("spc_auto_deploy");
	return it != d.customParams.end() && (it->second == "1" || it->second == "true");
}
static bool AutoDeploys(const CUnit& c) { return AutoDeploys(*c.unitDef); }

// test only (mod option kt1_portleavestest): the defs flagged spc_auto_deploy read as auto-deploying builders, at least one
// of which builds an aircraft, and no unflagged def does (13-093)
void Exp::GameFrame(int frame) {
	if (portLeavesDone || frame <= 0 || gs->frameNum <= 0) return;
	portLeavesDone = true;
	if (!PortLeaves::Wanted("13-093")) return;
	int flagged = 0, flierBuilders = 0;
	bool ok = true;
	for (const UnitDef& d : unitDefHandler->GetUnitDefsVec()) {
		if (d.id <= 0) continue;
		const auto it = d.customParams.find("spc_auto_deploy");
		const bool flag = it != d.customParams.end() && (it->second == "1" || it->second == "true");
		ok = ok && AutoDeploys(d) == flag;
		if (!flag) continue;
		flagged += 1;
		ok = ok && state.Of(d.id).builder;
		bool flier = false;
		for (const auto& [slot, name] : d.buildOptions) {
			const UnitDef* b = unitDefHandler->GetUnitDefByName(name);
			flier = flier || (b != nullptr && state.Of(b->id).flies);
		}
		flierBuilders += flier ? 1 : 0;
	}
	ok = ok && flagged > 0 && flierBuilders > 0;
	LOG("[PL13] 13-093 carrier auto-deploy %s (%d flagged, %d build aircraft)", ok ? "ok" : "FAIL", flagged, flierBuilders);
}

bool Exp::Allow(int32_t id, int32_t def, int32_t cmd, const std::vector<float>& params, bool shift) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr || !state.Of(def).builder) return true;
	if (Core::Builders::ProductionOrder(cmd, cmd == CMD_INSERT, params.size() > 1 ? params[1] : 0.0f)
		&& BuildersApi::ProductionLocked(id)) return false;
	// The builder owns every build, even with a full deck. PARITY: lua/defaultcomponents.lua:858-908 (R1): the original's
	// factory is a unit of its own on the vehicle, so an order to drive never waits for a build (CBuilderCAI::KT1BuildBeside)
	if (cmd == CMD_WAIT || cmd == CMD_INSERT || cmd == CMD_REMOVE || (cmd != CMD_STOP && u->commandAI->nonQueingCommands.count(cmd))) return true;
	if ((cmd == CMD_LOAD_UNITS || cmd == CMD_UNLOAD_UNITS || cmd == CMD_UNLOAD_UNIT) && IsCarrier(id)) return true;
	if (!shift && !ExpApi::Product(def, cmd)) state.CancelOrders(id);
	return true;
}

void Exp::Created(int32_t id, int32_t def, int32_t builder) {
	const CUnit* b = Doors::Unit(builder);
	if (b == nullptr || !state.Of(b->unitDef->id).builder) return;
	if (state.Of(def).flies && !IsCarrier(builder)) return;   // an aircraft rides only a carrier with places
	state.BuildStarted(id, builder, state.Of(def).flies);     // an aircraft takes a slot from the build's first frame
}

// PARITY: UEL0401_script.lua: a mobile factory with a bay makes its unit on the bay's build point, out of sight until the bay is open.
// noDraw is not saved: it is set again every step. Without a bay the unit rides at the middle of its maker, which drives while it builds.
void Exp::InBays() {
	for (const auto& [id, carrier] : state.underBy) Inside(id);
	for (const auto& [id, carrier] : state.external) {
		CUnit* u = Doors::Unit(id);
		const CUnit* c = Doors::Unit(carrier);
		float3 at;
		bool open = false;
		if (u == nullptr || c == nullptr) continue;
		if (!UnitScripts::ProductBay(*c, at, open)) { at = c->pos; open = true; }
		else if (u->moveDef != nullptr) u->EnableScriptMoveType();   // its own ground movement would set it down through the bay's floor
		Inside(id);
		Doors::PlaceAt(*u, at.x, at.y, at.z);
		u->SetHeading(c->heading, false, false, 0.0f);
		u->noDraw = !open;
	}
}
// a unit in the making stands inside its maker's hull: it stops nobody, the maker least; the bit is saved
void Exp::Inside(int32_t id) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	u->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	u->UnBlock();
}
void Exp::LeaveBays(int32_t id) {
	for (const auto* list : {&state.external, &state.underBy}) for (const auto& [product, carrier] : *list) {
		CUnit* u = (product == id || carrier == id) ? Doors::Unit(product) : nullptr;
		if (u == nullptr) continue;
		u->noDraw = false;
		u->DisableScriptMoveType();
		u->SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		u->Block();
	}
}

EX::Spot Exp::FactoryAt(const CUnit& maker) const {
	return EX::FactorySpot(maker.pos.x, maker.pos.z, maker.frontdir.x, maker.frontdir.z, EX::FactoryAhead(DefParams::Text(*maker.unitDef, "eco_code")), MU);
}
void Exp::SetHome(int32_t id, int32_t def) {
	if (const CUnit* maker = Doors::Unit(id); maker != nullptr) state.SetHome(id, def, FactoryAt(*maker), MU);
}
void Exp::RallyEmptied(int32_t id) {
	if (const CUnit* maker = Doors::Unit(id); maker != nullptr && !maker->beingBuilt)
		state.RallyEmptied(id, maker->unitDef->id, FactoryAt(*maker), maker->frontdir.x, maker->frontdir.z, MU);
}

// PARITY:faf-re CFactoryBuildTask.cpp:498-500: the factory's rally orders, the player's or the move to its own point.
// No transport ferries for it by a guard: a click lands on the vehicle, which is no factory (lua/defaultcomponents.lua:891-902: the attached
// one hangs on a CARRIER, which the cursor passes over). A rally on a ferry beacon does send its units to that ferry, as any factory's
void Exp::ToRally(CUnit& u, int32_t carrier, bool queued) {
	if (RallyApi::Give(u.id, carrier, queued)) return;
	if (const std::optional<EX::Spot> home = state.Home(carrier))
		Doors::Order(u, CMD_MOVE, {home->x, CGround::GetHeightReal(home->x, home->z), home->z}, queued ? SHIFT_KEY : 0);
}

// SPC-015 v11: a non-flying build is never stored or ridden; it leaves beside its carrier at once, as FactoryUnit.lua's roll-off
void Exp::RollOff(int32_t id, int32_t carrier) {
	CUnit* u = Doors::Unit(id);
	const CUnit* c = Doors::Unit(carrier);
	if (u == nullptr || c == nullptr) return;
	const float reach = c->unitDef->GetModelRadius() + u->unitDef->GetModelRadius() + ROLL_OFF_MARGIN * MU;
	const bool astern = DefParams::Is(*c->unitDef, "spc_roll_astern", "1") || DefParams::Is(*c->unitDef, "spc_roll_astern", "true");
	const float along = EX::RollOffAlong(reach, astern);
	const float x = c->pos.x + c->frontdir.x * along;
	const float z = c->pos.z + c->frontdir.z * along;
	Doors::PlaceAt(*u, x, c->pos.y, z);
	// PARITY:UAS0401_script.lua:193-196: a ship first moves off astern; UEL0401's tank has no such order
	const float off = astern ? -std::max(reach, EX::MOVE_OFF_ASTERN * MU) : along;
	Doors::Order(*u, CMD_MOVE, {c->pos.x + c->frontdir.x * off, c->pos.y, c->pos.z + c->frontdir.z * off});
	ToRally(*u, carrier, astern);
}

void Exp::Finished(int32_t id, int32_t def, int32_t team) {
	SetHome(id, def);
	LeaveBays(id);
	if (const std::optional<EX::Finish> done = state.BuildFinished(id); done) {
		const int32_t c = done->carrier;
		if (done->external) {
			const CUnit* maker = Doors::Unit(c);
			float3 at;
			bool open = false;
			const bool bay = maker != nullptr && UnitScripts::ProductBay(*maker, at, open);
			state.LetsOut(c, gs->frameNum, bay ? EX::LET_OUT_BAY : EX::LET_OUT_DECK, FPS);
			RollOff(id, c);
		} else {
			Carry* carry = Carry::Find();
			const CUnit* cu = Doors::Unit(c);
			// PARITY:SPC-015-C a full hold holds no build back: the aircraft it finishes stays outside
			const bool leaves = cu != nullptr && (NoSlot(c) || (AutoDeploys(*cu) && cu->activated));
			const bool stored = carry != nullptr && cu != nullptr && !leaves;
			if (stored) carry->Store(c, id);
			if (CUnit* made = Doors::Unit(id); made != nullptr && EX::SentToRally(false, stored)) ToRally(*made, c, false);
		}
	}
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	const int32_t hatched = state.Of(def).egg;
	if (hatched != 0) {                                      // the egg hatches its unit where it stands, then sinks away
		// Reserve before Create: callbacks may finish or destroy the parent again.
		if (hatched == def || !state.BeginHatch(id, 0, def, team)) return;
		const float3 p = u->pos;
		Doors::Param(*u, "spc_hatching", 1);
		Doors::Param(*u, "eco_reclaimable", 0);                // a hatched egg is not reclaimed
		if (CUnit* n = Doors::Create(unitDefHandler->GetUnitDefByID(hatched), p.x, p.y, p.z, u->buildFacing, team))
			state.HatchSpawned(id, n->id);   // no hatched unit: the egg still sinks
		return;
	}
	const int32_t into = state.Of(def).pod;
	if (into == 0) return;                                   // R6: the pod becomes its unit where it stands
	const float3 p = u->pos;
	const int32_t facing = u->buildFacing;
	Doors::Kill(*u, false, true);
	Doors::Create(unitDefHandler->GetUnitDefByID(into), p.x, p.y, p.z, facing, team);
}

void Exp::Make(const EX::Due& d) {
	const EX::Def& def = state.Of(d.def);
	CUnit* n = Doors::Create(unitDefHandler->GetUnitDefByID(def.spawn), d.x, d.y, d.z, 0, d.team);
	if (n == nullptr) return;
	Doors::Param(*n, "spc_remnant", 1);
	const int32_t f = gs->GetLuaSimFrame();
	EX::Live r;
	r.unit = n->id;
	r.def = d.def;
	r.x = d.x; r.z = d.z;
	r.nextBeam = r.nextMove = f;
	if (def.remnant.lifetime) r.until = f + EX::Steps(*def.remnant.lifetime, FPS);
	state.live.push_back(r);
	notes.push_back({"remnant", {static_cast<float>(n->id), d.x, d.y, d.z}, ""});   // not selectable (R7); its arrival shows
}

void Exp::Destroyed(int32_t id, int32_t def, int32_t team, bool removed, bool reclaimed) {
	const CUnit* u = Doors::Unit(id);
	if (u != nullptr && state.Leaves(def, removed, reclaimed, u->buildProgress) && u->GetTransporter() == nullptr) {
		EX::Due d;
		const float delay = state.RemnantDelay(def, reclaimed);
		d.def = def;
		d.team = team;
		d.x = u->pos.x; d.y = u->pos.y; d.z = u->pos.z;
		d.at = gs->GetLuaSimFrame() + EX::Steps(delay, FPS);
		if (delay > 0 || reclaimed) state.due.push_back(d);   // reclaimed: the next step, not inside the destroy
		else Make(d);
	}
	for (size_t i = 0; i < state.live.size(); ++i)
		if (state.live[i].unit == id) { state.Drop(i); break; }
	state.EndHatch(id);                                      // a hatching egg gone early: nothing left to sink
	LeaveBays(id);
	state.UnitGone(id);
}

void Exp::Orders() {
	std::vector<int32_t> keys;
	for (const auto& [c, o] : state.retry) keys.push_back(c);
	for (const int32_t c : keys) {
		const auto it = state.retry.find(c);
		if (it == state.retry.end()) continue;
		CUnit* u = Doors::Unit(c);
		if (u != nullptr && (NoSlot(c) || Busy(*u))) continue;
		const EX::Order o = it->second;
		state.retry.erase(it);
		if (u != nullptr) Doors::Order(*u, o.cmd, o.params, SHIFT_KEY);
	}
	keys.clear();
	for (const auto& [c, o] : state.held) keys.push_back(c);
	for (const int32_t c : keys) {
		const auto it = state.held.find(c);
		if (it == state.held.end()) continue;
		CUnit* u = Doors::Unit(c);
		const EX::Order o = it->second;                       // of a save made while a move still waited for the build
		state.held.erase(it);
		if (u != nullptr) Doors::Order(*u, o.cmd, o.params, o.options);
	}
}

// PARITY:SEnergyBallUnit.lua GetUnitsAroundPoint(categories.LAND ...): ground and hover units, and of the buildings only the
// land factories and the eggs carry LAND; ships, submarines, aircraft and other buildings do not
bool Exp::IsLand(const UnitDef& ud) const {
	if (ud.canfly) return false;
	const MoveDef* move = ud.pathType == -1U ? nullptr : moveDefHandler.GetMoveDefByPathType(ud.pathType);
	if (move != nullptr)   // a ship that walks ashore has a hover path and stays NAVAL (URS0201_unit.bp:37)
		return move->speedModClass != MoveDef::Ship && DefParams::Text(ud, "eco_code").find("-NAV-") == std::string::npos;
	return state.Of(ud.id).egg != 0 || DefParams::Text(ud, "eco_code").find("FAC-LAND") != std::string::npos;
}

// PARITY:SEnergyBallUnit.lua:71-76: nothing to shoot at: a random spot around it, at its own height. The beam hits the first thing on its way,
// of any army and any kind (XSL0402_unit.bp:153-157 CollideFriendly, DamageFriendly): a building or a ship too
void Exp::GroundBeam(EX::Live& r, const CUnit& u) {
	constexpr uint32_t DRAWS = 2 * EX::BEAM_GROUND_SPREAD + 1;
	const float dx = EX::GroundSpot(gsRNG.NextInt(DRAWS));   // two statements: the order of the draws is part of the sim
	const float dz = EX::GroundSpot(gsRNG.NextInt(DRAWS));
	const float3 from = GlowAt(u), spot = {u.pos.x + dx * MU, u.pos.y, u.pos.z + dz * MU};
	const float away = from.distance(spot);
	if (away < 1.0f) return;
	const float3 dir = (spot - from) / away;
	CUnit* struck = nullptr;
	CFeature* feature = nullptr;
	const float reach = TraceRay::TraceRay(from, dir, away, Collision::NOFEATURES, &u, struck, feature);
	const float3 to = from + dir * std::clamp(reach, 0.0f, away);
	Show("fx8_remnant_blue_strike", from, dir);
	Show("fx8_remnant_blue_hit", to, UpVector);
	Fx::RemnantBeam(r.unit, from, to);
	if (struck == nullptr || state.IsRemnant(struck->id)) return;   // PARITY: a being takes no damage (SEnergyBallUnit.lua:39)
	r.hits++;
	r.last = struck->id;
	Doors::Damage(*struck, state.Of(r.def).remnant.damage, Doors::Unit(r.unit));
}

void Exp::Beam(int32_t f, EX::Live& r, const CUnit& u) {
	const EX::Remnant& v = state.Of(r.def).remnant;
	r.nextBeam = f + std::max(1, static_cast<int32_t>(std::floor(static_cast<float>(FPS) / v.rate + 0.5f)));   // DESIGN: rounds as the Lua
	std::vector<int32_t> cand;
	for (const int32_t t : Doors::InCylinder(u.pos.x, u.pos.z, v.range * MU)) {
		const CUnit* x = Doors::Living(t);
		if (x == nullptr || t == r.unit || state.IsRemnant(t) || !IsLand(*x->unitDef)) continue;   // any army
		if (x->pos.distance(u.pos) >= EX::BEAM_MIN_RANGE * MU) cand.push_back(t);
	}
	if (cand.empty()) return GroundBeam(r, u);
	std::sort(cand.begin(), cand.end());
	const int32_t t = cand[static_cast<size_t>(gsRNG.NextInt(static_cast<uint32_t>(cand.size())))];
	r.hits++;
	r.last = t;
	const float3 from = GlowAt(u), to = Doors::Unit(t)->aimPos;   // before the damage, which may end it
	Show("fx8_remnant_blue_strike", from, (to - from).SafeNormalize());
	Show("fx8_remnant_blue_hit", to, UpVector);
	Fx::RemnantBeam(r.unit, from, to);
	Doors::Damage(*Doors::Unit(t), v.damage, Doors::Unit(r.unit));
}

void Exp::Glow(int32_t f) const {
	for (const EX::Live& r : state.live) {
		const CUnit* u = Doors::Unit(r.unit);
		if (u == nullptr) continue;
		if (EX::GlowDue(f, u->id, Core::Rate::Every(EX::GLOW_BODY_S))) Show("fx8_remnant_blue_body", GlowAt(*u), UpVector);
		if (EX::GlowDue(f, u->id, Core::Rate::Every(EX::GLOW_BEAT_S))) Show("fx8_remnant_blue_beat", GlowAt(*u), UpVector);
	}
}

void Exp::Frame(int32_t f) {
	for (size_t i = state.due.size(); i-- > 0;) {            // R7 v10: appear_delay after the death
		if (i >= state.due.size() || f < state.due[i].at) continue;
		const EX::Due d = state.due[i];
		state.due.erase(state.due.begin() + static_cast<std::ptrdiff_t>(i));
		Make(d);
	}
	for (const auto& [a, c] : state.underBy) {               // R2: an aircraft under construction rides with its carrier
		CUnit* u = Doors::Unit(a);
		const CUnit* carrier = Doors::Unit(c);
		if (u != nullptr && carrier != nullptr) Doors::PlaceAt(*u, carrier->pos.x, carrier->pos.y, carrier->pos.z);
	}
	InBays();
	Orders();
	// a hatched egg opens, sinks EGG_SINK_DEPTH at EGG_SINK_RATE, then is removed without a trace; its hatched unit
	// stands where it was made and is left alone. The sink is counted in Core steps, not driven from pos.y:
	// a land building's Y is reset to the ground every update, so it can never report sink progress.
	for (size_t i = state.hatching.size(); i-- > 0;) {
		if (i >= state.hatching.size()) continue;
		const EX::Hatch h = state.hatching[i];
		CUnit* u = Doors::Unit(h.unit);
		if (u == nullptr) { state.EndHatch(h.unit); continue; }
		switch (state.NextEggCue(h.unit, FPS)) {
			case EX::EggCue::Open: Cues::Raise("egg_open", h.unit); break;
			case EX::EggCue::Sink: Cues::Raise("egg_sink", h.unit); break;
			case EX::EggCue::None: break;
		}
		if (const std::optional<float> open = state.OpenStep(h.unit, FPS); open) {
			PoseEgg(*u, EX::EggPetal(*open), 0.0f);
			continue;
		}
		if (state.SinkStep(h.unit, FPS)) Doors::Kill(*u, false, true);   // SinkStep has cleared the record
		else PoseEgg(*u, EX::EggPetal(1.0f), state.SunkShare(h.unit, FPS) * EX::EGG_SINK_DEPTH * MU);
	}
	// port 13-026: a finished unit with spc_sink_rate goes down to the sea floor and stays there, as the original's sinking
	// torpedo defence; stateless (its height says where it is), so nothing is saved
	for (const auto& [def, rate] : sinkers) {
		for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
			for (CUnit* u : unitHandler.GetUnitsByTeamAndDef(team, def)) {
				if (u == nullptr || u->beingBuilt || u->isDead) continue;
				const float floor = CGround::GetHeightReal(u->pos.x, u->pos.z);
				if (u->pos.y <= floor) continue;
				float3 p = u->pos;
				p.y = std::max(floor, p.y - rate / static_cast<float>(FPS));
				u->Move(p, false);
			}
		}
	}
	// port 13-099: a one-shot unit goes the step after its weapon fires (no wreck, no blast), and is killed when its fuel
	// runs out. A queued command, transfer or freeze can set a reload timer
	// without an action. The saved lastFireWeapon timestamp records an actual use.
	for (const int32_t def : oneShots) {
		for (int team = 0; team < teamHandler.ActiveTeams(); ++team) {
			const std::vector<CUnit*> list = unitHandler.GetUnitsByTeamAndDef(team, def);   // a copy: kills change it
			for (CUnit* u : list) {
				if (u == nullptr || u->beingBuilt || u->isDead) continue;
				const bool fired = u->lastFireWeapon > 0;
				float fuel = 1;
				const bool empty = FuelApi::Active() && FuelApi::Get(u->id, fuel) && fuel <= 0;
				if (fired) u->KillUnit(nullptr, false, true, -CSolidObject::DAMAGE_KILLED_CHEAT);
				else if (empty) u->KillUnit(nullptr, false, false, -CSolidObject::DAMAGE_KILLED_CHEAT);
			}
		}
	}
	for (size_t i = 0; i < state.live.size();) {             // R7: the live remnants
		EX::Live r = state.live[i];
		CUnit* u = Doors::Unit(r.unit);
		if (r.until && f >= *r.until) {
			state.Drop(i);
			notes.push_back({"remove", {static_cast<float>(r.unit)}, ""});
			continue;
		}
		const EX::Remnant& v = state.Of(r.def).remnant;
		if (u != nullptr && f >= r.nextMove && v.wander > 0) {   // wanders by random moves near home
			const float w = v.wander * MU;
			const float tx = r.x + (gsRNG.NextFloat() * 2 - 1) * w;   // DESIGN: -1 to 1
			const float tz = r.z + (gsRNG.NextFloat() * 2 - 1) * w;   // DESIGN: -1 to 1
			Doors::Order(*u, CMD_MOVE, {tx, CGround::GetHeightReal(tx, tz), tz});
			r.nextMove = f + EX::Steps(ROAM_S, FPS);
		}
		if (u != nullptr && v.rate > 0 && f >= r.nextBeam) Beam(f, r, *u);
		if (i < state.live.size() && state.live[i].unit == r.unit) state.live[i] = r;
		++i;
	}
}

// ORDER: 4780, after Carry (4760), whose slots it fills
KT1_REGISTER_SYSTEM(Exp, 4780, Exp)

} // namespace KT1
