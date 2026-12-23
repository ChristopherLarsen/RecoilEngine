/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: CueState.h (LUA-FREE D10): the rules of snd_events, in sim units.

#include "CueState.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Cues {
namespace {

constexpr int32_t NEVER = -1;            // DESIGN: no step yet

template<typename F> void ForColumns(CueState& s, F f) {
	f(s.mobile); f(s.fuelled); f(s.builder); f(s.active); f(s.moving); f(s.loopOn); f(s.lane);
	f(s.fuelSeen); f(s.fuelLow); f(s.fuelEmpty); f(s.refuel); f(s.repair); f(s.healthSeen);
	f(s.fuelValue); f(s.healthValue); f(s.layer); f(s.shieldUp); f(s.shieldHitStep);
	f(s.captor); f(s.captureProgress); f(s.captureGrew); f(s.captureState);
	f(s.barrelOn); f(s.chargeOn); f(s.chargeProgress);
	f(s.air); f(s.opens); f(s.stride); f(s.airMotion); f(s.opened); f(s.footDistance); f(s.footRight);
}

DenseIndex::Slot Slot(const CueState& s, int32_t id) { return s.units.SlotOf(id); }

// a flag that follows a condition; true: send the change
bool Flip(Column<uint8_t>& column, DenseIndex::Slot slot, bool value) {
	if (slot == DenseIndex::NONE || (column[slot] != 0) == value) return false;
	column[slot] = value ? 1 : 0;
	return true;
}

// once per episode: raises `bit` when `starts` and not raised yet; `ends` forgets it
uint8_t Episode(uint8_t& raised, bool starts, bool ends, uint8_t bit) {
	if (starts && raised == 0) {
		raised = 1;
		return bit;
	}
	if (ends) raised = 0;
	return 0;
}

uint8_t RepairStep(CueState& s, const CueParams& p, DenseIndex::Slot i, const FuelFacts& f) {
	if (!f.onPad) {
		s.repair[i] = 0;
		s.healthSeen[i] = 0;
		return 0;
	}
	const bool rose = s.healthSeen[i] != 0 && f.health > s.healthValue[i] + p.healthEpsilon;
	const uint8_t bit = Episode(s.repair[i], rose, f.health >= f.maxHealth - p.healthEpsilon, FUEL_REPAIR);
	s.healthValue[i] = f.health;
	s.healthSeen[i] = 1;
	return bit;
}

} // namespace

CueParams MakeParams(const CueConfig& c) {
	CueParams p;
	// the fields in steps were set at 30 a second: the same time, way and load at another rate
	p.cuesPerStep = static_cast<int32_t>(Rate::Budget30(static_cast<float>(c.max_per_step)));
	p.movingSpeed = Rate::Speed30(c.moving_speed_per_step);
	p.moveCheckSteps = Rate::Every(c.move_check_s);
	p.beamGapSteps = Rate::Of30(c.beam_gap_steps);
	p.beamLoopStopSteps = std::max<int32_t>(1, Rate::Of30(c.beam_loop_stop_steps));   // DESIGN: a period is at least one step
	p.captureStallSteps = std::max<int32_t>(1, Rate::Of30(c.capture_stall_steps));   // DESIGN: a period is at least one step
	p.buildCheckSteps = std::max<int32_t>(1, Rate::Of30(c.build_check_steps));       // DESIGN: divided by
	p.shieldHitGapSteps = Rate::Steps(c.shield_hit_gap_s);
	p.fuelLowFraction = c.fuel_low_fraction;
	p.fuelFallEpsilon = c.fuel_fall_epsilon;
	p.fuelMoveEpsilon = c.fuel_move_epsilon;
	p.healthEpsilon = c.health_epsilon;
	p.captureEpsilon = c.capture_epsilon;
	return p;
}

void CueState::Init(int32_t maxUnits, int32_t weaponDefs, const CueConfig& config) {
	units.Init(maxUnits);
	ForColumns(*this, [this](auto& column) { column.Init(units); });
	layer.Init(units, -1);
	airMotion.Init(units, -1);
	shieldUp.Init(units, SHIELD_UNSEEN);
	shieldHitStep.Init(units, NEVER);
	captor.Init(units, NEVER);
	beamStep.assign(static_cast<size_t>(std::max<int32_t>(0, weaponDefs)) + 1, NEVER);   // DESIGN: weapon def ids start at 0 or 1
	beamOn.assign(beamStep.size(), 0);
	beamUnit.assign(beamStep.size(), NEVER);
	rowStep.assign(config.rows.size(), NEVER);
	rowCount.assign(config.rows.size(), 0);
	cueNames.clear();
	for (const CueRow& row : config.rows) CueId(*this, row.cue);
	log.clear();
	step = 0;
	budget = config.max_per_step;   // cues raised before the first step pass, as the gadget's did
	sent = 0;
	cut = 0;
}

