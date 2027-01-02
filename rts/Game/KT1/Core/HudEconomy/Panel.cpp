/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the economy panel figures from the existing hud_economy.lua and eco_readout.lua.

#include "Panel.h"
#include "../HudKit/Format.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace KT1::Core::HudEconomy {
namespace {

constexpr float EMPTY = 0.5f;          // PLACEHOLDER: RE UI-300, empty store in eco_readout.lua
constexpr float FULL_SHARE = 0.995f;   // PLACEHOLDER: eco_readout.lua, full work despite averaging noise
// PARITY ui/game/economy.lua:339-366, 441-446: thresholds against the efficiency in whole percent; between the bands
// the warning keeps its state.
constexpr float FULL_AT = 0.8f;        // PARITY economy.lua:340 Material store above
constexpr float LOW_AT = 0.2f;         // PARITY economy.lua:354 Power store below
constexpr float MATERIAL_RED = 2.0f;   // PARITY economy.lua:341
constexpr float MATERIAL_YELLOW = 1.0f; // PARITY economy.lua:343
constexpr float POWER_RED = 0.25f;     // PARITY economy.lua:355
constexpr float POWER_YELLOW = 0.75f;  // PARITY economy.lua:357
constexpr float POWER_CLEAR = 1.0f;    // PARITY economy.lua:359
constexpr float ETA_DEAD = 0.5f;       // DESIGN: UI-GAP-009 R3, net rate per second
constexpr float ETA_LIMIT = 600.0f;    // DESIGN: UI-GAP-009 R4, seconds
constexpr float STALL_SOON = 15.0f;    // DESIGN: seconds to empty (docs/design/econ-hud)

Level WarningLevel(bool material, float fraction, float gross, float spend, Level previous) {
	const float eff = spend == 0.0f ? gross * 100.0f : std::round(gross / spend * 100.0f);   // PARITY economy.lua:443-446
	if (material) {
		if (!(fraction > FULL_AT)) return Level::Clear;
		if (eff > MATERIAL_RED) return Level::Alert;
		if (eff > MATERIAL_YELLOW) return Level::Caution;
		return eff < MATERIAL_YELLOW ? Level::Clear : previous;
	}
	if (!(fraction < LOW_AT)) return Level::Clear;
	if (eff < POWER_RED) return Level::Alert;
	if (eff < POWER_YELLOW) return Level::Caution;
	return eff > POWER_CLEAR ? Level::Clear : previous;
}

std::optional<std::string> Eta(float store, float capacity, float net, bool full) {
	if (capacity <= 0.0f) return std::nullopt;
	if (full && net >= 0.0f) return "full";
	if (std::abs(net) < ETA_DEAD) return std::nullopt;
	const float seconds = net < 0.0f ? store / -net : (capacity - store) / net;
	if (seconds > ETA_LIMIT) return std::nullopt;
	const float minutes = std::floor(seconds / 60.0f);
	const int remainder = static_cast<int>(std::floor(seconds - minutes * 60.0f));
	return std::string(net < 0.0f ? "empty in " : "full in ") + PlainInt(minutes)
		+ (remainder < 10 ? ":0" : ":") + std::to_string(remainder);
}

} // namespace

bool Empty(float store) { return store <= EMPTY; }

namespace {

std::optional<float> Limiting(const Resource& in) {
	if (!in.store || !in.request || !in.granted || !Empty(*in.store) || *in.request <= 0.0f) return std::nullopt;
	const float share = std::clamp(*in.granted / *in.request, 0.0f, 1.0f);
	if (share >= FULL_SHARE) return std::nullopt;
	return share;
}

} // namespace

std::string PlainInt(float value) {
	// Lua rounds pos/neg by adding half a unit, except when the float already contains whole numbers.
	constexpr float WHOLE_FLOAT = 8388608.0f;   // 2^23, the engine Lua number's mantissa precision
	const float rounded = std::abs(value) >= WHOLE_FLOAT ? value : std::floor(value + 0.5f);
	return std::to_string(static_cast<long long>(rounded));
}

namespace {
int FaceInt(float value) {
	if (std::isnan(value)) return 0;
	constexpr int MOST = 99999999;          // PARITY: economy.lua fmtnum
	constexpr float OVER = 1e8f;            // the next float; MOST itself has none
	return std::clamp(std::stoi(PlainInt(std::clamp(value, -OVER, OVER))), -MOST, MOST);
}
} // namespace

std::string Face(float value) { return HudKit::Thousands(FaceInt(std::max(0.0f, value))); }

std::string FaceNet(float net) {
	const int whole = FaceInt(net);
	return (whole < 0 ? "" : "+") + HudKit::Thousands(whole);
}

