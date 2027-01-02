/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Player profiles: each keeps its own settings. A player picks one, makes one or removes one; picking reloads the menu.

#include "FrontScreens.h"

#include "Game/KT1/UI/HudHost/HudProfile.h"

namespace KT1::Front {
namespace {

namespace F = Core::Front;

constexpr float WHY = 6.0f;   // DESIGN (2026-12-11): seconds the toast stays; KT1 lint: allow frame-literal seconds

class Profiles final: public Screen {
public:
	explicit Profiles(Host& h): host(h), th(h) {}

	void Enter() override {
		th.rerender = [this] { Render(); };
		th.Reset();
		Render();
	}
	void Update(float) override { th.Update(); }
	bool Key(int key, bool shift) override { return th.Key(key, shift); }

private:
	void Render() {
		th.Begin();
		const auto active = HudProfile::Active();
		std::vector<std::string> names{std::string()};
		for (auto& n: HudProfile::Names()) names.push_back(std::move(n));
		std::string t = "<div class=\"th-screen th\" id=\"pf-root\"><div class=\"fe-page narrow\"><div class=\"fe-title\">" + TE("profiles.title")
			+ "</div><div class=\"fe-sub\">" + TE("profiles.help") + "</div><div class=\"dlg-list\">";
		for (size_t i = 0; i < names.size(); ++i) {
			const auto& name = names[i];
			const bool own = name == active;
			const std::string use = "pf-use-" + std::to_string(i), drop = "pf-del-" + std::to_string(i);
			t += "<div class=\"mm-item\"><div class=\"mm-line\">" + Esc(name.empty() ? T("profiles.first") : name) + "</div>"
				+ th.Btn(use, T(own ? "profiles.in_use" : "profiles.use"), own ? "disabled" : "primary");
			if (!own) host.screen.On(use, [this, name] { Switch(name); });
			if (!own && !name.empty()) {
				t += th.Btn(drop, T("profiles.remove"), "");
				host.screen.On(drop, [this, name] { Drop(name); });
			}
			t += "</div>";
		}
		t += "</div><div class=\"fe-foot\">" + th.Btn("pf-new", T("profiles.new"), "cta") + th.Btn("pf-back", T("profiles.back"), "cta primary")
			+ "</div></div>" + Theme::Layer() + "</div>";
		host.screen.On("pf-new", [this] { Ask(); });
		host.screen.On("pf-back", [this] { host.Back(); });
		host.screen.Html(t);
		th.Apply();
	}
	void Ask() {
		Dialog d;
		d.title = T("profiles.new");
		d.html = "<div class=\"fe-dlg-text\">" + T("profiles.name_prompt") + "</div><input id=\"pf-name\" class=\"fe-in\" type=\"text\" maxlength=\"24\" value=\"\"/>";
		d.buttons.push_back({.label = T("profiles.create"), .primary = true, .fn = [this] { Render(); }, .before = [this] {
			auto* e = host.El("pf-name");
			const auto name = F::BuildStamp::Trim(e == nullptr ? std::string() : std::string(e->GetAttribute<Rml::String>("value", "")));
			if (HudProfile::Create(name)) return true;
			host.Toast(T("profiles.bad_name"), WHY);
			return false;
		}});
		d.buttons.push_back({.label = T("dlg.cancel"), .cancel = true});
		host.Open(std::move(d));
		host.TextInput("pf-name", "", [](const std::string&) {});   // ready to type in, as the save and replay dialogs
		auto* input = host.El("pf-name");
		Listen(input, "change", [this](Rml::Event& e) {
			if (!e.GetParameter("linebreak", false)) return;
			host.BlurText();
			host.DialogKey(Key::ENTER);
		});
		if (input != nullptr) input->Focus();
	}
	void Switch(const std::string& name) {
		const auto& catalog = host.data.Catalog();
		if (catalog.maps.empty()) return;
		const auto side = catalog.sides.empty() ? std::string() : catalog.sides.front();
		const auto script = F::MenuScript(catalog.maps.front().name, side, host.Folder(), host.ConfigFile(), Facts::MenuScript());
		if (!HudProfile::Use(name)) {
			host.Toast(T("profiles.switch_failed"), WHY);
			return;
		}
		host.Restart("menu", "app.returning", script);
	}
	void Drop(const std::string& name) {
		host.Confirm(T("profiles.remove"), T("profiles.remove_confirm", One(name)), T("profiles.remove"), [this, name] {
			if (!HudProfile::Remove(name)) host.Toast(T("profiles.not_removed"), WHY);
			Render();
		});
	}

	Host& host;
	Theme th;
};

} // namespace

std::unique_ptr<Screen> MakeProfiles(Host& host) { return std::make_unique<Profiles>(host); }

} // namespace KT1::Front