void CueState::AddUnit(int32_t id, const CueUnitKind& kind) {
	const DenseIndex::Slot i = units.Add(id);
	if (i == DenseIndex::NONE) return;
	mobile[i] = kind.mobile ? 1 : 0;
	fuelled[i] = kind.fuelled ? 1 : 0;
	builder[i] = kind.builder ? 1 : 0;
	active[i] = kind.active ? 1 : 0;
	air[i] = kind.air ? 1 : 0;
	opens[i] = kind.opens ? 1 : 0;
	stride[i] = kind.stride;
	airMotion[i] = -1;
	opened[i] = 0;
	footDistance[i] = 0.0f;
	footRight[i] = 0;
}

bool CueState::RemoveUnit(int32_t id) {
	const DenseIndex::Slot i = units.SlotOf(id);
	if (i == DenseIndex::NONE) return false;
	const bool loop = loopOn[i] != 0 || lane[i] != 0;   // DESIGN (port 23-001): any lane on stops with the unit
	const DenseIndex::Move move = units.Remove(id);
	ForColumns(*this, [&move](auto& column) { column.Apply(move); });
	return loop;
}

std::vector<LoopOn> LoopsOn(CueState& state) {
	std::vector<LoopOn> on;
	for (const int32_t id : state.units.AscendingIds()) {
		const DenseIndex::Slot i = state.units.SlotOf(id);
		if (state.moving[i] != 0) on.push_back({id, LoopOn::Kind::Move});
		if (const uint8_t top = TopLane(state.lane[i]); top != 0) on.push_back({id, LoopOn::Kind::Lane, top});
		if (state.barrelOn[i] != 0) on.push_back({id, LoopOn::Kind::Barrel});
	}
	for (size_t wd = 0; wd < state.beamOn.size() && wd < state.beamUnit.size(); ++wd) {
		if (state.beamOn[wd] != 0 && state.beamUnit[wd] >= 0)
			on.push_back({state.beamUnit[wd], LoopOn::Kind::Beam, 0, static_cast<int32_t>(wd)});
	}
	return on;
}

int32_t CueId(CueState& state, std::string_view name) {
	for (size_t i = 0; i < state.cueNames.size(); ++i) {
		if (state.cueNames[i] == name) return static_cast<int32_t>(i);
	}
	state.cueNames.emplace_back(name);
	return static_cast<int32_t>(state.cueNames.size()) - 1;
}

void BeginStep(CueState& state, const CueParams& params, int32_t step) {
	state.step = step;
	Refill(state, params);
}

void Refill(CueState& state, const CueParams& params) {
	state.budget = params.cuesPerStep;   // cues left over are lost with their step
}

bool Admit(CueState& state) {
	if (state.budget <= 0) {
		++state.cut;
		return false;
	}
	--state.budget;
	++state.sent;
	return true;
}

void Log(CueState& state, int32_t unit, int32_t cue, const float (&pos)[3]) {
	state.log.push_back({state.step, unit, cue, {pos[0], pos[1], pos[2]}});
}

bool RowFits(const CueRow& row, std::string_view on, std::string_view unitClass, std::string_view weapon) {
	const EventMapRow& m = row.map;
	if (m.on != on) return false;
	if (!m.unit_class.empty() && m.unit_class != unitClass) return false;
	return m.weapon.empty() || m.weapon == weapon;
}

bool RowMatches(const CueRow& row, std::string_view on, std::string_view unitClass, std::string_view weapon, TeamRelation relation) {
	if (!RowFits(row, on, unitClass, weapon)) return false;
	const TeamRelation wanted = ParseRelation(row.map.relation);
	if (wanted == TeamRelation::Any || wanted == relation) return true;
	return wanted == TeamRelation::Allied && relation == TeamRelation::Own;   // the viewer's own team is allied
}

