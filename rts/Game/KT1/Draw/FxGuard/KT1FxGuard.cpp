/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: FxGuard (version 1). The frame rate guard of the optional effects and the step-down of shadows and
// water at the start of a match. With KT1AutoCut both make way for Core/AutoCut: looks are given up step by step to stay above
// 30 pictures a second, only while drawing is the limit, never water (owner 2026-12-30). The switch KardashevFxGuard serves either.
// The ground marks have their own steps, off by default: with KardashevAutoMarks tracks and scorch marks, then building plates fade out
// while the pictures are slow and fade in again (MarksConfig). The older limit then leaves the marks alone.
// Replaces:   LuaUI/Widgets/gfx_fx_guard.lua, gfx_ladder.lua, LuaUI/fx/guard.lua, fx/overlay.lua, lib/gfx_ladder.lua
// Switch:     mod option kt1_fxguard (unset: kt1_fam_effects, else off). Off on the front end.
// Reads:      config settings (the effect switches, VSync), the window's refresh rate, mod options fxopt_force,
//             fxopt_test, perf_fps, perf_marks, ladder_seconds
// Writes:     the session overlay of KardashevFxGuardLimiting, KardashevDecalScale, KardashevTrackScale and
//             KardashevFxScale; the settings the steps change, put back when the game ends
// Draws:      nothing
// Timer:      KT1::FxGuard
// Doc:        game-build docs/engine/rules/fxguard.md

#include "FxGuard.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/AutoCut/AutoCut.h"
#include "Game/KT1/Core/FxGuard/Guard.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/PictureClock.h"
#include "Game/KT1/Host/PictureCuts.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Misc/GlobalConstants.h"   // KT1 lint: allow draw-sim-include the step rate constant
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

#include <SDL_video.h>

#include <cstdlib>
#include <memory>

CONFIG(bool, KT1GuardSteady).defaultValue(true).description("The limit at 60 lets effects come back only after a minute that is fast enough, and later each time that was too early. Off: after 4 seconds, as before. Read when a match starts.");
CONFIG(bool, KT1AutoCut).defaultValue(false).description("The switch KardashevFxGuard gives up looks one by one to stay above 30 pictures a second, never water. Off: it is the older limit at 60. Read when a match starts.");

namespace KT1 {
namespace FxGuard {
namespace {

namespace G = Core::FxGuard;
constexpr const char* NAME = "FxGuard";
constexpr const char* STATE_KEY = "KardashevFxGuardLimiting";
constexpr const char* MARKS_KEY = "KardashevAutoMarks";   // the player's switch, off unless set
constexpr float POLL = 0.5f;       // DESIGN: seconds between looks at the switches
constexpr float LOG_EVERY = 5.0f;  // DESIGN: seconds between lines of a test run

std::string Option(const char* key) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(key);
	return it == options.end() ? std::string() : it->second;
}
std::optional<float> OptionNumber(const char* key) {
	const std::string v = Option(key);
	char* end = nullptr;
	const float n = std::strtof(v.c_str(), &end);
	return end == v.c_str() ? std::nullopt : std::optional<float>(n);
}
std::string Get(const std::string& key) { return configHandler->IsSet(key) ? configHandler->GetString(key) : std::string(); }

const G::SettingsIo SESSION = {Get, [](const std::string& k, const std::string& v) { configHandler->SetString(k, v, true); }, {}};
const G::SettingsIo KEPT = {Get, [](const std::string& k, const std::string& v) { configHandler->SetString(k, v); },
	[](const std::string& c) { Looks::Command(c); }};

class FxGuardRule: public Rule, public DrawSystem {
public:
	FxGuardRule(): Rule({NAME, 1, false, "LuaUI/Widgets/gfx_fx_guard.lua, gfx_ladder.lua", false}) {}

