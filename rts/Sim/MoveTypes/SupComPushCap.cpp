/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComPushCap.h"

#include "Game/GameSetup.h"
#include "System/SupComSimSwitch.h"
#include "System/StringUtil.h"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

namespace {
	// a numeric mod option (the game setup, the same on every client), else the default; parsed once
	float Opt(const char* name, float def)
	{
		const auto& mo = CGameSetup::GetModOptions();
		const auto it = mo.find(StringToLower(std::string(name)));
		if (it == mo.end())
			return def;
		char* end = nullptr;
		const float v = std::strtof(it->second.c_str(), &end);
		return (end != it->second.c_str() && std::isfinite(v) && v >= 0.0f)? v: def;
	}

	// step plus push per frame, as a fraction of top speed
	float TotalFrac() { static const SupComMatch::Value<float> v{[] { return Opt("supcompushcap_total", SupComPushCap::TOTAL_FRACTION); }}; return v; }
}

bool SupComPushCap::On()
{
	static const SupComSimSwitch::Switch on{"SupComPushCap", true};
	return on;
}

float SupComPushCap::Limit(float maxSpeed)
{
	return On()? TotalFrac() * maxSpeed: std::numeric_limits<float>::max();
}

void SupComPushCap::Clamp(float3& push, const float3& step, float maxSpeed)
{
	if (!On() || maxSpeed <= 0.0f)
		return;

	CapPush(push, step, TotalFrac() * maxSpeed);
}

float SupComPushCap::PushClearFrac() { static const SupComMatch::Value<float> v{[] { return Opt("supcompushclear", 0.1f); }}; return v; }
float SupComPushCap::PushBackFrac() { static const SupComMatch::Value<float> v{[] { return Opt("supcompushback", KT1::Core::Move::PushCap::TICK_SHARE); }}; return v; }
bool SupComPushCap::NoSlide() { static const SupComSimSwitch::Switch on{"SupComNoSlide", true}; return on; }