bool RowAdmit(CueState& state, const CueConfig& config, int32_t row) {
	if (row < 0 || row >= static_cast<int32_t>(state.rowStep.size())) return false;
	const CueRow& r = config.rows[row];
	int32_t& last = state.rowStep[row];
	if (r.min_gap_s > 0.0f && last >= 0 && state.step - last < Rate::Steps(r.min_gap_s)) return false;
	const int32_t perSecond = Rate::StepsPerSecond();
	if (last < 0 || last / perSecond != state.step / perSecond) state.rowCount[row] = 0;
	if (r.max_per_s > 0.0f && static_cast<float>(state.rowCount[row]) >= r.max_per_s) return false;
	++state.rowCount[row];
	last = state.step;
	return true;
}

bool Admitted(CueState& state, const CueConfig& config, int32_t row, std::string_view on) {
	if (LoopEdge(on)) {
		++state.sent;
		return true;
	}
	return RowAdmit(state, config, row) && Admit(state);
}

bool BeamAdmit(CueState& state, const CueParams& params, int32_t weaponDef) {
	if (weaponDef < 0 || weaponDef >= static_cast<int32_t>(state.beamStep.size())) return false;
	int32_t& last = state.beamStep[weaponDef];
	if (last >= 0 && state.step - last < params.beamGapSteps) return false;
	last = state.step;
	return true;
}

BeamCue BeamLaneStep(CueState& state, const CueParams& params, int32_t weaponDef) {
	if (weaponDef < 0 || weaponDef >= static_cast<int32_t>(state.beamStep.size())) return BeamCue::None;
	const int32_t last = state.beamStep[weaponDef];
	uint8_t& on = state.beamOn[weaponDef];
	if (on != 0) {
		if (last < 0 || state.step - last < params.beamLoopStopSteps) return BeamCue::None;
		on = 0;
		state.beamStep[weaponDef] = NEVER;   // the next admitted hit starts anew
		return BeamCue::Stop;
	}
	if (last < 0) return BeamCue::None;
	if (state.step - last >= params.beamLoopStopSteps) {   // a stale impact nobody started a loop for
		state.beamStep[weaponDef] = NEVER;
		return BeamCue::None;
	}
	on = 1;
	return BeamCue::Start;
}

bool MoveDue(const CueParams& params, int32_t id, int32_t step) {
	return id % params.moveCheckSteps == step % params.moveCheckSteps;
}

bool MoveChanged(CueState& state, int32_t id, bool moving) { return Flip(state.moving, Slot(state, id), moving); }

bool LoopChanged(CueState& state, int32_t id, bool on) {
	const DenseIndex::Slot i = Slot(state, id);
	const bool changed = Flip(state.loopOn, i, on);
	if (changed && i != DenseIndex::NONE) state.lane[i] = on ? (state.lane[i] | LANE_BUILD) : (state.lane[i] & ~LANE_BUILD);
	return changed;
}

bool LaneStep(CueState& state, int32_t id, uint8_t lane, bool on) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE || lane == 0 || (lane & (lane - 1)) != 0 || (lane & ~LANE_ALL) != 0) return false;
	const bool before = (state.lane[i] & lane) != 0;
	if (before == on) return false;
	state.lane[i] = on ? (state.lane[i] | lane) : (state.lane[i] & ~lane);
	if (lane == LANE_BUILD) state.loopOn[i] = on ? 1 : 0;   // the build bit and the old build-loop flag are one
	return true;
}

uint8_t TopLane(uint8_t bits) {
	// DESIGN (port 23-001): a work lane over build over active; among the work lanes capture, reclaim, enhance,
	// teleport (in that order); the beam bit (and any bit that is no lane) never suppresses
	if (bits & LANE_CAPTURE) return static_cast<uint8_t>(Lane::Capture);
	if (bits & LANE_RECLAIM) return static_cast<uint8_t>(Lane::Reclaim);
	if (bits & LANE_ENHANCE) return static_cast<uint8_t>(Lane::Enhance);
	if (bits & LANE_TELEPORT) return static_cast<uint8_t>(Lane::Teleport);
	if (bits & LANE_BUILD) return static_cast<uint8_t>(Lane::Build);
	if (bits & LANE_ACTIVE) return static_cast<uint8_t>(Lane::Active);
	return static_cast<uint8_t>(Lane::None);
}