	void Start() override {
		if (!Looks::FrontEnd()) DrawPhases::Add(this);
	}

	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Update); }
	int Order() const override { return 2; }   // DESIGN: before the effects that read it
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }

	void Draw(const DrawContext& ctx) override {
		const float now = spring_gettime().toSecsf();
		const float dt = last < 0.0f ? 0.0f : now - last;
		if (!guard) Begin();
		last = now;
		if (cutter) Cut(dt);
		guard->Frame(dt);
		sinceRead += dt;
		if (sinceRead >= POLL) Read();
		if (ladder && Looks::SettingOn("KardashevFxGuard", true)) {
			const float seconds = static_cast<float>(ctx.facts.Step()) / GAME_SPEED;
			const std::string step = ladder->Update(dt, guard->Average(), seconds, KEPT);
			if (!step.empty()) LOG("[GFXLADDER] average %.1f fps: step %s (%d taken)", guard->Average().value_or(0.0f), step.c_str(),
				static_cast<int>(ladder->Taken().size()));
		}
		if (!test) return;
		sinceLog += dt;
		if (sinceLog < LOG_EVERY) return;
		sinceLog = 0.0f;
		LOG("[FXGUARD] average %.1f limiting %d changes %d", guard->Average().value_or(0.0f), guard->Limiting(), guard->Changes());
	}

	void Kill() override {
		if (!guard) return;
		overlay.Release(SESSION);
		SESSION.set(STATE_KEY, "0");
		if (ladder && !ladder->Taken().empty()) {
			// the game ends: the values only, the next start takes them
			G::SettingsIo io = KEPT;
			io.command = Store;
			LOG("[GFXLADDER] shutdown: %d step(s) put back", static_cast<int>(ladder->Restore(io)));
		}
		if (cutter) LOG("[AUTOCUT] end: level %d, %d cuts, %d back", cutter->Level(), cutter->CutCount(), cutter->BackCount());
		cutter.reset();
		PictureCuts::now = {};
		PictureClock::Watch(false);
		guard.reset();
		ladder.reset();
		last = -1.0f;
	}

	void Read() {
		sinceRead = 0.0f;
		if (!guard) return;
		const bool on = Looks::SettingOn("KardashevFxGuard", true);
		guard->SetEnabled(on && (!cutter || marksOnly));
		if (cutter) {
			const bool cutting = marksOnly ? Looks::SettingOn(MARKS_KEY, G::AUTO_MARKS_DEFAULT) && Looks::SettingOn("KardashevFxDecals", true) : on;
			PictureClock::Watch(cutting);
			if (cutter->SetOn(cutting)) LOG("[AUTOCUT] switched off: everything back");
		}
		const bool limiting = guard->Limiting();
		if (!told || *told != limiting) {
			told = limiting;
			SESSION.set(STATE_KEY, limiting ? "1" : "0");
			LOG("[FXGUARD] %s (average %.1f fps; flip %d at %.1f s)", limiting ? "limiting" : "clear",
				guard->Average().value_or(0.0f), guard->Changes(), guard->Clock());
		}
		overlay.Apply(Looks::SettingOn("KardashevFxDecals", true), limiting, SESSION, !(marksOnly && cutter && cutter->On()));
	}

	std::unique_ptr<G::Guard> guard;
	std::unique_ptr<G::Ladder> ladder;
	std::unique_ptr<Core::AutoCut::Controller> cutter;

