/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The first run (code/LuaUI/frontend/screens/firstrun.lua, Q28): the licences, this computer, the keys, the tutorial's offer.
// The result is remembered in the profile; Options runs it again from its second page.

#include "FrontScreens.h"
#include "FrontVideo.h"
#include "OptionRows.h"

#include "Rendering/GlobalRendering.h"
#include "Rendering/GlobalRenderingInfo.h"
#include "System/FileSystem/VFSModes.h"

#include <cmath>

namespace KT1::Front {
namespace {

namespace F = Core::Front;

constexpr int FLOW = 1;                       // a page old profiles should see once raises it
constexpr const char* PAGES[] = {"licence", "hardware", "keys", "tutorial"};
enum Page { LICENCE = 1, HARDWARE, KEYS, TUTORIAL };
constexpr const char* PRESETS[] = {"Low", "Medium", "High", "Ultra", "Keep"};
constexpr const char* MODES[] = {"Windowed", "Borderless", "Fullscreen"};
constexpr const char* KEYSETS[] = {"Standard", "Keep my current keys"};   // as the profile keeps them
constexpr int SCALES[] = {75, 100, 125, 150, 175, 200};                  // DESIGN (2026-10-26): percent
constexpr int PERCENT = 100, NAME_LENGTH = 24, MOST_MEGABYTES = 262144, KILO = 1024;   // DESIGN: no consumer card has 256 GB
const std::string LIST = "<div class=\"dlg-list\" style=\"height: 230dp;\">";

template<typename T, size_t N, typename V> V Stepped(const T (&list)[N], const V& now, int by) {
	int at = 0;
	for (int i = 0; i < static_cast<int>(N); ++i) if (V(list[i]) == now) at = i;
	return V(list[std::clamp(at + by, 0, static_cast<int>(N) - 1)]);
}
std::string StepperRow(const std::string& id, const std::string& label, const std::string& value) {
	return "<div class=\"fe-row\"><div class=\"fe-label\">" + Esc(label) + "</div><div class=\"obtn-s\" id=\"" + id + "-dn\">&lt;</div><div class=\"fe-value\">"
		+ Esc(value) + "</div><div class=\"obtn-s\" id=\"" + id + "-up\">&gt;</div></div>";
}
std::string NoteRow(const std::string& label, const char* id, const std::string& value) {
	return "<div class=\"fe-row\"><div class=\"fe-label\">" + Esc(label) + "</div><div class=\"fe-note\" style=\"padding-top: 6dp;\" id=\"" + id + "\">" + Esc(value) + "</div></div>";
}
std::string Title(const char* key, int page) {
	std::string word = PAGES[page - 1];
	return "<div class=\"fe-page narrow\"><div class=\"fe-title\">" + TE(key) + "</div><div class=\"fe-sub\">" + TE("firstrun.step", {{"1", std::to_string(page)},
		{"2", std::to_string(std::size(PAGES))}, {"3", T("firstrun." + word)}}) + "</div>";
}

class LicenceView;
class FirstRun final: public Screen {
	friend class LicenceView;
public:
	explicit FirstRun(Host& h): host(h) {}

	void Enter() override {
		hw = Video::Hardware();
		advice = F::Presets::Recommend(hw);
		preset = Shown(advice.preset);
		mode = "Borderless";
		options = VideoRows(host);
		for (const auto& r: options) if (r.id == "v_display") mode = r.get().Str();
		const auto& hud = host.outside.At(Value("scale"));
		scale = static_cast<int>((hud.IsNil() ? 1.0f : hud.n) * PERCENT + 0.5f);   // DESIGN: to the nearest
		const auto& stored = host.Recall("playerName");
		name = stored.IsNil() ? "" : stored.Text();
		keys = KEYSETS[0];
		page = std::exchange(host.firstRunPage, 0);
		if (page == 0) page = host.Recall("firstRun").At(Value("licence")).Str() == "accepted" ? HARDWARE : LICENCE;
		Render();
	}
	// Esc never leaves: Skip setup or Decline does
	bool Key(int key, bool) override {
		if (key == Key::ENTER) {
			static constexpr const char* NEXT[] = {"fr-accept", "fr-next", "fr-next", "fr-tut"};
			if (auto* e = host.El(NEXT[page - 1])) e->Click();
		}
		return key == Key::ENTER || key == Key::ESC;
	}
	std::vector<Value> Call(const std::string& access, const std::vector<Value>&) override {
		if (access == "Done") return {Value(FirstRunDone(host))};
		if (access == "Rerun") {
			host.firstRunPage = HARDWARE;
			host.Go("firstrun");
		}
		if (access == "State") {
			Value st = Value::Table();
			st.Set(Value("preset"), Value(preset));
			st.Set(Value("rec"), Value(Shown(advice.preset)));
			st.Set(Value("mode"), Value(mode));
			st.Set(Value("scale"), Value(scale));
			st.Set(Value("name"), Value(name));
			st.Set(Value("keys"), Value(keys));
			return {st, Value(page)};
		}
		return {};
	}

private:
	static std::string Shown(std::string id) {
		id[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(id[0])));
		return id;
	}
	static std::string PresetText(const std::string& id) { return T("firstrun.preset." + F::Lower(id)); }
	void Record(const char* key, const Value& value) {
		Value r = host.Recall("firstRun");
		if (!r.IsTable()) r = Value::Table();
		r.Set(Value("version"), Value(FLOW));
		r.Set(Value(key), value);
		host.Remember("firstRun", r);
	}
	void Finish(const std::string& how) {
		Record("finished", Value(true));
		Record("how", Value(how));
		Record("preset", Value(preset));
		Record("keys", Value(keys));
		host.Remember("firstRunDone", Value(true));   // the older flag
		host.Echo("first run finished: " + how);
	}
	void ApplyChoices() {
		if (preset != "Keep") Video::Presets().Apply(preset, hw);
		for (const auto& r: options) if (r.id == "v_display") r.set(Value(mode));
		host.Ask("option", {Value("uiscale"), Value(scale)});
		std::string clean;
		for (const char c: name) if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-') clean += c;
		clean = clean.substr(0, NAME_LENGTH);
		if (!clean.empty()) host.Remember("playerName", Value(clean));
		if (keys == KEYSETS[0]) host.Ask("resetkeys");
	}
	void Go(int to) {
		page = to;
		Render();
		if (page == TUTORIAL) AskLook(host);   // before the first match, which may be the tutorial
	}
	void SkipAll() {
		Finish("skipped");
		host.Remember("tutorialOffered", Value("later"));   // the menu keeps its Tutorial button
		host.Back();
	}

