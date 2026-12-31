/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: the system around the Core parts, a factory's exit leg, the adjacency factors' hand-over to the
// economy, and where the reported values go. See EconomyRulesSystem.h and KT1EconomyRules.cpp.

#include "EconomyRulesSystem.h"

#include <algorithm>
#include <utility>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesSave.h"
#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Placement/Berth.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Host/RulesLightCheck.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/UnitScript/ChargedWeapon.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

namespace KT1::EconomyRules {

namespace {

constexpr size_t MOVES_READ = 16;     // DESIGN (unit_t36_rules.lua): the orders looked through for the ship's moves

constexpr unsigned int PLACE = 3;    // DESIGN (engine fact): a move order's x, y and z

// CMB-001: the engine divides the whole reload by the unit's speed, so a charged weapon's reload is set to what gives the right frames
void ChargedReloads(CUnit& u, float share) {
	if (share > 1) return;
	for (CWeapon* w : u.weapons)
		if (const int frames = Rules::UnitScript::ChargedReloadOf(*w->weaponDef, share); frames > 0)
			w->reloadTime = Core::UnitScript::ReloadBase(frames, u.reloadSpeed, GAME_SPEED);   // KT1 lint: allow direct-write the adjacency reload bonus
}

// the queued moves' targets among the unit's first orders, as Spring.GetUnitCommands gives them (a factory: the orders
// its new units get)
std::vector<CR::Point> QueuedMoves(const CUnit& u) {
	const CFactoryCAI* factory = dynamic_cast<const CFactoryCAI*>(u.commandAI);
	const CCommandQueue& queue = factory != nullptr ? factory->newUnitCommands : u.commandAI->commandQue;
	std::vector<CR::Point> moves;
	size_t read = 0;
	for (const ::Command& c : queue) {
		if (read++ >= MOVES_READ) break;
		// DS-000047: a rally of any point kind is the target (the original's GetRallyPoint), not only a Move
		const int id = c.GetID();
		if ((id == CMD_MOVE || id == CMD_PATROL || id == CMD_FIGHT) && c.GetNumParams() >= PLACE) moves.push_back({c.GetParam(0), c.GetParam(2)});   // DESIGN: x, z
	}
	return moves;
}

// the facts of Core's Leaver; false: a unit or factory that is not there
bool ReadLeaver(int unit, int def, int factory, int factoryDef, CR::T36::Leaver& out) {
	const UnitDef* built = unitDefHandler->GetUnitDefByID(def);
	const UnitDef* kind = unitDefHandler->GetUnitDefByID(factoryDef);
	if (kind == nullptr) return false;
	out.factory = CR::T36::KindOf(kind->name);
	if (out.factory != CR::T36::Kind::AirFactory && out.factory != CR::T36::Kind::Dock) return false;
	const CUnit* f = unitHandler.GetUnit(factory);
	if (built == nullptr || f == nullptr || unitHandler.GetUnit(unit) == nullptr) return false;
	out.flies = built->canfly;
	out.land = !built->canfly && built->minWaterDepth <= 0;   // as Rally::FromFactory, which gives it the ground exit
	out.unitX = built->xsize;
	out.unitZ = built->zsize;
	out.factoryX = f->unitDef->xsize;
	out.factoryZ = f->unitDef->zsize;
	out.at = {f->pos.x, f->pos.z};
	out.facing = f->buildFacing;
	return true;
}

// the Lua's fac_test lines (a test run only)
void LogLeg(const CR::T36::Leaver& l, const std::vector<CR::Point>& moves, const CR::T36::Leg& leg) {
	std::string targets;
	for (const CR::Point& m : moves) {
		char text[64];
		snprintf(text, sizeof(text), "%s%.0f,%.0f", targets.empty() ? "" : " ", m.x, m.z);
		targets += text;
	}
	LOG("[FAC] dock exit: ship moves %s", targets.c_str());
	char rally[64] = "none";
	if (leg.hasRally) snprintf(rally, sizeof(rally), "%.0f,%.0f", leg.rally.x, leg.rally.z);
	LOG("[FAC] dock exit: rally %s, facing %d, exit facing %d, float to %.0f,%.0f (dock %d x %d, ship %d x %d, "
		"min offset %.0f, dock at %.0f,%.0f)", rally, l.facing, leg.facing, leg.to.x, leg.to.z, l.factoryX, l.factoryZ,
		l.unitX, l.unitZ, leg.minOffset, l.at.x, l.at.z);
}

// as Spring.SetUnitDirection (the ship faces the back exit), then Spring.GiveOrderToUnit(u, CMD.INSERT,
// { 0, CMD.MOVE, 0, x, y, z }, CMD.OPT_ALT)
void Order(CUnit& u, const CR::T36::Leg& leg, float height) {
	if (!Check::MayWrite()) return;
	if (leg.turn) {
		const CR::Point d = CR::T36::FacingDir(leg.facing);
		u.ForcedSpin(float3(d.x, 0.0f, d.z).SafeNormalize());   // KT1 lint: allow direct-write MayWrite is asked above
	}
	::Command c(CMD_INSERT, ALT_KEY);
	c.PushParam(0);
	c.PushParam(CMD_MOVE);
	c.PushParam(0);
	c.PushParam(leg.to.x);
	c.PushParam(height);
	c.PushParam(leg.to.z);
	u.commandAI->GiveCommand(c, -1, true, true);   // KT1 lint: allow direct-write,number-label MayWrite is asked; no player
}

} // namespace

void Give(bool checking, const char* column, int id, int index, int count, float value) {
	if (checking) {
		Check::Native(NAME, column, id, index, count, value);
	} else if (Trace::On(NAME)) {
		// in check mode the recorder takes Lua's answers (Check::Lua) under the same keys instead
		Trace::Output(NAME, column, {id, index, count}, {&value, 1});
	}
}

bool System::Checking() const { return Check::InCheck(NAME); }

void System::ResetScouts(int period) {
	made.scouts = true;
	scouts.Reset(Core::Rate::StepsPerSecond(), period);
	scoutWorld.checking = Checking();
	luaMoves.clear();
}

void System::ResetTech() {
	made.tech = true;
	tech.Reset(ReadTechDefs());
}

void System::ResetAdjacency() {
	made.adjacency = true;
	adjacency.Reset(ReadAdjacencyDefs());
}

void System::ResetUpgrades(CR::Upgrade::Settings settings) {
	made.upgrades = true;
	settings.waitCommand = CMD_WAIT;
	settings.stopCommand = CMD_STOP;
	settings.guardCommand = CMD_GUARD;
	upgradeWorld.checking = Checking();
	upgradeWorld.stores.clear();
	const std::vector<CR::Upgrade::DefInput> inputs = ReadUpgradeDefs();
	upgrades.Reset(std::move(settings), inputs);
	const std::vector<int> only = upgrades.UpgradeOnlyDefs();   // the audit list: upgrade-only categories
	std::string names;
	for (const int def : only) {
		names += (names.empty() ? "" : ", ") + inputs[static_cast<size_t>(def)].name;
	}
	LOG_L(L_NOTICE, "[KT1] EconomyRules: upgrade-only defs (%u): %s", static_cast<unsigned>(only.size()),
		names.empty() ? "none" : names.c_str());
}

void System::ResetCancels(const CR::Cancel::Settings& settings) {
	made.cancels = true;
	cancelWorld.checking = Checking();
	cancels.Reset(settings, ReadCancelDefs(defsConfig != nullptr ? *defsConfig : KT1::Core::EconomyRules::EconomyRulesConfig{}));
}

void System::ResetReasons(CR::Reasons::Settings settings, bool debug) {
	made.reasons = true;
	reasons.Reset(std::move(settings));
	buttons.checking = Checking();
	buttons.debug = debug;
	buttons.tech = &tech;
	buttons.options = ReadBuildOptions();
	buttons.luaRead.clear();
}

void System::Save(Core::Registry::Writer& out) const {
	using Access = CR::SaveAccess;
	for (const bool m : {made.scouts, made.tech, made.adjacency, made.reasons, made.upgrades, made.cancels}) out.Bool(m);
	Access::Save(unitValues, out);
	out.Bool(factoryLog);
	out.Bool(buttons.debug);
	if (made.scouts) Access::Save(scouts, out);
	if (made.tech) Access::Save(tech, out);
	if (made.adjacency) Access::Save(adjacency, out);
	if (made.reasons) Access::Save(reasons, out);
	if (made.upgrades) Access::Save(upgrades, out);
	if (made.cancels) Access::Save(cancels, out);
}

// a loaded save runs no gadget code, so no Reset came: each part is made here, then given its state
bool System::Load(Core::Registry::Reader& in, uint32_t version) {
	using Access = CR::SaveAccess;
	Made m;
	for (bool* part : {&m.scouts, &m.tech, &m.adjacency, &m.reasons, &m.upgrades, &m.cancels}) *part = in.Bool();
	if (!Access::Load(unitValues, in)) return false;
	factoryLog = in.Bool();
	const bool debug = in.Bool();
	if (m.scouts) ResetScouts(0);
	if (m.tech) ResetTech();
	if (m.adjacency) ResetAdjacency();
	if (m.reasons) ResetReasons({}, debug);
	if (m.upgrades) ResetUpgrades({});
	if (m.cancels) ResetCancels({});
	return in.Ok() && (!m.scouts || Access::Load(scouts, in)) && (!m.tech || Access::Load(tech, in))
		&& (!m.adjacency || Access::Load(adjacency, in, version)) && (!m.reasons || Access::Load(reasons, in))
		&& (!m.upgrades || Access::Load(upgrades, in)) && (!m.cancels || Access::Load(cancels, in, version));
}

void System::FromFactory(int unit, int def, int factory, int factoryDef) {
	CR::T36::Leaver l;
	if (!ReadLeaver(unit, def, factory, factoryDef, l)) return;
	CUnit* u = unitHandler.GetUnit(unit);
	// in check mode Lua has already put its own order in the queue: its reading of the queue is the input
	const std::vector<CR::Point> moves = Checking() ? luaMoves[unit] : QueuedMoves(*u);
	luaMoves.erase(unit);
	const CR::T36::Leg leg = CR::T36::Leave(l, moves, unitValues);
	if (!leg.move) return;
	const float height = CGround::GetHeightReal(leg.to.x, leg.to.z, true);
	CR::ReportLeg(unit, leg, height, Reporter(Checking()));
	if (factoryLog && l.factory == CR::T36::Kind::Dock && !Checking()) LogLeg(l, moves, leg);
	if (!Checking()) Order(*u, leg, height);
}

// REQ ECO-014: the factors are the economy's (as GG.Eco.SetAdjacency with the engine economy on)
void System::Factors(int unit, const CR::Adjacency::Factors& f) {
	CR::ReportFactors(unit, f, Reporter(Checking()));
	if (Checking()) return;
	static const Core::SimHost::EventBatch NO_EVENTS;
	const SimContext context{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NO_EVENTS, false};
	Economy::SetAdjacency(context, unit, f.energy, f.mass, f.upkeep, f.buildEnergy, f.buildMass);
	CUnit* u = unitHandler.GetUnit(unit);
	if (u != nullptr) {   // leaf 18-181: the bonuses by name, for the unit detail panel
		std::string names;
		const auto add = [&names](bool on, const char* name) { if (on) names += (names.empty() ? "" : ", ") + std::string(name); };
		add(f.energy != 1.0f, "Energy output");
		add(f.mass != 1.0f, "Material output");
		add(f.upkeep != 1.0f, "Energy upkeep");
		add(f.buildEnergy != 1.0f, "Build Energy cost");
		add(f.buildMass != 1.0f, "Build Material cost");
		add(f.reload != 1.0f && !u->weapons.empty(), "Rate of fire");
		add(f.weaponEnergy != 1.0f && !u->weapons.empty(), "Weapon Energy cost");
		Doors::Param(*u, "kt1_adjacency", names);
		// Assist-to-upgrade reads only the relevant bonus, not the translated label.
		Doors::Param(*u, "kt1_adj_mass_gain", f.mass > 1.0f ? 1.0f : 0.0f, Doors::ALLIED);
		Doors::Param(*u, "kt1_adj_upkeep_saving", f.upkeep < 1.0f ? 1.0f : 0.0f, Doors::ALLIED);
	}
	if (u != nullptr && !u->weapons.empty() && u->unitDef->IsImmobileUnit() && f.reload > 0) {
		u->reloadSpeed = 1.0f / f.reload;   // KT1 lint: allow direct-write the adjacency reload bonus
		ChargedReloads(*u, f.reload);
	}
	if (u != nullptr && !u->weapons.empty() && u->unitDef->IsImmobileUnit())
		u->kt1WeaponEnergy = f.weaponEnergy;   // KT1 lint: allow direct-write the adjacency weapon energy bonus
}

void System::Add(int unit, int def, float gap) {
	const CUnit* u = unitHandler.GetUnit(unit);
	// UnitGiven also fires for incomplete sites. UnitFinished registers them later.
	if (u == nullptr || u->beingBuilt || !u->unitDef->IsImmobileUnit()) return;
	// kt1ruleslight 1: a sight mark gives nothing, makes nothing and has no gun, so its coming and going only wrote the factors
	// around it again as they were. Remove finds none to take away
	if (Core::Move::Lighter(Core::Move::RULES_MARKS) && (u->unitDef->name == Core::VisionPoints::MARKER || ((Core::Move::matchSpeed.rulesFault & 1) != 0 && u->unitDef->name == "t1_pgen_a")))   // PROOF ONLY: 1 a generator is taken for a mark {
		if (Core::Move::Lighter(Core::Move::RULES_CHECK)) CheckBeside(*u, gap);
		return;
	}
	const bool turned = (static_cast<int>(u->buildFacing) % 2) != 0;
	const auto shift = [u](const char* key) { return DefParams::Num(*u->unitDef, key).value_or(0.0f); };
	const auto to = Core::Placement::TurnBerth(shift("place_shift_x"), shift("place_shift_z"), u->buildFacing);   // sites touch, not docks
	adjacency.Add(unit, def, u->team, u->pos.x + to.x, u->pos.z + to.z, gap,
		[this](int id, const CR::Adjacency::Factors& f) { Factors(id, f); }, turned);
}

