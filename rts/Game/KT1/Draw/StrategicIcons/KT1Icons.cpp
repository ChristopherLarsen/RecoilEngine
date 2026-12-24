/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: Icons (version 1). Past the switch every unit the viewer may see is one icon, and below it a radar
// contact is, drawn in creation order by one instanced call.
//
// Replaces:   the drawing of LuaUI/Widgets/icon_lex.lua. Its clicks (box, drag and double-click selection) stay in Lua
//             over Spring.KT1.Icons.HitAt and Rects until INPUT moves. Stand-down (game side): KT1.StandDown.
// Switch:     mod option kt1_icons = 0 (default) / 1 / check, family kt1_fam_unitdraw. Unsynced: draw only.
// Config:     data/kt1/icons.json (Core/IconLexicon/IconConfig.h has the keys, defaults and labels)
// Reads:      DrawView and FrameFacts; Alt from the keyboard (not in the facts); the far view's state (forces icons)
// Writes:     every def's engine icon type becomes a transparent one while it draws (DrawWrites); not given back when
//             it is switched off in a run
// Draws:      ScreenEffects, before the Lua DrawScreenEffects: premultiplied, view pixels
// Not here:   the mask_models and rotate switches of the config (both off in the design) do nothing natively
// Check:      the GPU buffer is read back each frame and the differing instances counted
// Timer:      KT1::Icons
// Doc:        game-build docs/engine/rules/iconlexicon.md

#include <memory>

#include "IconPainter.h"
#include "Game/KT1/Host/AsyncView.h"
#include "IconRuntime.h"
#include "IconsBridge.h"

#include "Game/CameraHandler.h"
#include "Game/Camera/CameraController.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace IL = Core::IconLexicon;

constexpr const char* NAME = "Icons";
// The pointer hits an icon by this set (TraceRay, DS-000020), so an engine without a window keeps it too and only paints nothing.
// Switched off there, each unit had the stock icon's far larger circle, and a click landed on its neighbour.
#ifdef HEADLESS
constexpr bool PAINTS = false;
#else
constexpr bool PAINTS = true;
#endif

class IconsRule : public Rule, public DrawSystem {
public:
	// the last two: on by default (no), honours the check-mode contract (yes)
	IconsRule() : Rule({NAME, 1, false, "LuaUI/Widgets/icon_lex.lua", false, true}) {}
	~IconsRule() override { Icons::SetCurrent(nullptr); }

	// Rule
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void ConfigReloaded() override {
		AsyncView::InvalidateIcons();
		if (runtime == nullptr) return;
		runtime->Init(config);
		painter.Kill();
		failed = false;
	}

	void Start() override {
		runtime = std::make_unique<Icons::Runtime>();
		runtime->Init(config);
		Icons::SetCurrent(runtime.get());
		using Kind = DrawFeed::Kind;
		DrawFeed::Mask kinds = 0;
		for (const Kind kind: {Kind::UnitCreated, Kind::UnitFinished, Kind::UnitDestroyed, Kind::UnitRemoved,
		                       Kind::UnitEnteredLos, Kind::UnitLeftLos, Kind::UnitEnteredRadar, Kind::UnitLeftRadar,
		                       Kind::UnitTaken, Kind::UnitGiven, Kind::UnitCloaked, Kind::UnitDecloaked,
		                       Kind::UnitDamaged, Kind::PlayerChanged})
			kinds |= DrawFeed::Bit(kind);
		DrawFeed::Listen(kinds, [this](const DrawFeed::Event& e) { runtime->OnEvent(e, Enabled()); });
		DrawPhases::Add(this);
		LOG("[KT1] %s: %i unit defs, %i atlas icons", NAME, static_cast<int>(runtime->classes.size()) - 1,
		    static_cast<int>(config.atlas.icons.size()));
	}

	void PushLua(lua_State* L) override { PushIconsBridge(L); }

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::ScreenEffects); }
	int Order() const override { return 0; }
	bool Active() const override { return Enabled(); }

	void Resumed() override {
		IL::IconMarkAll(runtime->state);
		painter.MarkAll();
	}

	void Draw(const DrawContext& ctx) override {
		Icons::Runtime& r = *runtime;
		if (r.paused || (r.options.hidden && r.options.iconsHideWithUi) || (PAINTS && !InitGL())) return;
		if (camHandler != nullptr && camHandler->GetCurrentController().SupComIconsHidden()) return;   // PARITY (icons I-12)
		r.SwapEngineIcons();
		r.Update(ctx);
		if (!PAINTS) return r.state.dirty.clear();
		const auto* poses = AsyncView::BeginIcons(r.state, config);
		painter.Sync(r.state, poses);
		painter.Draw(ctx.facts, SwitchMode() == Mode::Check);
		if (poses) AsyncView::EndIcons();
	}

	void Kill() override {
		if (SwitchMode() == Mode::Check && painter.Stats().draws > 0)
			LOG("[KT1] %s: %i draws, %i GPU differences", NAME, painter.Stats().draws, painter.Stats().differences);
		painter.Kill();
		failed = false;
	}

private:
	// built at the first draw; a failure is logged once, and then nothing is drawn and no engine icon is swapped
	bool InitGL() {
		if (painter.Valid()) return true;
		if (failed) return false;
		failed = !painter.Init(config);
		runtime->failed = failed;
		runtime->why = painter.Why();
		if (failed) LOG_L(L_WARNING, "[KT1] %s off: %s", NAME, painter.Why().c_str());
		return !failed;
	}

	IL::IconConfig config;
	std::unique_ptr<Icons::Runtime> runtime;
	Icons::IconPainter painter;
	bool failed = false;
};

} // namespace

KT1_REGISTER_SYSTEM(Icons, 6420, IconsRule)   // after Zoom (6400): its detail factor

} // namespace KT1