	static std::string Licence(const char* title, const std::string& file) {
		std::optional<std::string> text;
		for (const char* modes: {SPRING_VFS_ZIP, SPRING_VFS_RAW_FIRST}) if (!text || text->empty()) text = Facts::Read(file, modes);
		return Block(title, text && !text->empty() ? *text : T("firstrun.missing"));
	}
	static std::string Block(const char* title, const std::string& text) {
		std::string body;
		for (const char c: Esc(text)) {
			if (c == '\n') body += "<br/>";
			else if (c != '\r') body += c;
		}
		return "<div class=\"fe-head\">" + TE(title) + "</div><div class=\"fe-note\" style=\"padding: 2dp 8dp; color: #e8ecf0;\">" + body + "</div>";
	}
	std::string LicencePage() {
		host.screen.On("fr-accept", [this] {
			Record("licence", Value("accepted"));
			Go(HARDWARE);
		});
		host.screen.On("fr-decline", [this] {
			Record("licence", Value("declined"));
			host.Echo("licence declined: quitting");
			Video::Command("quitforce");
		});
		return Title("firstrun.title", LICENCE) + "<div class=\"fe-note\">" + TE("firstrun.licence_intro") + "</div><div class=\"dlg-list\" id=\"fr-licence\" style=\"height: 230dp;\">"
			+ Block("firstrun.block.eula", T("firstrun.eula")) + Licence("firstrun.block.license", "LICENSE") + Licence("firstrun.block.assets", "ASSETS-LICENSE")
			+ Licence("firstrun.block.notice", "NOTICE") + "</div><div class=\"fe-foot\">" + Button("fr-accept", T("firstrun.accept"), "primary")
			+ Button("fr-decline", T("firstrun.decline"), "left") + "</div></div>";
	}
	std::string Why() const {
		std::string why;
		for (const auto& r: advice.reasons) {
			Args args;
			for (size_t i = 0; i < r.args.size(); ++i) args[std::to_string(i + 1)] = std::to_string(r.args[i]);
			why += (why.empty() ? "" : ", ") + T("firstrun.reason." + r.code, args);
		}
		return T("firstrun.recommended_reasons", Two(PresetText(Shown(advice.preset)), why));
	}
	static std::string Gpu() {
		const auto name = globalRenderingInfo.gpuName == nullptr ? T("firstrun.unknown") : std::string(globalRenderingInfo.gpuName);
		int mb = globalRenderingInfo.gpuMemorySize.x;
		while (mb > MOST_MEGABYTES) mb /= KILO;    // some drivers report kilobytes
		return mb > 0 ? T("firstrun.gpu_vram", Two(name, std::to_string(mb))) : name;
	}
	void Arrows(const std::string& id, std::function<void(int)> step) {
		for (const int by: {-1, 1}) host.screen.On(id + (by < 0 ? "-dn" : "-up"), [this, step, by] {
			step(by);
			Render();
		});
	}
	std::string MiddleFoot(int back) {
		host.screen.On("fr-next", [this, back] { Go(back + 2); });   // DESIGN: this page is between them
		host.screen.On("fr-back", [this, back] { Go(back); });
		host.screen.On("fr-skip", [this] { SkipAll(); });
		return "<div class=\"fe-foot\">" + Button("fr-next", T("firstrun.next"), "primary") + Button("fr-skip", T("firstrun.skip")) + Button("fr-back", T("firstrun.back"), "left")
			+ "</div></div>";
	}
	std::string HardwarePage() {
		Arrows("fr-preset", [this](int by) { preset = Stepped(PRESETS, preset, by); });
		Arrows("fr-mode", [this](int by) { mode = Stepped(MODES, mode, by); });
		Arrows("fr-scale", [this](int by) { scale = Stepped(SCALES, scale, by); });
		const auto shown = preset == Shown(advice.preset) ? T("firstrun.preset_recommended", One(PresetText(preset))) : PresetText(preset);
		return Title("firstrun.hardware", HARDWARE) + LIST + NoteRow(T("firstrun.gpu"), "fr-gpu", Gpu())
			+ NoteRow(T("firstrun.screen"), "fr-res", std::to_string(globalRendering->screenSizeX) + "x" + std::to_string(globalRendering->screenSizeY))
			+ "<div class=\"fe-note\" id=\"fr-why\">" + Esc(Why()) + "</div>" + StepperRow("fr-preset", T("firstrun.quality"), shown)
			+ StepperRow("fr-mode", T("firstrun.display"), T("firstrun.mode." + F::Lower(mode))) + StepperRow("fr-scale", T("firstrun.scale"), std::to_string(scale) + "%")
			+ "<div class=\"fe-row\"><div class=\"fe-label\">" + TE("firstrun.profile")
			+ "</div><input id=\"fr-name\" class=\"fe-in\" type=\"text\" maxlength=\"24\" value=\"\"/></div></div><div class=\"fe-note\">" + TE("firstrun.redo") + "</div>"
			+ MiddleFoot(LICENCE);
	}
	std::string KeysPage() {
		Arrows("fr-keys", [this](int by) { keys = Stepped(KEYSETS, keys, by); });
		return Title("firstrun.keys", KEYS) + LIST + StepperRow("fr-keys", T("firstrun.key_preset"), T(keys == KEYSETS[0] ? "firstrun.keyset.standard" : "firstrun.keyset.keep"))
			+ "<div class=\"fe-note\">" + TE("firstrun.keys_note") + "</div></div>" + MiddleFoot(HARDWARE);
	}
	std::string TutorialPage() {
		host.screen.On("fr-tut", [this] {
			ApplyChoices();
			Finish("tutorial");
			StartTutorial(host);
		});
		host.screen.On("fr-done", [this] {
			ApplyChoices();
			Finish("menu");
			host.Remember("tutorialOffered", Value("later"));
			host.Back();
		});
		host.screen.On("fr-back", [this] { Go(KEYS); });
		return Title("firstrun.tutorial", TUTORIAL) + LIST + "<div class=\"fe-note\" style=\"padding: 8dp; color: #e8ecf0;\">" + TE("firstrun.tutorial_offer")
			+ "</div></div><div class=\"fe-foot\">" + Button("fr-tut", T("firstrun.tutorial_start"), "primary") + Button("fr-done", T("firstrun.tutorial_skip"))
			+ Button("fr-back", T("firstrun.back"), "left") + "</div></div>";
	}
	void Render() {
		host.screen.Html(page == LICENCE ? LicencePage() : page == HARDWARE ? HardwarePage() : page == KEYS ? KeysPage() : TutorialPage());
		if (page == HARDWARE) host.TextInput("fr-name", name, [this](const std::string& text) { name = text; });
	}

