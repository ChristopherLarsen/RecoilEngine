/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: ExpState.h, as spc_exp.lua has it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Exp/ExpState.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace KT1::Core::Exp {

const Def& State::Of(int32_t def) const {
	static const Def& NONE = *new Def();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

bool State::QueueProduct(int32_t builderDef, bool shift, bool mobileProduct) const {
	return shift && mobileProduct && Of(builderDef).builder;
}

bool State::IsRemnant(int32_t unit) const {
	return std::any_of(live.begin(), live.end(), [unit](const Live& r) { return r.unit == unit; });
}

std::vector<int32_t> State::RemnantUnits() const {
	std::vector<int32_t> out;
	for (const Live& r : live) out.push_back(r.unit);
	return out;
}

bool State::Hatching(int32_t unit) const {
	return std::any_of(hatching.begin(), hatching.end(), [unit](const Hatch& h) { return h.unit == unit; });
}

std::optional<float> State::HatchOverkill(int32_t unit) const {
	const bool standing = std::any_of(hatching.begin(), hatching.end(), [unit](const Hatch& h) { return h.unit == unit && h.spawn != 0; });
	if (!standing) return std::nullopt;
	return EGG_OVERKILL;
}

bool State::BeginHatch(const Hatch& h) {
	if (Hatching(h.unit)) return false;
	hatching.push_back(h);
	return true;
}

bool State::BeginHatch(int32_t unit, int32_t spawn, int32_t def, int32_t team) {
	return BeginHatch(Hatch{unit, spawn, def, team, 0});
}

void State::HatchSpawned(int32_t unit, int32_t spawn) {
	for (Hatch& h : hatching)
		if (h.unit == unit && h.spawn == 0) h.spawn = spawn;
}

void State::EndHatch(int32_t unit) {
	// A hatchling can disappear first. A recycled id must never count as its replacement.
	for (Hatch& h : hatching)
		if (h.spawn == unit) h.spawn = 0;
	std::erase_if(hatching, [unit](const Hatch& h) { return h.unit == unit; });
}

// before version 5 an egg sank as soon as it hatched: a saved one goes on sinking and does not stop to open
void State::LoadedFrom(uint32_t version) {
	constexpr uint32_t OPENS = 5;   // DESIGN: the save version of Hatch::openSteps
	if (version >= OPENS) return;
	for (Hatch& h : hatching) h.openSteps = std::numeric_limits<int32_t>::max();
}

std::optional<float> State::OpenStep(int32_t unit, int32_t stepsPerSecond) {
	const auto it = std::find_if(hatching.begin(), hatching.end(), [unit](const Hatch& h) { return h.unit == unit; });
	if (it == hatching.end() || stepsPerSecond <= 0) return std::nullopt;
	const int32_t total = Steps(EGG_OPEN_KEYS / EGG_OPEN_RATE, stepsPerSecond);
	if (it->openSteps >= total) return std::nullopt;
	return static_cast<float>(++it->openSteps) / static_cast<float>(total);
}

float EggPetal(float open) {
	const auto eased = [open](float from, float to) {
		const float u = std::clamp((open - from) / (to - from), 0.0f, 1.0f);
		return u * u * (3.0f - 2.0f * u);
	};
	return EGG_PETAL_WIDEST * eased(EGG_PETAL_FROM, EGG_PETAL_PEAK) - (EGG_PETAL_WIDEST - EGG_PETAL_REST) * eased(EGG_PETAL_PEAK, EGG_PETAL_SETTLED);
}

EggCue State::NextEggCue(int32_t unit, int32_t stepsPerSecond) const {
	const auto it = std::find_if(hatching.begin(), hatching.end(), [unit](const Hatch& h) { return h.unit == unit; });
	if (it == hatching.end() || stepsPerSecond <= 0) return EggCue::None;
	if (it->openSteps == 0) return EggCue::Open;
	if (it->openSteps >= Steps(EGG_OPEN_KEYS / EGG_OPEN_RATE, stepsPerSecond) && it->sinkSteps == 0) return EggCue::Sink;
	return EggCue::None;
}

float State::SunkShare(int32_t unit, int32_t stepsPerSecond) const {
	const auto it = std::find_if(hatching.begin(), hatching.end(), [unit](const Hatch& h) { return h.unit == unit; });
	if (it == hatching.end() || stepsPerSecond <= 0) return 0.0f;
	return static_cast<float>(it->sinkSteps) / static_cast<float>(Steps(EGG_SINK_DEPTH / EGG_SINK_RATE, stepsPerSecond));
}

bool State::SinkStep(int32_t unit, int32_t stepsPerSecond) {
	const auto it = std::find_if(hatching.begin(), hatching.end(), [unit](const Hatch& h) { return h.unit == unit; });
	if (it == hatching.end() || stepsPerSecond <= 0) return false;
	++it->sinkSteps;
	if (it->sinkSteps < Steps(EGG_SINK_DEPTH / EGG_SINK_RATE, stepsPerSecond)) return false;
	hatching.erase(it);
	return true;
}

void State::Drop(size_t i) {
	live[i] = live.back();
	live.pop_back();
}

void State::BuildStarted(int32_t unit, int32_t carrier, bool flies) {
	if (flies) {
		++building[carrier];
		underBy[unit] = carrier;
	} else {
		external[unit] = carrier;
	}
}

bool State::MakesInside(int32_t unit, int32_t maker) const {
	for (const auto* list : {&external, &underBy})
		if (const auto it = list->find(unit); it != list->end()) return it->second == maker;
	return false;
}

std::optional<Finish> State::BuildFinished(int32_t unit) {
	if (const auto it = underBy.find(unit); it != underBy.end()) {
		const int32_t carrier = it->second;
		underBy.erase(it);
		BuildEnded(carrier);
		return Finish{carrier, false};
	}
	const auto it = external.find(unit);
	if (it == external.end()) return std::nullopt;
	const Finish done{it->second, true};
	external.erase(it);
	return done;
}

void State::LetsOut(int32_t maker, int32_t step, float seconds, int32_t stepsPerSecond) {
	letsOut[maker] = step + Steps(seconds, stepsPerSecond);
}

bool State::LettingOut(int32_t maker, int32_t step) const {
	const auto it = letsOut.find(maker);
	return it != letsOut.end() && step < it->second;
}

void State::SetHome(int32_t maker, int32_t def, Spot factory, float elmosPerMU) {
	if (Of(def).builder) homes[maker] = HomeOf(factory, elmosPerMU);
}

void State::RallyEmptied(int32_t maker, int32_t def, Spot factory, float fx, float fz, float elmosPerMU) {
	if (Of(def).builder) homes[maker] = HomeAgain(factory, fx, fz, elmosPerMU);
}

std::optional<Spot> State::Home(int32_t maker) const {
	const auto it = homes.find(maker);
	return it != homes.end() ? std::optional<Spot>(it->second) : std::nullopt;
}

float State::FreeAfterBuilds(int32_t carrier, float freePlaces) const {
	const auto it = building.find(carrier);
	return std::max(0.0f, freePlaces - static_cast<float>(it != building.end() ? it->second : 0));
}

void State::CancelOrders(int32_t builder) {
	retry.erase(builder);
	held.erase(builder);
}

void State::UnitGone(int32_t unit) {
	CancelOrders(unit);
	BuildFinished(unit);
	building.erase(unit);
	letsOut.erase(unit);
	homes.erase(unit);
	std::erase_if(underBy, [unit](const auto& entry) { return entry.second == unit; });
	std::erase_if(external, [unit](const auto& entry) { return entry.second == unit; });
}

void State::BuildEnded(int32_t carrier) {
	const auto it = building.find(carrier);
	building[carrier] = std::max(0, (it != building.end() ? it->second : 1) - 1);
}

// PARITY:XSL0401_Script.lua:38-44, :140-141: a death leaves it only from a finished unit; a reclaim whatever is built
// (the reclaim has drained buildProgress to 0 by then)
bool State::Leaves(int32_t def, bool removed, bool reclaimed, float built) const {
	const Def& d = Of(def);
	if (d.spawn == 0 || (!reclaimed && built < 1)) return false;
	return (!removed || (reclaimed && d.remnant.reclaim)) && (!reclaimed || d.remnant.reclaim);
}

int32_t Steps(float seconds, int32_t stepsPerSecond) {
	return static_cast<int32_t>(std::floor(seconds * static_cast<float>(stepsPerSecond) + 0.5f));   // DESIGN: rounds as the Lua
}

} // namespace KT1::Core::Exp