// kt1ruleslight 8: every structure beside the mark already has what the plain way would write
void System::CheckBeside(const CUnit& mark, float gap) const {
	auto& counts = RulesLightCheck::counts;
	++counts.marks;
	if (adjacency.Relevant(mark.unitDef->id)) ++counts.counted;
	if (adjacency.HasGives(mark.unitDef->id) && RulesLightCheck::Say()) LOG_L(L_ERROR, "[KT1Light] MISMATCH a sight mark gives a bonus");
	for (const auto& [id, f] : adjacency.Beside(mark.unitDef->id, mark.pos.x, mark.pos.z, gap)) {
		const CUnit* n = unitHandler.GetUnit(id);
		if (n == nullptr) continue;
		++counts.beside;
		float energy = 0, mass = 0, upkeep = 0, buildMass = 1, buildEnergy = 1;
		Economy::Adjacency(Doors::Now(), id, energy, mass, upkeep);
		Economy::DiscountBuild(id, buildMass, buildEnergy);
		const bool gun = !n->weapons.empty() && n->unitDef->IsImmobileUnit();
		bool same = energy == f.energy && mass == f.mass && upkeep == f.upkeep && buildEnergy == f.buildEnergy && buildMass == f.buildMass
			&& (!gun || (n->kt1WeaponEnergy == f.weaponEnergy && (f.reload <= 0 || n->reloadSpeed == 1.0f / f.reload)));
		if (gun && f.reload > 0 && f.reload <= 1)
			for (const CWeapon* w : n->weapons)
				if (const int frames = Rules::UnitScript::ChargedReloadOf(*w->weaponDef, f.reload); frames > 0)
					same = same && w->reloadTime == Core::UnitScript::ReloadBase(frames, n->reloadSpeed, GAME_SPEED);
		if (!same && RulesLightCheck::Say()) LOG_L(L_ERROR, "[KT1Light] MISMATCH mark %d beside %d", mark.id, id);
	}
}