BarrelCue BarrelStep(CueState& state, int32_t id, bool tracking) {
	if (!Flip(state.barrelOn, Slot(state, id), tracking)) return BarrelCue::None;
	return tracking ? BarrelCue::Start : BarrelCue::Stop;
}

ChargeCue ChargeStep(CueState& state, int32_t id, float progress) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE) return ChargeCue::None;
	uint8_t& on = state.chargeOn[i];
	float& prev = state.chargeProgress[i];
	if (progress <= 0.0f) {                    // reset: no charge under way
		on = 0;
		prev = 0.0f;
		return ChargeCue::None;
	}
	prev = progress;
	// DESIGN: the state is per unit, so two weapons winding in turn must not re-raise the cue: only a
	// progress-0 reset starts a new episode. A charge already complete at its first look (a one-frame
	// charge at this step rate) still raises here; held complete afterwards stays silent.
	if (on != 0) return ChargeCue::None;
	on = 1;
	return ChargeCue::Start;
}

AirCue AirStep(CueState& state, int32_t id, AirMotion motion) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE || state.air[i] == 0) return AirCue::None;
	const int8_t before = state.airMotion[i];
	const int8_t now = static_cast<int8_t>(motion);
	state.airMotion[i] = now;
	if (before < 0 || before == now) return AirCue::None;
	switch (motion) {
		case AirMotion::Up: return AirCue::TakeOff;
		case AirMotion::Top: return before == static_cast<int8_t>(AirMotion::Bottom) ? AirCue::TakeOff : AirCue::None;
		case AirMotion::Down: return AirCue::Landing;
		case AirMotion::Bottom: return AirCue::Landed;
	}
	return AirCue::None;
}

OpenCue OpenStep(CueState& state, int32_t id, bool open) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE || state.opens[i] == 0) return OpenCue::None;
	if (!Flip(state.opened, i, open)) return OpenCue::None;
	return open ? OpenCue::Open : OpenCue::Close;
}

FootCue FootStep(CueState& state, int32_t id, float walked) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE || state.stride[i] <= 0.0f || walked <= 0.0f) return FootCue::None;
	float& d = state.footDistance[i];
	d += walked;
	if (d < state.stride[i]) return FootCue::None;
	// DESIGN: one footfall a look at most; a long look keeps only the remainder of a stride
	d = std::fmod(d, state.stride[i]);
	const bool right = state.footRight[i] != 0;
	state.footRight[i] = right ? 0 : 1;
	return right ? FootCue::Right : FootCue::Left;
}

WaterCross WaterStep(int8_t& under, bool nowUnder) {
	const int8_t before = under;
	under = nowUnder ? 1 : 0;
	if (before < 0 || before == under) return WaterCross::None;
	return nowUnder ? WaterCross::Enter : WaterCross::Exit;
}

std::string_view DeathWaterCue(const DeathFacts& f) {
	if (f.captured || !f.overWater) return {};
	return f.air ? std::string_view("air_water_impact") : std::string_view();
}

std::string_view LaneChangeCue(uint8_t laneBit, bool on) {
	if (laneBit == LANE_RECLAIM) return on ? "reclaim_start" : "reclaim_stop";
	if (laneBit == LANE_CAPTURE && !on) return "capture_stop";
	if (laneBit == LANE_BUILD && !on) return "build_stop";
	return {};
}

std::string_view TargetCaptureCue(CaptureCue cue, float progress) {
	if (cue == CaptureCue::Start) return "being_captured_start";
	if (cue == CaptureCue::Stall) return progress <= 0.0f ? "being_captured_fail" : "being_captured_stop";
	return {};
}

std::string WaterVariant(std::string_view base, bool underwater, bool optIn) {
	return underwater && optIn ? std::string(base) + "_water" : std::string(base);
}

uint8_t FuelStep(CueState& state, const CueParams& params, int32_t id, const FuelFacts& facts) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE || facts.capacity <= 0.0f) return 0;
	const float v = facts.fuel;
	if (state.fuelSeen[i] == 0) {
		state.fuelSeen[i] = 1;
		state.fuelValue[i] = v;
	}
	const float before = state.fuelValue[i];
	const float low = (facts.lowFraction < 0.0f ? params.fuelLowFraction : facts.lowFraction) * facts.capacity;

	uint8_t cues = Episode(state.fuelLow[i], v < low && v < before + params.fuelFallEpsilon, v >= low, FUEL_LOW);
	cues |= Episode(state.fuelEmpty[i], v <= 0.0f, v > 0.0f, FUEL_EMPTY);
	const bool rising = v > before + params.fuelMoveEpsilon;
	const bool over = !rising && (v >= facts.capacity - params.fuelFallEpsilon || v < before - params.fuelMoveEpsilon);
	cues |= Episode(state.refuel[i], rising, over, FUEL_REFUEL);
	state.fuelValue[i] = v;
	return cues | RepairStep(state, params, i, facts);
}