	Host& host;
	F::Hardware hw;
	F::Recommendation advice;
	std::vector<OptionRow> options;
	std::string preset, mode, name, keys;
	int scale = PERCENT, page = LICENCE;
};

// the licences again, reopened from the main menu (26-023, 26-024): the same blocks as the first run's first page
class LicenceView final: public Screen {
public:
	explicit LicenceView(Host& h): host(h) {}
	void Enter() override {
		host.screen.On("lic-back", [this] { host.Back(); });
		host.screen.Html("<div class=\"th-screen th\" id=\"lic-root\"><div class=\"fe-page narrow\"><div class=\"fe-title\">" + TE("licence.title")
			+ "</div><div class=\"dlg-list\" id=\"lic-text\" style=\"height: 300dp;\">" + FirstRun::Block("firstrun.block.eula", T("firstrun.eula"))
			+ FirstRun::Licence("firstrun.block.license", "LICENSE") + FirstRun::Licence("firstrun.block.assets", "ASSETS-LICENSE")
			+ FirstRun::Licence("firstrun.block.notice", "NOTICE") + "</div><div class=\"fe-foot\">" + Button("lic-back", T("licence.back"), "primary") + "</div></div></div>");
	}
	bool Key(int key, bool) override {
		if (key != Key::ENTER) return false;
		host.Back();
		return true;
	}

private:
	Host& host;
};

} // namespace

bool FirstRunDone(const Host& host) {
	const Value& r = host.Recall("firstRun");
	return r.IsTable() && r.At(Value("licence")).Str() == "accepted" && r.At(Value("version")).Int(0) >= FLOW && r.At(Value("finished")) == Value(true);
}

std::unique_ptr<Screen> MakeFirstRun(Host& host) { return std::make_unique<FirstRun>(host); }
std::unique_ptr<Screen> MakeLicence(Host& host) { return std::make_unique<LicenceView>(host); }

} // namespace KT1::Front
