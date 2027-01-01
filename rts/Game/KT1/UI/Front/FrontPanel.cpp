/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontPanel.h"
#include "Game/KT1/Core/HudHost/HudLook.h"
#include "FrontLua.h"
#include "Game/KT1/UI/HudHost/SaveState.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Front/InMatchAsks.h"
#include "Game/KT1/Draw/GroundShade/GroundShadeSystem.h"
#include "Game/KT1/Draw/GroundShade/ShadeRules.h"
#include "Game/KT1/Draw/ViewSettings/ZoomBridge.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/UI/Input/InputActions.h"
#include "Game/GlobalUnsynced.h"

#include "Game/KT1/UI/HudHost/HudCoreState.h"
#include "Game/KT1/UI/SoundManager/Sounds.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1::Front {
namespace {

HudKit::Value ToKit(const Value& v) {
	switch (v.kind) {
		case Value::Kind::Bool: return v.b;
		case Value::Kind::Number: return v.n;
		case Value::Kind::String: return v.s;
		default: return std::monostate{};
	}
}

// the buttons' sounds, as in the HUD's own document (KT1SoundManager.cpp); silent while the sound manager is off
class ButtonSounds final: public Rml::EventListener {
public:
	void ProcessEvent(Rml::Event& event) override {
		auto* sounds = Sounds::Current();
		if (sounds == nullptr) return;
		const auto* e = event.GetTargetElement();
		if (event == "click") {
			for (int up = 0; e != nullptr && up < DEPTH; ++up, e = e->GetParentNode()) {
				if (!Audio::Rules::ButtonClass(e->GetClassNames())) continue;
				sounds->Play("ui_click", {}, {});
				return;
			}
		} else if (e != nullptr && Audio::Rules::ButtonClass(e->GetClassNames()) && e->GetClassNames().find("hit") == std::string::npos) sounds->Play("ui_hover", {}, {});
	}
	void OnDetach(Rml::Element*) override { delete this; }

private:
	static constexpr int DEPTH = 3;   // DESIGN: the target and two around it
};

} // namespace

bool FrontPanel::Open(const char* file, const HostIds& ids) {
	auto* context = RmlGui::GetContext("hud");
	auto* opened = context == nullptr ? nullptr : context->LoadDocument(file);
	if (opened == nullptr) return false;
	document = opened->GetObserverPtr();
	opened->AddEventListener("click", new ButtonSounds, true);       // before a screen's handler draws the button anew
	opened->AddEventListener("mouseover", new ButtonSounds, true);
	opened->Show();
	opened->PushToBack();            // the HUD opened its document first; its own dialogs stay above, as they were
	host = std::make_unique<Host>(ids);
	return host->Attach();
}
void FrontPanel::ClearPanes() {
	if (!host) return;
	host->screen.Clear();
	host->box.Clear();
}
void FrontPanel::CloseDocument() {
	if (auto* d = static_cast<Rml::ElementDocument*>(document.get())) d->Close();
	document.reset();
	host.reset();
}