void System::Remove(int unit, float gap) {
	adjacency.Remove(unit, gap, [this](int id, const CR::Adjacency::Factors& f) { Factors(id, f); });
}

// PARITY: a mass extractor or fabricator gives its bonus only while it consumes (MassCollectionUnit and MassFabricationUnit
// OnConsumptionInActive remove it). Here: CR::Adjacency::StillGives; a giver with no upkeep always gives. Before a settle.
void System::RefreshGiving(float gap) {
	if (!made.adjacency || !adjacency.Any()) return;
	const SimContext context = Doors::Now();
	changed.clear();
	for (const auto& [unit, s] : adjacency.All()) {
		if (!adjacency.HasGives(s.def)) continue;
		float energy = 0;
		const CUnit* u = unitHandler.GetUnit(unit);
		const auto* task = upgrades.Find(unit);
		const bool drawing = task != nullptr && task->progress < 1.0f;   // one held at full progress draws nothing
		const bool on = !Economy::UpkeepEnergy(context, unit, energy) || CR::Adjacency::StillGives(Economy::UpkeepOn(context, unit),
			u != nullptr && drawing, u != nullptr && Doors::Paused(*u));
		if (on != s.giving) changed.emplace_back(unit, on);
	}
	for (const auto& [unit, on] : changed)
		adjacency.SetGiving(unit, on, gap, [this](int id, const CR::Adjacency::Factors& f) { Factors(id, f); });
}

bool System::Frozen(int unit) const {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr && tech.Frozen(u->unitDef->id, u->team);
}

bool System::MayBuild(int factory, int product) const {
	const CUnit* u = unitHandler.GetUnit(factory);
	return u == nullptr || tech.MayBuild(u->unitDef->id, product, u->team);
}

} // namespace KT1::EconomyRules
