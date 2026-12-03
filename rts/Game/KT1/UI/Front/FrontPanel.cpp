/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontPanel.h"
#include "FrontLua.h"

#include "Game/KT1/UI/SoundManager/Sounds.h"
#include "Rml/Backends/RmlUi_Backend.h"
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
void FrontPanel::AskOutside() const {
	lua_pushnil(L);
	lua_setfield(L, 1, "frontOutside");
	lua_pushboolean(L, true);
	lua_setfield(L, 1, "frontAsk");
}
bool FrontPanel::GivenOutside() {
	lua_getfield(L, 1, "frontOutside");
	const bool given = lua_istable(L, -1);
	if (given) host->outside = ReadLua(L, -1);
	lua_pop(L, 1);
	return given;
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
			} else if (!Own(ask)) {
				std::vector<HudKit::Value> args;
				for (const auto& a: ask.args) args.push_back(ToKit(a));
				Call(("WG.frontDo." + ask.what).c_str(), args);
			}
		}
	}
	if (save) Call("WG.hud.SaveProfile");
}

} // namespace KT1::Front