void FuelForget(CueState& state, int32_t id) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE) return;
	state.fuelSeen[i] = state.fuelLow[i] = state.fuelEmpty[i] = state.refuel[i] = state.repair[i] = state.healthSeen[i] = 0;
}

CaptureCue CaptureStep(CueState& state, const CueParams& params, int32_t target, int32_t captor, float progress) {
	const DenseIndex::Slot i = Slot(state, target);
	if (i == DenseIndex::NONE) return CaptureCue::None;
	uint8_t& phase = state.captureState[i];     // 0 none, 1 growing, 2 stalled
	if (state.captor[i] != captor) {            // DS-000015: a new captor starts clean, as in FAF
		phase = 0;
		state.captureProgress[i] = 0.0f;
	}
	state.captor[i] = captor;
	if (progress <= 0.0f) {                     // work that had begun is lost
		const bool stalls = phase == 1;
		CaptureEnd(state, target);
		return stalls ? CaptureCue::Stall : CaptureCue::None;
	}
	CaptureCue cue = CaptureCue::None;
	if (phase == 0) {
		phase = 1;
		state.captureProgress[i] = progress;
		state.captureGrew[i] = state.step;
		cue = CaptureCue::Start;
	}
	if (progress > state.captureProgress[i] + params.captureEpsilon) {
		state.captureGrew[i] = state.step;
		phase = 1;
	}
	state.captureProgress[i] = progress;
	if (phase == 1 && state.step - state.captureGrew[i] >= params.captureStallSteps) {
		phase = 2;   // DESIGN: x, y, z
		cue = CaptureCue::Stall;
	}
	return cue;
}

void CaptureEnd(CueState& state, int32_t target) {
	const DenseIndex::Slot i = Slot(state, target);
	if (i == DenseIndex::NONE) return;
	state.captureState[i] = 0;
	state.captor[i] = NEVER;
	state.captureProgress[i] = 0.0f;
}

int32_t CaptureLeaver(const CueState& state, int32_t target, int32_t captorTarget) {
	const DenseIndex::Slot i = Slot(state, target);
	if (i == DenseIndex::NONE) return -1;
	const int32_t captor = state.captor[i];
	if (captor < 0 || captor == target) return -1;
	return captorTarget == target ? captor : -1;   // DS-000015: an abandoned target no longer holds its captor
}

LayerCue LayerStep(CueState& state, int32_t id, bool submerged) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE) return LayerCue::None;
	const int8_t before = state.layer[i];
	state.layer[i] = submerged ? 1 : 0;
	if (before < 0 || before == state.layer[i]) return LayerCue::None;
	return submerged ? LayerCue::Dive : LayerCue::Surface;
}

ShieldCue ShieldStateStep(CueState& state, int32_t id, int up, bool collapsed) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE) return ShieldCue::None;
	if (up < 0) {
		state.shieldUp[i] = SHIELD_UNSEEN;
		state.shieldHitStep[i] = NEVER;
		return ShieldCue::None;
	}
	const int8_t before = state.shieldUp[i];
	state.shieldUp[i] = static_cast<int8_t>(up);
	if (before == SHIELD_UNSEEN || before == up) return ShieldCue::None;
	if (up == 1) return ShieldCue::Up;
	return collapsed ? ShieldCue::Break : ShieldCue::Fall;
}

bool ShieldHitAdmit(CueState& state, const CueParams& params, int32_t id) {
	const DenseIndex::Slot i = Slot(state, id);
	if (i == DenseIndex::NONE) return false;
	int32_t& last = state.shieldHitStep[i];
	if (last >= 0 && state.step - last < params.shieldHitGapSteps) return false;
	last = state.step;
	return true;
}

bool ZoomHeld(float height, float cut) { return cut > 0.0f && height > cut; }

} // namespace KT1::Core::Cues
