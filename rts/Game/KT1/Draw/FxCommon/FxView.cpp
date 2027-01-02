/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the viewer's switches, budget and sight (LUA-FREE D03; replaces LuaRules/cfx_switches.lua and
// GG.FxUnsynced). The budget's rules are Core/FxEvents/FxBudget.h (step S30).

#include "Game/KT1/Draw/FxCommon/FxView.h"

#include <algorithm>
#include <cctype>
#include <string>

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxGuard/Guard.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "System/Config/ConfigHandler.h"
#include "System/Misc/SpringTime.h"

namespace KT1::FxDraw {
namespace {

// the player's setting of each Switch (LuaUI/fx/fx_settings.lua rows, else the raw keys the gadgets read)
constexpr const char* SWITCH_KEYS[] = {"KardashevFxLights", "KardashevFxBlasts", "KardashevFxBuild", "KardashevFxShields",
	"KardashevFxCloak", "KardashevFxShake", "KardashevFxShots", "KardashevFxDamage", "KardashevTrackScale",
	"KardashevFxAbilities", "KardashevFxAmbient", "KardashevFxDecals"};
static_assert(std::size(SWITCH_KEYS) == static_cast<size_t>(Switch::Count));

int32_t budgetStep = -1;     // the step the budget was last moved to (one view per process)
spring_time pollFrom;        // the wall clock the settings poll counts from

// the setting's text, empty when unset
std::string Text(const std::string& key) {
	if (configHandler == nullptr || !configHandler->IsSet(key)) return {};
	std::string v = configHandler->GetString(key);
	std::erase_if(v, [](unsigned char c) { return std::isspace(c) != 0; });
	std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return v;
}

// every effect switch is on unless its value says otherwise
bool On(const std::string& key) {
	const std::string v = Text(key);
	return v != "0" && v != "false";
}

float ScaleSetting(const FxViewConfig& c) {
	if (configHandler == nullptr) return 1.0f;
	if (configHandler->IsSet(c.scale_key)) return configHandler->GetFloatSafe(c.scale_key, 1.0f);
	return configHandler->IsSet(c.scale_alias) ? configHandler->GetFloatSafe(c.scale_alias, 1.0f) : 1.0f;
}

} // namespace

void FxView::Init(const FxViewConfig& c) {
	config = c;
	Reset();
	playerScale = ScaleSetting(config);
	budget.Init(config.budget, playerScale);
}

void FxView::Frame(const FrameFacts& facts) {
	if (facts.Frame() == lastFrame || !Core::Rate::IsSet()) return;
	lastFrame = facts.Frame();
	// by the wall clock (cfx_switches.lua): a setting changed while the game is paused applies while it is
	const float now = (spring_gettime() - pollFrom).toSecsf();
	if (now >= nextPoll) {
		nextPoll = now + config.poll_s;
		const float scale = ScaleSetting(config);
		budget.SetScale(scale);
		const bool limiting = Text(config.limiting_key) == "1";
		const bool guard = On(config.guard_key);
		playerScale = scale;
		if (limiting && guard && scale > 0.0f) {
			const std::string key = config.scale_key + Core::FxGuard::PLAYER_SUFFIX;
			if (!Text(key).empty()) playerScale = configHandler->GetFloatSafe(key, scale);
		}
		for (int i = 0; i < static_cast<int>(Switch::Count); i++)
			states[i] = {scale > 0.0f, On(SWITCH_KEYS[i]), limiting, guard};
	}
	if (facts.Step() != budgetStep) {
		budget.NewStep(facts.Step(), budgetStep);   // several steps may have gone by since the last picture
		budgetStep = facts.Step();
	}
}

SwitchState FxView::State(Switch s) const { return states[static_cast<int>(s)]; }
bool FxView::Admit(Core::Fx::Priority priority) { return budget.Admit(priority); }
float FxView::Scale() const { return budget.ScaleValue(); }
bool FxView::Sees(Core::Fx::SeenMask seen) const { return Core::Fx::Sees(seen, LocalAllyTeam(), FullView()); }
bool FxView::SeesAlly(int32_t allyTeam) const { return FullView() || allyTeam == LocalAllyTeam(); }
bool FxView::FullView() const { return gu->spectatingFullView; }
int32_t FxView::LocalTeam() const { return gu->myTeam; }
int32_t FxView::LocalAllyTeam() const { return gu->myAllyTeam; }

void FxView::Reset() {
	pollFrom = spring_gettime();
	nextPoll = 0.0f;
	lastFrame = 0;
	budgetStep = -1;
	for (SwitchState& s : states) s = {};
}

FxView& View() {
	static FxView view;
	return view;
}

} // namespace KT1::FxDraw