// The room is measured in the theme's fonts: store, capacity and rate stand side by side on the top line, in Glass income,
// reclaim and spending on the low one.
Size FaceSize(bool bulkhead, float most, size_t top, size_t low) {
	const size_t topTight = bulkhead ? 28 : 25;   // DESIGN: characters, as in 9,999,999 / 9,999,999 +1,234,567 and +10,000
	constexpr size_t LOW_TIGHT = 24;        // DESIGN: characters, as in +9,999,999 +100 -9,999,999
	constexpr size_t TOP_DENSE = 23;        // DESIGN: characters, as in 885,600 / 1,152,000 +10,350
	constexpr float DENSE_FROM = 10000.0f;  // DESIGN: Glass's first step
	if (top > topTight || (!bulkhead && low > LOW_TIGHT)) return Size::Tight;
	return (bulkhead ? top > TOP_DENSE : most >= DENSE_FROM) ? Size::Dense : Size::Usual;
}

std::string SignedNet(float net) {
	const std::string rounded = PlainInt(net);
	return net > 0.0f && rounded != "0" ? "+" + rounded : rounded;
}

RateRole ShownRole(const Readout& row) {
	return row.rateRole == RateRole::Caution && PlainInt(row.net) == "0" ? RateRole::Healthy : row.rateRole;
}

std::string OverlayRate(float net) {
	// A neutral row must not show a gain or loss when the other resource is active.
	if (!std::isfinite(net) || std::fabs(net) < 0.05f) return "0";
	return HudKit::Fmt(std::fabs(net) < 10.0f ? "%+.1f" : "%+.0f", net);
}

std::string ReclaimFigures(const std::string& rate, const std::string& total, bool storeFull) {
	return "+" + rate + "/s  total " + total + (storeFull ? "  \xC2\xB7 store full" : "");
}

int WorkPercent(float share) {
	return std::min(99, static_cast<int>(std::floor(100.0f * share + 0.5f)));
}

int BuildSpeed(const Readout& material, const Readout& power) {
	constexpr int ALL = 100;             // DESIGN: percent
	const auto of = [](const Readout& r) { return r.limiting ? WorkPercent(*r.limiting) : ALL; };
	return std::min(of(material), of(power));
}

int Deficit(const Readout& power) { return power.limiting ? 100 - WorkPercent(*power.limiting) : 0; }   // DESIGN: percent

Readout Read(const Resource& in, bool material, Level previous) {
	Readout out;
	out.store = in.store.value_or(0.0f);
	out.capacity = in.capacity;
	out.income = in.income;
	out.reclaim = in.reclaim;
	const float granted = in.granted.value_or(0.0f);
	const float request = in.request.value_or(0.0f);
	const bool empty = out.empty = Empty(out.store);
	const bool full = in.capacity > 0.0f && out.store >= in.capacity - EMPTY;
	out.storeFull = full;
	out.spend = empty ? std::max(request, granted) : granted;
	out.requested = empty && request > granted;
	const float gross = out.income + out.reclaim;
	out.net = gross - out.spend;
	const float ratio = out.spend > 0.0f ? gross / out.spend : (gross > 0.0f ? std::numeric_limits<float>::infinity() : 0.0f);
	// With zero expense the percentage is income times 100, capped at 100%.
	out.efficiency = std::clamp(out.spend > 0.0f ? ratio : gross, 0.0f, 1.0f);
	if (in.capacity > 0.0f) {
		const float fraction = out.store / in.capacity;
		out.fill = 100.0f * std::clamp(fraction, 0.0f, 1.0f);
		out.warning = WarningLevel(material, fraction, gross, out.spend, previous);
	}
	const float largest = std::max(gross, out.spend);
	if (largest > 0.0f) {
		// DESIGN: UI-SPEC E3, two halves of one balance bar.
		out.balanceIn = 50.0f * gross / largest;
		out.balanceOut = 50.0f * out.spend / largest;
	}
	if (out.net < 0.0f) {
		// A fractional reserve can already show requested spending, but is still positive.
		out.rateRole = (out.store <= 0.0f || in.capacity <= 0.0f) ? RateRole::Alert : RateRole::Caution;
		out.lowFlash = !material && out.rateRole == RateRole::Caution && out.store / in.capacity < LOW_AT;
	}

	out.eta = Eta(out.store, in.capacity, out.net, full);
	out.limiting = Limiting(in);
	if (out.limiting) {
		out.status = Level::Alert;
		out.word = "STALLING";
		out.showEta = false;
	} else if (out.net < 0.0f && out.eta && *out.eta != "full") {
		out.status = out.warning == Level::Alert || empty || out.store / -out.net < STALL_SOON ? Level::Alert : Level::Caution;
		out.word = "STALL";
	} else if (full && out.net > EMPTY && material) {
		out.status = out.warning == Level::Alert ? Level::Alert : Level::Caution;
		out.word = "WASTING " + PlainInt(out.net) + "/s";
		out.showEta = false;
	} else if (full) {
		out.status = Level::Full;
		out.word = "FULL";
		out.showEta = false;
	} else {
		out.status = out.warning;
		out.word = out.warning == Level::Clear ? "OK" : (material ? "FILLING" : "LOW");
	}
	return out;
}

} // namespace KT1::Core::HudEconomy