Value FrontPanel::ReadProfile() const {
	lua_getfield(L, 1, "profile");
	Value out = Value::Table();
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "fe");
		if (lua_istable(L, -1)) out = ReadLua(L, -1);
		lua_pop(L, 1);
	}
	if (lua_istable(L, -1)) {              // the look is the HUD's own setting, beside the front end's part
		lua_getfield(L, -1, Core::HudHost::LOOK_KEY);
		if (lua_type(L, -1) == LUA_TSTRING) out.Set(Value(Core::HudHost::LOOK_KEY), ReadLua(L, -1));
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return out;
}
void FrontPanel::WriteProfile(const Value& key, const Value& value) const {
	lua_getfield(L, 1, "profile");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "fe");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, -3, "fe");     // DESIGN: the profile is under the table and its copy
		}
		Front::PushLua(L, key);
		Front::PushLua(L, value);
		lua_rawset(L, -3);                 // DESIGN: the table is under them
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}
// the rows of WG.hudOptions (the HUD's, the sound's); what they say now is in the HUD's profile, the diagnostics' in Now
void FrontPanel::LoadOutside() {
	const int top = lua_gettop(L);
	HudCore::PushWg(L, {"hudOptions", "Schema"});
	const Value schema = lua_istable(L, -1) ? ReadLua(L, -1) : Value::Table();
	HudCore::PushWg(L, {"hudOptions", "Now"});
	const Value session = lua_istable(L, -1) ? ReadLua(L, -1) : Value::Table();
	lua_getfield(L, 1, "profile");
	const int profile = lua_gettop(L);
	Value hud = Value::Table(), sound = Value::Table();
	int huds = 0, sounds = 0;
	for (int i = 1;; ++i) {
		Value row = schema.At(Value(i));
		if (!row.IsTable()) break;
		const auto id = row.At("id").Str(), tab = row.At("tab").Str();
		const bool own = tab == "Gameplay" || tab == "Interface" || tab == "Accessibility", live = row.At("session").Truthy();   // i18n: tab ids
		if (!own && !live && tab != "Sound") continue;
		Value now = live ? session.At(id) : Value();
		if (!live && lua_istable(L, profile)) {
			lua_getfield(L, profile, Core::HudHost::OptionKey(id.c_str()));
			now = ReadLua(L, -1);
			lua_pop(L, 1);
		}
		if (id == "uiscale" && now.IsNil()) now = Value::Float(Scale() * 100.0f);
		row.Set("now", now.IsNil() ? row.At("default") : now);
		if (own || live) hud.Set(++huds, std::move(row));
		else sound.Set(++sounds, std::move(row));
	}
	HudCore::PushWg(L, {"cameraOptions", "schema"});   // UI-T18: the camera's rows, kept in the HUD's profile like the others
	const Value camera = lua_istable(L, -1) ? ReadLua(L, -1) : Value::Table();
	for (int i = 1;; ++i) {
		Value row = camera.At(Value(i));
		if (!row.IsTable()) break;
		lua_getfield(L, profile, row.At("id").Str().c_str());
		const Value now = lua_istable(L, profile) ? ReadLua(L, -1) : Value();
		lua_pop(L, 1);
		row.Set("now", now.IsNil() ? row.At("default") : now);
		hud.Set(++huds, std::move(row));
	}
	lua_settop(L, top);
	host->outside = Value::Table();
	host->outside.Set("hud", std::move(hud));
	host->outside.Set("sound", std::move(sound));
	host->outside.Set("scale", Value::Float(Scale()));
}
bool FrontPanel::Session(const std::string& id) const {
	for (int i = 1;; ++i) {
		const auto& row = host->outside.At("hud").At(Value(i));
		if (!row.IsTable()) return false;
		if (row.At("id").Str() == id) return row.At("session").Truthy();
	}
}
void FrontPanel::Option(const std::string& id, const Value& value) {
	const auto v = ToKit(value);
	if (Session(id)) return Call("WG.hudDiag.Set", {HudKit::Value(id), v});
	if (id == "uiscale") return Call("WG.hud.SetScale", {v});
	SetProfile(Core::HudHost::OptionKey(id.c_str()), v);
	if (id == Core::HudHost::LOOK_KEY) host->profile.Set(Value(id), value);   // the menu follows at its next page
	if (id == "iconscale") Command("iconscaleui " + HudKit::Number(value.n, "%.2f"));
}
// the asks a running match sends: native calls only (zero Lua in a match)
bool FrontPanel::RunInMatch(const Front::Ask& ask) {
	namespace C = Core::Front;
	const auto arg = ask.args.empty() ? Value() : ask.args[0];
	switch (C::InMatchAsk(ask.what)) {
		case C::InMatch::GroundShade:
			if (auto* s = GroundShade::System::Running()) s->SetLevel(C::ShadeLevelOf(arg.n, GroundShade::LEVEL_MAX));
			return true;
		case C::InMatch::ShadowDistance: SetShadowDistance(static_cast<float>(arg.n)); return true;
		case C::InMatch::Action:
			// a key map action with no native handler is one a widget registered: that one is still asked
			if (!HudActions::Run(arg.Str())) Call("WG.actions.Run", {ToKit(arg)});
			return true;
		case C::InMatch::ResetKeys: InputActions::ResetKeys(L); return true;
		case C::InMatch::Restart: {
			// Host::Restart sends this only when no launch cover took it; as Spring.Restart, the arguments are ignored
			gameSetup->reloadScript = ask.args.size() > C::RESTART_SCRIPT ? ask.args[C::RESTART_SCRIPT].Str() : std::string();
			gu->globalReload = true;
			return true;
		}
		case C::InMatch::None: return false;
	}
	return false;
}
bool FrontPanel::Run(const Front::Ask& ask) {
	const auto arg = ask.args.empty() ? Value() : ask.args[0];
	if (ask.what == "option") Option(arg.Str(), ask.args[1]);
	else if (ask.what == "optionsdone") {
		Call("WG.hud.SaveProfile");
		Call("WG.hud.emit", {std::string("options")});
	} else if (RunInMatch(ask)) return true;
	else if (ask.what == "save") {
		// Queue in the same native handler as WG.saveState.Save. Keep the engine-only
		// fallback for a session launched without the save-state widget.
		if (!SaveState::Queue(arg.Str())) Command("save " + arg.Str() + " -y");
	} else if (ask.what == "quit") Command("quitforce");
	else if (ask.what == "echo") LOG("[FE] %s", arg.Str().c_str());
	else return false;
	return true;
}
int FrontPanel::Access(Screen* screen) {
	if (screen == nullptr) return 0;
	std::vector<Value> args;
	for (int i = FIRST + 2; i <= lua_gettop(L); ++i) args.push_back(ReadLua(L, i));   // DESIGN: after the screen and the access
	const auto results = screen->Call(ArgString(1), args);
	for (const auto& r: results) Front::PushLua(L, r);
	return static_cast<int>(results.size());
}
void FrontPanel::Drain() {
	if (!host) return;
	bool save = false;
	for (auto asks = host->Take(); !asks.empty(); asks = host->Take()) {
		for (const auto& ask: asks) {
			if (ask.what == "remember") {
				WriteProfile(ask.args[0], ask.args[1]);
				save = true;
			} else if (!Own(ask) && !Run(ask)) {
				std::vector<HudKit::Value> args;
				for (const auto& a: ask.args) args.push_back(ToKit(a));
				Call(("WG.frontDo." + ask.what).c_str(), args);
			}
		}
	}
	if (save) Call("WG.hud.SaveProfile");
}

} // namespace KT1::Front
