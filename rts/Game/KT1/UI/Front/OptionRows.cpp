/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include "OptionRows.h"

#include "FrontVideo.h"
#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/GameVersion.h"
#include "Game/KT1/Core/Common/SettingKeys.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Rendering/GL/FBO.h"

namespace KT1::Front {
namespace {

namespace F = Core::Front;

// a value's text key, or a setting's value
struct Named { float value; const char* text; };
constexpr Named SCALES[] = {{0.0f, "options.scale.off"}, {0.5f, "options.scale.low"}, {1.0f, "options.scale.medium"}, {2.0f, "options.scale.high"}};   // DESIGN (2026-10-27): the scale's steps
constexpr Named SHADOWS[] = {{0.0f, "options.shadows.off"}, {1.0f, "options.shadows.low"}, {2.0f, "options.shadows.medium"}, {3.0f, "options.shadows.high"}};   // the original's four steps
constexpr Named SHOTS[] = {{0.0f, "options.shots.none"}, {1.0f, "options.shots.short"}, {2.0f, "options.shots.full"}};   // DESIGN: the levels
constexpr Named GROUND_SHADE[] = {{0.0f, "options.scale.off"}, {1.0f, "options.scale.low"}, {2.0f, "options.groundshade.full"}};   // DESIGN: the levels
constexpr Named LOD[] = {{30.0f, "options.scale.low"}, {60.0f, "options.scale.medium"}, {120.0f, "options.scale.high"}, {200.0f, "options.scale.extreme"}};   // PARITY: four steps; DESIGN: the engine's GroundDetail values, 200 its top. KT1 lint: allow frame-literal not a frame count
constexpr Named TEXTURES[] = {{1.0f, "options.scale.low"}, {4.0f, "options.scale.medium"}, {16.0f, "options.scale.high"}};   // DESIGN: anisotropy, RND-002 v3 R9
constexpr Named WATER[] = {{0.0f, "options.scale.low"}, {1.0f, "options.scale.medium"}, {4.0f, "options.scale.high"}};   // DESIGN: RND-002 v3 R10: the engine's Water
constexpr Named ZOOM_SWITCH[] = {{100.0f, "options.zoomswitch.normal"}, {50.0f, "options.zoomswitch.half"}, {25.0f, "options.zoomswitch.quarter"}};   // DESIGN: RND-004 v1: percent
using F::Presets;
constexpr int DISTANCE_FROM = 200, DISTANCE_TO = 440, DISTANCE_STEP = 20, DISTANCE = 260;   // DESIGN: RND-002 v4 R8: pack G0-RND shadow_distance_range
constexpr int LOD_DEFAULT = 60, ANISOTROPY = 4, WATER_DEFAULT = 4, ZOOM_DEFAULT = 50;       // DESIGN: the engine's and the game's defaults

std::string Cap(std::string s) {
	if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
	return s;
}
bool Headless() { return SpringVersion::IsHeadless(); }
std::string Size(int w, int h) { return std::to_string(w) + "x" + std::to_string(h); }
std::string ViewText() {
	const auto v = HudKit::ViewSize();
	return Size(static_cast<int>(v.width), static_cast<int>(v.height));
}

template<size_t N> std::function<std::string(const Value&)> Names(const Named (&list)[N], size_t other) {
	return [&list, other](const Value& v) {
		for (const auto& n: list) if (v.n == n.value) return T(n.text);
		return T(list[other].text);
	};
}
template<size_t N> std::vector<Value> Steps(const Named (&list)[N]) {
	std::vector<Value> out;
	for (const auto& n: list) out.push_back(Value::Float(n.value));
	return out;
}
std::vector<Value> Texts(std::initializer_list<const char*> list) {
	std::vector<Value> out;
	for (const char* s: list) out.emplace_back(std::string(s));
	return out;
}
std::vector<Value> Switch() { return {Value(false), Value(true)}; }

OptionRow Row(const char* id, const char* label, std::vector<Value> values, Value def) {
	OptionRow r;
	r.id = id;
	r.tab = "Video";
	r.label = T(label);
	r.values = std::move(values);
	r.def = std::move(def);
	return r;
}
// a setting that works at once; the preset the settings match then is recorded
OptionRow Scale(const char* id, const char* label, const char* key, std::vector<Value> values, float def, std::function<std::string(const Value&)> show) {
	auto r = Row(id, label, std::move(values), Value::Float(def));
	r.show = std::move(show);
	r.get = [key, def] {
		const auto text = Core::SettingKeys::Read([](const std::string& k) { return HudMatch::Config(k.c_str()); }, key);
		return Value::Float(F::SettingNumber(text).value_or(def));
	};
	r.set = [key](const Value& v) { Video::Presets().Set(key, v.Text(), Video::Hardware()); };
	return r;
}
// an engine setting with the command that applies it, if any
OptionRow Engine(const char* id, const char* label, std::vector<Value> values, int def, const char* key, const char* command) {
	auto r = Row(id, label, std::move(values), Value(def));
	r.get = [key, def] { return Value(Video::Int(key, def)); };
	r.set = [key, command](const Value& v) {
		Video::SetInt(key, v.Int(0));
		if (command != nullptr) Video::Command(std::string(command) + " " + v.Text());
	};
	return r;
}

OptionRow PresetRow() {
	auto r = Row("v_preset", "options.video.preset", Texts({"Low", "Medium", "High", "Ultra", "Custom"}), Value(std::string("Custom")));
	r.show = [](const Value& v) { return T("options.preset." + F::Lower(v.Str())); };
	r.get = [] { return Value(Cap(Video::Presets().Current(Video::Hardware()))); };
	r.set = [](const Value& v) { if (v.Str() != "Custom") Video::Presets().Apply(v.Str(), Video::Hardware()); };
	return r;
}
void DisplayRows(Host& host, std::vector<OptionRow>& rows) {
	auto mode = Row("v_display", "options.video.display", Texts({"Windowed", "Borderless", "Fullscreen"}), Value(std::string("Borderless")));
	mode.show = [](const Value& v) { return T("options.mode." + F::Lower(v.Str())); };
	mode.get = [] { return Value(Cap(Video::Window(Video::Displays()).mode)); };
	mode.set = [&host](const Value& v) { ChangeDisplay(host, {.mode = v.Str()}); };
	mode.display = true;
	rows.push_back(std::move(mode));

	const auto displays = Headless() ? F::Displays() : Video::Displays();
	const auto now = Video::Window(displays);
	if (displays.list.size() > 1) {
		std::vector<Value> numbers;
		std::map<int, std::string> sizes;
		for (const auto& d: displays.list) {
			numbers.emplace_back(d.index);
			sizes[d.index] = Size(d.box.w, d.box.h);
		}
		auto monitor = Row("v_monitor", "options.video.monitor", numbers, numbers.front());
		monitor.show = [sizes](const Value& v) {
			const auto s = sizes.find(v.Int(0));
			return s == sizes.end() ? v.Text() : T("options.video.monitor_value", Two(v.Text(), s->second));
		};
		monitor.get = [first = numbers.front()] {
			const int at = Video::Window(Video::Displays()).display;
			return at > 0 ? Value(at) : first;
		};
		monitor.set = [&host](const Value& v) { ChangeDisplay(host, {.mode = {}, .size = {}, .monitor = v.Int(0)}); };
		monitor.display = true;
		rows.push_back(std::move(monitor));
	}
	const auto view = HudKit::ViewSize();
	std::vector<Value> sizes;
	for (const auto& s: displays.Sizes(now.display, {static_cast<int>(view.width), static_cast<int>(view.height)})) sizes.emplace_back(s);
	auto size = Row("v_res", "options.video.resolution", std::move(sizes), Value(std::string("1920x1080")));
	size.get = [] { return Value(ViewText()); };
	size.set = [&host](const Value& v) { ChangeDisplay(host, {.mode = {}, .size = v.Str()}); };
	size.display = true;
	rows.push_back(std::move(size));
#ifndef __APPLE__
	// The renderer uses desktop fullscreen on macOS, where the desktop controls refresh.
	auto refresh = Row("v_refresh", "options.video.refresh", {Value(0)}, Value(0));
	if (refresh.label == "options.video.refresh") refresh.label = "Refresh rate";
	refresh.show = [](const Value& v) -> std::string { return v.Int(0) > 0 ? v.Text() + " Hz" : "Auto"; };
	refresh.get = [] { return Value(Video::Int("FullscreenRefreshRate", 0)); };
	refresh.set = [&host](const Value& v) { ChangeDisplay(host, {.mode = {}, .size = {}, .refresh = v.Int(0)}); };
	refresh.display = true;
	rows.push_back(std::move(refresh));
#endif
}
void EngineRows(std::vector<OptionRow>& rows) {
	auto vsync = Row("v_vsync", "options.video.vsync", Switch(), Value(true));
	vsync.get = [] { return Value(Video::Int("VSync", 1) != 0); };
	vsync.set = [](const Value& v) {
		Video::SetInt("VSync", v.Truthy() ? 1 : 0);
		Video::Command(std::string("vsync ") + (v.Truthy() ? "1" : "0"));
	};
	rows.push_back(std::move(vsync));
#if defined(_WIN32) && !defined(HEADLESS)
	auto motion = Row("v_local_motion", "options.video.local_motion", Switch(), Value(true));
	motion.get = [] { return Value(Video::Int("KT1LocalMotion", 1) != 0); };
	motion.set = [](const Value& v) { Video::SetInt("KT1LocalMotion", v.Truthy() ? 1 : 0); };
	motion.restart = true;
	rows.push_back(std::move(motion));
#endif
	auto shadows = Row("v_shadows", "options.video.shadows", Steps(SHADOWS), Value(2));
	shadows.show = Names(SHADOWS, 0);
	shadows.get = [] { return Value(Presets::ShadowQualityOf(Video::Int("Shadows", 1))); };
	shadows.set = [](const Value& v) { Video::Presets().SetShadows(v.Int(0)); };
	rows.push_back(std::move(shadows));
	std::vector<Value> sizes;   // PARITY: 512 to 2048 by 256, live
	for (const int size: F::ShadowResolutions()) sizes.emplace_back(size);
	auto shadowSize = Row("v_shadow_size", "options.video.shadow_size", std::move(sizes), Value(F::SHADOW_RES_DEFAULT));
	shadowSize.show = [](const Value& v) { return v.Text(); };
	shadowSize.get = [] { return Value(Presets::ShadowSizeOf(Video::Int("ShadowMapSize", F::SHADOW_RES_DEFAULT))); };
	shadowSize.set = [](const Value& v) { Video::Presets().SetShadowSize(v.Int(F::SHADOW_RES_DEFAULT)); };
	rows.push_back(std::move(shadowSize));
	std::vector<Value> samples;
	for (const int n: F::AntiAliasSamples(FBO::GetMaxSamples())) samples.emplace_back(n);
	auto aa = Engine("v_aa", "options.video.aa", std::move(samples), 0, "MSAALevel", nullptr);
	aa.show = [](const Value& v) { return v.n == 0.0f ? T("options.off") : T("options.times", One(v.Text())); };
	aa.restart = true;
	rows.push_back(std::move(aa));
#ifdef __APPLE__
	// off renders at the window's point size
	auto retina = Row("v_retina", "options.video.retina", Switch(), Value(true));
	retina.get = [] { return Value(Video::Int("MacHighDPI", 1) != 0); };
	retina.set = [](const Value& v) { Video::SetInt("MacHighDPI", v.Truthy() ? 1 : 0); };
	retina.restart = true;
	rows.push_back(std::move(retina));
#endif
}
void ScaleRows(Host& host, std::vector<OptionRow>& rows) {
	constexpr size_t MEDIUM = 2;   // DESIGN: 
	rows.push_back(Scale("v_tracks", "options.video.tracks", "KardashevTrackScale", Steps(SCALES), 1.0f, Names(SCALES, MEDIUM)));
	rows.push_back(Scale("v_fx", "options.video.effects", "KardashevFxScale", Steps(SCALES), 1.0f, Names(SCALES, MEDIUM)));
	rows.push_back(Scale("v_decals", "options.video.decals", "KardashevDecalScale", Steps(SCALES), 1.0f, Names(SCALES, MEDIUM)));
	rows.push_back(Scale("v_shots", "options.video.shots", "KardashevFxShots", Steps(SHOTS), 1.0f, Names(SHOTS, 1)));
	auto shade = Scale("v_groundshade", "options.video.groundshade", "KardashevGroundShade", Steps(GROUND_SHADE), 0.0f, Names(GROUND_SHADE, 0));
	shade.get = [] { return Value(Video::Int("KardashevGroundShade", 0)); };
	shade.set = [&host](const Value& v) {
		Video::Presets().Set("KardashevGroundShade", v.Text(), Video::Hardware());
		host.Ask("groundshade", {v});
	};
	rows.push_back(std::move(shade));
}
// RND-002 v3 R8 to R10 and v4 R8, RND-004 v1
void QualityRows(Host& host, std::vector<OptionRow>& rows) {
	auto fidelity = Row("v_fidelity", "options.video.fidelity", {Value(0), Value(1), Value(2)}, Value(F::FIDELITY_DEFAULT));
	fidelity.show = [](const Value& v) { return T(std::string("options.scale.") + F::FIDELITY[std::clamp(v.Int(F::FIDELITY_DEFAULT), 0, 2)].name); };
	fidelity.get = [] {
		return Value(std::clamp(Video::Int("KardashevFidelity", F::FIDELITY_DEFAULT), 0, 2));
	};
	fidelity.set = [](const Value& v) {
		const int i = std::clamp(v.Int(F::FIDELITY_DEFAULT), 0, 2);
		const auto& f = F::FIDELITY[i];
		Video::SetInt("KardashevFidelity", i);   // the effect filter (CEG minSetting), read each drawn frame
		Video::SetInt("Water", f.water);
		Video::Command("water " + std::to_string(f.water));
		Video::SetInt("GroundDetail", f.groundDetail);
		Video::Command("grounddetail " + std::to_string(f.groundDetail));
	};
	rows.push_back(std::move(fidelity));
	auto lod = Engine("v_lod", "options.video.lod", Steps(LOD), LOD_DEFAULT, "GroundDetail", "grounddetail");
	lod.show = [](const Value& v) {   // the nearest step at or below
		const char* text = LOD[0].text;
		for (const auto& n: LOD) if (v.n >= n.value) text = n.text;
		const auto shown = T(text);
		return shown == "options.scale.extreme" ? std::string("Extreme") : shown;
	};
	rows.push_back(std::move(lod));
	auto texture = Row("v_texture", "options.video.texture", Steps(TEXTURES), Value(ANISOTROPY));
	texture.show = [](const Value& v) { return T(v.n <= TEXTURES[0].value ? TEXTURES[0].text : v.n >= TEXTURES[2].value ? TEXTURES[2].text : TEXTURES[1].text); };   // DESIGN: the three steps
	texture.get = [] { return Value::Float(F::SettingNumber(HudMatch::Config("SMFTexAniso")).value_or(ANISOTROPY)); };
	texture.set = [](const Value& v) {
		HudMatch::SetConfig("SMFTexAniso", v.Text());
		HudMatch::SetConfig("SSMFTexAniso", v.Text());
		Video::Command("reloadtextures smf");   // PARITY: applies at once; the map's textures take the new filtering
	};
	rows.push_back(std::move(texture));
	auto water = Engine("v_water", "options.video.water", Steps(WATER), WATER_DEFAULT, "Water", "water");
	water.show = Names(WATER, 2);
	rows.push_back(std::move(water));
	std::vector<Value> distances;
	for (int d = DISTANCE_FROM; d <= DISTANCE_TO; d += DISTANCE_STEP) distances.emplace_back(d);
	auto far = Engine("v_shadowdist", "options.video.shadowdist", std::move(distances), DISTANCE, "KardashevShadowDistance", nullptr);
	far.show = [](const Value& v) { return v.Text(); };
	far.set = [&host](const Value& v) {
		Video::SetInt("KardashevShadowDistance", v.Int(DISTANCE));
		host.Ask("shadowdistance", {v});
	};
	rows.push_back(std::move(far));
	auto zoom = Engine("v_zoomswitch", "options.video.zoomswitch", Steps(ZOOM_SWITCH), ZOOM_DEFAULT, "KardashevZoomSwitch", nullptr);
	zoom.show = Names(ZOOM_SWITCH, 2);       // DESIGN: the last
	rows.push_back(std::move(zoom));
	auto sky = Row("v_sky", "options.video.sky", Switch(), Value(true));   // 20-081
	sky.get = [] { return Value(Video::Int("KardashevSky", 1) != 0); };
	sky.set = [](const Value& v) { Video::SetInt("KardashevSky", v.Truthy() ? 1 : 0); };
	rows.push_back(std::move(sky));
	auto border = Row("v_mapborder", "options.video.mapborder", Switch(), Value(true));
	if (border.label == "options.video.mapborder") border.label = "Map border";
	border.get = [] { return Value(Video::Int("MapBorder", 1) != 0); };
	border.set = [](const Value& v) {
		Video::SetInt("MapBorder", v.Truthy() ? 1 : 0);
		Video::Command(v.Truthy() ? "mapborder 1" : "mapborder 0");
	};
	rows.push_back(std::move(border));
	auto cap = Engine("v_framecap", "options.video.framecap", {Value(0), Value(30), Value(60), Value(120), Value(144)}, 0, "KardashevFrameCap", nullptr);   // DESIGN: frames a second. KT1 lint: allow frame-literal a rate, not a count
	cap.show = [](const Value& v) { return v.n == 0.0f ? T("options.off") : v.Text(); };
	rows.push_back(std::move(cap));
}
void EffectRows(std::vector<OptionRow>& rows) {
	for (const auto& e: F::EFFECTS) {
		const auto word = std::string("fx.") + e.id;
		const auto text = T(word);
		auto r = Row("", "", Switch(), Value(e.def));
		r.id = std::string("fx_") + e.id;
		r.label = text != word ? text : e.label;
		if (&e == F::EFFECTS) r.head = T("options.fx.head");
		r.key = e.key;
		r.get = [&e] { return Value(F::EffectOn(HudMatch::Config(e.key), e.def)); };
		r.set = [&e](const Value& v) { Video::Presets().Set(e.key, v.Truthy() ? "1" : "0", Video::Hardware()); };
		rows.push_back(std::move(r));
		if (word == "fx.bloom") {
			auto strength = Engine("v_bloomstrength", "options.video.bloomstrength", {Value(25), Value(50), Value(75), Value(100), Value(125), Value(150)}, 100, "KardashevBloomStrength", nullptr);   // DESIGN: percent
			if (strength.label == "options.video.bloomstrength") strength.label = "Bloom intensity";
			strength.show = [](const Value& v) { return v.Text() + "%"; };
			rows.push_back(std::move(strength));
		}
	}
}

std::vector<Value> List(const Value& table) {
	std::vector<Value> out;
	for (int i = 1; i <= table.Length(); ++i) out.push_back(table.At(Value(i)));
	return out;
}

} // namespace

std::string OptionInfo(const std::string& id) {
	const auto key = "options.info." + id;
	const auto text = T(key);
	return text == key || text.starts_with("[!") ? std::string() : text;
}
std::string InfoMark() { return "<span class=\"op-i\">i</span>"; }

std::string OptionRow::Text(const Value& v) const {
	if (show) return show(v);
	if (v.kind == Value::Kind::Bool) return T(v.b ? "options.on" : "options.off");
	return v.Text();
}

void ChangeDisplay(Host& host, const DisplayChange& c) {
	// fe_display_dry=1 (the golden-image driver): logged, the window left alone
	if (HudMatch::ModOption("fe_display_dry") == "1") {
		host.Echo("display change (dry): " + (c.mode.empty() ? "nil" : c.mode) + " " + (c.size.empty() ? "nil" : c.size));
		return;
	}
	if (c.refresh >= 0) Video::SetInt("FullscreenRefreshRate", c.refresh);
	if (!Headless()) {
		Video::Apply(F::Lower(c.mode), c.monitor, c.size);
		return;
	}
	if (!c.mode.empty()) Video::Write({{"Fullscreen", c.mode == "Fullscreen" ? 1 : 0}, {"WindowBorderless", c.mode == "Borderless" ? 1 : 0}});
	const size_t x = c.size.find('x');
	if (x == std::string::npos) return;
	const int w = std::atoi(c.size.c_str()), h = std::atoi(c.size.c_str() + x + 1);
	Video::Write({{"XResolutionWindowed", w}, {"YResolutionWindowed", h}, {"XResolution", w}, {"YResolution", h}});
}

std::vector<OptionRow> VideoRows(Host& host) {
	std::vector<OptionRow> rows;
	rows.push_back(PresetRow());
	DisplayRows(host, rows);
	EngineRows(rows);
	ScaleRows(host, rows);
	QualityRows(host, rows);
	EffectRows(rows);
	return rows;
}

void OutsideRows(Host& host, const char* list, std::vector<OptionRow>& rows) {
	for (const auto& given: List(host.outside.At(Value(std::string(list))))) {
		OptionRow r;
		r.id = given.At(Value(std::string("id"))).Str();
		r.tab = given.At(Value(std::string("tab"))).Str();
		r.label = given.At(Value(std::string("label"))).Text();
		r.values = List(given.At(Value(std::string("values"))));
		r.def = given.At(Value(std::string("default")));
		r.show = [values = r.values, texts = List(given.At(Value(std::string("texts"))))](const Value& v) {
			for (size_t i = 0; i < values.size() && i < texts.size(); ++i) if (values[i] == v) return texts[i].Text();
			if (v.kind == Value::Kind::Bool) return T(v.b ? "options.on" : "options.off");
			return v.Text();
		};
		const auto now = std::make_shared<Value>(given.At(Value(std::string("now"))));
		r.get = [now] { return *now; };
		r.set = [&host, now, id = r.id](const Value& v) {
			*now = v;
			host.Ask("option", {Value(id), v});
		};
		rows.push_back(std::move(r));
	}
}

std::vector<std::pair<std::string, Value>> PresetRows(const std::string& preset) {
	std::map<std::string, float> set;
	for (const auto& [key, value]: Video::Presets().Load(preset)) set[key] = F::SettingNumber(value).value_or(0.0f);
	std::vector<std::pair<std::string, Value>> out;
	if (set.contains("Shadows")) out.emplace_back("v_shadows", Value(Presets::ShadowQualityOf(static_cast<int>(set["Shadows"]))));
	if (set.contains("ShadowMapSize")) out.emplace_back("v_shadow_size", Value(Presets::ShadowSizeOf(static_cast<int>(set["ShadowMapSize"]))));
	static constexpr std::pair<const char*, const char*> ROWS[] = {{"v_aa", "MSAALevel"}, {"v_tracks", "KardashevTrackScale"}, {"v_fx", "KardashevFxScale"},
		{"v_decals", "KardashevDecalScale"}, {"v_shots", "KardashevFxShots"}, {"v_groundshade", "KardashevGroundShade"},
		{"v_lod", "GroundDetail"}, {"v_texture", "SMFTexAniso"}, {"v_water", "Water"}};
	for (const auto& [row, key]: ROWS) if (set.contains(key)) out.emplace_back(row, Value::Float(set[key]));
	for (const auto& e: F::EFFECTS) if (set.contains(e.key)) out.emplace_back(std::string("fx_") + e.id, Value(set[e.key] != 0.0f));
	return out;
}

std::vector<std::pair<std::string, Value>> FollowingRows(const std::string& id, const Value& value) {
	if (id == "v_preset") return PresetRows(value.Str());
	if (id != "v_fidelity") return {};
	const auto& f = F::FIDELITY[std::clamp(value.Int(F::FIDELITY_DEFAULT), 0, 2)];
	return {{"v_water", Value::Float(f.water)}, {"v_lod", Value::Float(f.groundDetail)}};
}

} // namespace KT1::Front