private:
	void Cut(float dt) {
		namespace A = Core::AutoCut;
		const A::Picture p = PictureClock::Take();
		if (cutter->Frame(p)) Say("change");
		PictureCuts::now = A::Toward(PictureCuts::now, cutter->On() ? marksOnly ? A::MarksAt(cutter->Level()) : A::At(cutter->Level()) : A::Cuts{}, dt);
	}
	void Say(const char* why) const {
		const auto& f = cutter->Last();
		LOG("[AUTOCUT] %s: level %d (%s), %.1f fps, simulation %.2f, card %.2f%s, hold %.0f s", why, cutter->Level(),
			marksOnly ? Core::AutoCut::MarksName(cutter->Level()) : Core::AutoCut::Name(cutter->Level()), f.rate, f.sim, f.gpu, f.extra ? " with extra pictures" : "", cutter->Hold());
	}
	static void Store(const std::string& command) {   // "shadows <on> [<size>]", "water <mode>" as settings
		const size_t space = command.find(' ');
		const std::string rest = command.substr(space + 1);
		const size_t next = rest.find(' ');
		configHandler->SetString("Shadows", rest.substr(0, next));
		if (next != std::string::npos) configHandler->SetString("ShadowMapSize", rest.substr(next + 1));
	}

	void Begin() {
		SDL_DisplayMode mode;
		float hz = 0.0f;
		if (globalRendering->GetWindow() != nullptr && SDL_GetWindowDisplayMode(globalRendering->GetWindow(), &mode) == 0)
			hz = static_cast<float>(mode.refresh_rate);
		G::GuardConfig cfg = G::ForDisplay({}, configHandler->GetIntSafe("VSync", 1) != 0, hz);
		if (!configHandler->GetBool("KT1GuardSteady")) cfg.Unsteady();
		guard = std::make_unique<G::Guard>(cfg);
		if (const auto forced = OptionNumber("fxopt_force")) guard->Force(forced);
		test = Option("fxopt_test") == "1";
		told.reset();
		LOG("[FXGUARD] threshold %.1f, resume %.1f fps, back after %.0f s", cfg.threshold, cfg.resume, cfg.calm);
		if (Option("perf_fps") != "1") {   // a measurement keeps the settings it measures
			if (G::Ladder::Recover(KEPT)) LOG("[GFXLADDER] restored the settings an earlier run had stepped down");
			if (configHandler->GetBool("KT1AutoCut")) {
				cutter = std::make_unique<Core::AutoCut::Controller>();
				LOG("[AUTOCUT] ready");
			}
		}
		marksOnly = !cutter && (Option("perf_fps") != "1" || Option("perf_marks") == "1");   // perf_marks: this step is what is measured
		if (marksOnly) {
			cutter = std::make_unique<Core::AutoCut::Controller>(Core::AutoCut::MarksConfig());
			LOG("[AUTOCUT] ready, ground marks only");
		}
		if (Option("perf_fps") != "1" && (!cutter || marksOnly)) {
			G::LadderConfig steps;
			steps.threshold = cfg.threshold;
			steps.seconds = OptionNumber("ladder_seconds").value_or(steps.seconds);
			ladder = std::make_unique<G::Ladder>(steps);
		}
		Read();
	}

	G::Overlay overlay;
	std::optional<bool> told;
	float last = -1.0f, sinceRead = 0.0f, sinceLog = 0.0f;
	bool test = false, marksOnly = false;
};

FxGuardRule* Self() {
	auto* r = static_cast<FxGuardRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->guard && r->Active() ? r : nullptr;
}

} // namespace

bool Running() { return Self() != nullptr; }
bool Limiting() { const auto* r = Self(); return r != nullptr && r->guard->Limiting(); }
std::optional<float> Average() { const auto* r = Self(); return r == nullptr ? std::nullopt : r->guard->Average(); }
void Force(std::optional<float> average) {
	if (auto* r = Self()) {
		r->guard->Force(average);
		r->Read();
	}
}
void Refresh() { if (auto* r = Self()) r->Read(); }
std::vector<std::string> Steps() {
	const auto* r = Self();
	return r != nullptr && r->ladder ? r->ladder->Taken() : std::vector<std::string>();
}
std::string Suggest() { return G::LowerPreset(Get("KardashevGfxPreset")); }

} // namespace FxGuard

using FxGuardSystem = FxGuard::FxGuardRule;
KT1_REGISTER_SYSTEM(FxGuard, 6405, FxGuardSystem)

} // namespace KT1
