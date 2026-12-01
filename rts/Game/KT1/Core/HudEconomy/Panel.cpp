/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the economy panel figures from the existing hud_economy.lua and eco_readout.lua.

#include "Panel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace KT1::Core::HudEconomy {
namespace {

constexpr float EMPTY = 0.5f;          // PLACEHOLDER: RE UI-300, empty store in eco_readout.lua
constexpr float FULL_SHARE = 0.995f;   // PLACEHOLDER: eco_readout.lua, full work despite averaging noise
constexpr float FULL_AT = 0.8f;        // DESIGN: Material warning threshold (brief economy-panel)
constexpr float LOW_AT = 0.2f;         // DESIGN: Power warning threshold (brief economy-panel)
constexpr float MATERIAL_RED = 2.0f;   // DESIGN: Material income/spending threshold (brief economy-panel)
constexpr float POWER_RED = 0.25f;     // DESIGN: Power income/spending threshold (brief economy-panel)
constexpr float POWER_YELLOW = 0.75f;  // DESIGN: Power income/spending threshold (brief economy-panel)
constexpr float HYST_STORE = 0.05f;    // DESIGN: storage hysteresis (value audit UI, UI-306)
constexpr float HYST_RATIO = 0.1f;     // DESIGN: ratio hysteresis (value audit UI, UI-306)
constexpr float ETA_DEAD = 0.5f;       // DESIGN: UI-GAP-009 R3, net rate per second
constexpr float ETA_LIMIT = 600.0f;    // DESIGN: UI-GAP-009 R4, seconds
constexpr float STALL_SOON = 15.0f;    // DESIGN: seconds to empty (docs/design/econ-hud)

Level WarningLevel(bool material, float fraction, float gross, float spend, float ratio, bool leaving) {
	const float storeMargin = leaving ? HYST_STORE : 0.0f;
	const float ratioMargin = leaving ? HYST_RATIO : 0.0f;
	if (material) {
		if (fraction > FULL_AT - storeMargin && gross > spend * (1.0f - ratioMargin))
			return ratio > MATERIAL_RED * (1.0f - ratioMargin) ? Level::Alert : Level::Caution;
	} else if (fraction < LOW_AT + storeMargin && spend > gross * (1.0f - ratioMargin)) {
		if (ratio < POWER_RED * (1.0f + ratioMargin)) return Level::Alert;
		if (ratio < POWER_YELLOW * (1.0f + ratioMargin)) return Level::Caution;
	}
	return Level::Clear;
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

std::optional<float> Limiting(const Resource& in) {
	if (!in.store || !in.request || !in.granted || *in.store > EMPTY || *in.request <= 0.0f) return std::nullopt;
	const float share = std::clamp(*in.granted / *in.request, 0.0f, 1.0f);
	if (share >= FULL_SHARE) return std::nullopt;
	return share;
}

} // namespace

std::string PlainInt(float value) {
	// Lua rounds pos/neg by adding half a unit, except when the float already contains whole numbers.
	constexpr float WHOLE_FLOAT = 8388608.0f;   // 2^23, the engine Lua number's mantissa precision
	const float rounded = std::abs(value) >= WHOLE_FLOAT ? value : std::floor(value + 0.5f);
	// Stock Lua's %d uses a signed long in the released configuration. The
	// Windows conversion produces the minimum value for out-of-range inputs.
#ifdef _WIN32
	constexpr double LIMIT = 2147483648.0; // signed 32-bit long, one past its maximum
	const double wide = rounded;
	if (!(wide >= -LIMIT && wide < LIMIT)) return "-2147483648";
	return std::to_string(static_cast<int32_t>(rounded));
#else
	constexpr double LIMIT = 9223372036854775808.0; // signed 64-bit long, one past its maximum
	const double wide = rounded;
	if (!(wide >= -LIMIT && wide < LIMIT)) return "-9223372036854775808";
	return std::to_string(static_cast<int64_t>(rounded));
#endif
}

std::string SignedNet(float net) {
	const std::string rounded = PlainInt(net);
	return net > 0.0f && rounded != "0" ? "+" + rounded : rounded;
}

std::string ReclaimFigures(const std::string& rate, const std::string& total, bool storeFull) {
	return "+" + rate + "/s  total " + total + (storeFull ? "  \xC2\xB7 store full" : "");
}

int WorkPercent(float share) {
	return std::min(99, static_cast<int>(std::floor(100.0f * share + 0.5f)));
}

Readout Read(const Resource& in, bool material, Level previous) {
	Readout out;
	out.store = in.store.value_or(0.0f);
	out.capacity = in.capacity;
	out.income = in.income;
	out.reclaim = in.reclaim;
	const float granted = in.granted.value_or(0.0f);
	const float request = in.request.value_or(0.0f);
	const bool empty = out.store <= EMPTY;
	const bool full = in.capacity > 0.0f && out.store >= in.capacity - EMPTY;
	out.spend = empty ? std::max(request, granted) : granted;
	out.requested = empty && request > granted;
	const float gross = out.income + out.reclaim;
	out.net = gross - out.spend;
	const float ratio = out.spend > 0.0f ? gross / out.spend : (gross > 0.0f ? std::numeric_limits<float>::infinity() : 0.0f);
	out.efficiency = out.spend > 0.0f ? std::min(1.0f, ratio) : 1.0f;
	if (in.capacity > 0.0f) {
		const float fraction = out.store / in.capacity;
		out.fill = 100.0f * std::min(1.0f, fraction);
		out.warning = WarningLevel(material, fraction, gross, out.spend, ratio, false);
		if (previous > out.warning) {
			const Level relaxed = WarningLevel(material, fraction, gross, out.spend, ratio, true);
			out.warning = std::max(out.warning, std::min(previous, relaxed));
		}
	}
	const float largest = std::max(gross, out.spend);
	if (largest > 0.0f) {
		// DESIGN: UI-SPEC E3, two halves of one balance bar.
		out.balanceIn = 50.0f * gross / largest;
		out.balanceOut = 50.0f * out.spend / largest;
	}
	if (out.net < 0.0f) {
		// The original low Power flash is steady caution, as is the rest of the panel.
		out.rateRole = (empty || in.capacity <= 0.0f) ? RateRole::Alert : RateRole::Caution;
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
