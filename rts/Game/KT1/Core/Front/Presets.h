/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the graphics presets (code/LuaUI/lib/gfx_presets.lua): what one writes, which one the settings match, and
// the one recommended for a computer. The values are the game's preset files. No engine include.

#ifndef KT1_CORE_FRONT_PRESETS_H
#define KT1_CORE_FRONT_PRESETS_H

#include "Launch.h"
#include "OptionChoices.h"
#include "Game/KT1/Core/Common/SettingKeys.h"
#include "Game/KT1/Core/FxGuard/Guard.h"

#include <algorithm>

namespace KT1::Core::Front {

struct Hardware {
	std::string gpu = "unknown", vendor;
	int vram = 0, cores = 0, ram = 0;        // MB, logical cores, MB; 0: not known
	float pixels = 0.0f, nativePixels = 0.0f;
};

// the engine's settings; tests give their own
struct Settings {
	std::function<std::optional<std::string>(const std::string&)> load;   // a game file
	std::function<std::string(const std::string&)> get;                   // "": not set
	std::function<void(const std::string&, const std::string&)> set;
	std::function<void(const std::string&)> command;
};

// tonumber of a setting's text
inline std::optional<float> SettingNumber(const std::string& text) {
	char* end = nullptr;
	const float f = std::strtof(text.c_str(), &end);
	if (end == text.c_str()) return std::nullopt;
	while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
	if (*end != '\0') return std::nullopt;
	return f;
}

// the Fidelity option (low, medium, high; medium by default, as in the original): one step sets water and ground detail
// together. PARITY: three levels, medium default. DESIGN: what each level writes (our water and GroundDetail steps).
// Effect filtering per level waits on per-effect fidelity flags in our effect data.
struct Fidelity { const char* name; int water, groundDetail; };
constexpr Fidelity FIDELITY[] = {{"low", 0, 30}, {"medium", 1, 60}, {"high", 4, 120}};   // DESIGN: the water and LOD rows' steps
constexpr int FIDELITY_DEFAULT = 1;
// the level the water and ground detail settings match; -1: none
inline int FidelityOf(int water, int groundDetail) {
	for (int i = 0; i < 3; ++i) if (FIDELITY[i].water == water && FIDELITY[i].groundDetail == groundDetail) return i;
	return -1;
}

struct Reason {
	std::string code;
	std::vector<int> args;
};
struct Recommendation {
	std::string preset;
	std::vector<Reason> reasons;
};

class Presets {
public:
	static constexpr const char* NAMES[] = {"low", "medium", "high", "ultra"};
	using Pairs = std::vector<std::pair<std::string, std::string>>;

	explicit Presets(Settings s): settings(std::move(s)) {}

	// "Key=Value" lines, numbers only, in file order; empty: no such preset
	Pairs Load(const std::string& name) const {
		Pairs out;
		const auto text = settings.load("gamedata/presets/" + Lower(name) + ".cfg");
		if (!text) return out;
		for (const auto& line: Split(*text, '\n')) {
			const auto trimmed = BuildStamp::Trim(line);
			const size_t eq = trimmed.find('=');
			if (trimmed.empty() || trimmed[0] == '#' || eq == std::string::npos) continue;
			const auto key = BuildStamp::Trim(trimmed.substr(0, eq)), value = BuildStamp::Trim(trimmed.substr(eq + 1));
			if (!key.empty() && !value.empty() && value.find_first_not_of("-0123456789.") == std::string::npos) out.emplace_back(key, value);
		}
		// Older packs predate the three terrain shader tiers. Keep explicit map detail overrides.
		if (!out.empty() && std::none_of(out.begin(), out.end(), [](const auto& pair) { return pair.first == "GroundDetail"; })) {
			const auto tier = Lower(name);
			out.emplace_back("GroundDetail", tier == "low" ? "30" : tier == "medium" ? "60" : "120");
		}
		return out;
	}
	static bool Amd(const Hardware& hw) {
		const auto s = " " + Lower(hw.vendor + " " + hw.gpu) + " ";
		if (s.find("amd") != std::string::npos || s.find("radeon") != std::string::npos) return true;
		for (size_t i = s.find("ati"); i != std::string::npos; i = s.find("ati", i + 1))   // only as a word
			if (std::isalpha(static_cast<unsigned char>(s[i - 1])) == 0 && std::isalpha(static_cast<unsigned char>(s[i + 3])) == 0) return true;
		return false;
	}
	// PLACEHOLDER (Q112): the grass level by preset and vendor
	static int Grass(const std::string& name, const Hardware& hw) {
		if (name == "low") return 0;
		if (name == "medium") return 3;
		if (name == "high") return Amd(hw) ? 8 : 7;
		return 10;
	}
	// byPlayer: false, the game chose it
	bool Apply(const std::string& given, const Hardware& hw, bool byPlayer = true) const {
		const auto name = Lower(given);
		const auto list = Load(name);
		if (list.empty()) return false;
		std::map<std::string, std::string> live;
		for (const auto& [key, value]: list) {
			settings.set(key, value);
			live[key] = value;
		}
		settings.set("GrassDetail", std::to_string(Grass(name, hw)));
		settings.set("KardashevGfxPreset", name);
		settings.set("KardashevGfxChosen", byPlayer ? "1" : "0");
		if (live.contains("Shadows")) settings.command("shadows " + live["Shadows"] + (live.contains("ShadowMapSize") ? " " + live["ShadowMapSize"] : ""));
		if (live.contains("Water")) settings.command("water " + live["Water"]);
		if (live.contains("GroundDetail")) settings.command("grounddetail " + live["GroundDetail"]);
		return true;
	}
	// Shadow quality, four steps (off, low, medium, high), and a separate resolution row, as the original's options.
	// The engine's Shadows value: 0 off, 1 everything, above 1 a mask of the passes left out (map 2, model 4,
	// projectile 8, tree 16). Low: models only; medium: no projectiles; high: all. DESIGN: the passes per step.
	static constexpr int SHADOW_QUALITY[] = {0, 2 | 8 | 16, 8, 1};
	// the quality step of an engine Shadows value; an unknown mask counts as medium
	static int ShadowQualityOf(int shadows) {
		if (shadows <= 0) return 0;
		for (int i = 1; i < 4; ++i) if (SHADOW_QUALITY[i] == shadows) return i;
		return 2;
	}
	// the nearest listed resolution at or below a size (512 for anything smaller)
	static int ShadowSizeOf(int size) {
		const int s = std::clamp(size, SHADOW_RES_FROM, SHADOW_RES_TO);
		return s - (s - SHADOW_RES_FROM) % SHADOW_RES_STEP;
	}
	// Reload reads any omitted size from the live shadow handler, not from config.
	void SetShadows(int level) const {
		const int shadows = SHADOW_QUALITY[std::clamp(level, 0, 3)];
		settings.set("Shadows", std::to_string(shadows));
		settings.command("shadows " + std::to_string(shadows));
	}
	void SetShadowSize(int wanted) const {
		const int size = ShadowSizeOf(wanted);
		settings.set("ShadowMapSize", std::to_string(size));
		const std::string now = settings.get("Shadows");
		if (!now.empty() && now != "0" && now[0] != '-') settings.command("shadows " + now + " " + std::to_string(size));
	}
	// one setting by the player; the preset the settings match now is recorded
	void Set(const std::string& key, const std::string& value, const Hardware& hw) const {
		settings.set(key, value);
		Chosen(hw);
	}
	void Chosen(const Hardware& hw) const {
		settings.set("KardashevGfxPreset", Current(hw));
		settings.set("KardashevGfxChosen", "1");
	}
	// the preset every key of which the settings match, else "custom"; what the frame-rate guard lowers now is not compared
	std::string Current(const Hardware& hw) const {
		const bool limiting = settings.get("KardashevFxGuardLimiting") == "1";
		for (const std::string name: NAMES) {
			const auto list = Load(name);
			bool all = !list.empty() && SettingNumber(settings.get("GrassDetail")) == static_cast<float>(Grass(name, hw));
			for (const auto& [key, value]: list) {
				const bool guarded = limiting && (key == "KardashevDecalScale" || key == "KardashevTrackScale" || key == "KardashevFxScale");
				all = all && (guarded || SettingNumber(SettingKeys::Read(settings.get, key)) == SettingNumber(value));
			}
			if (all) return name;
		}
		return "custom";
	}
	// once: a stored "ultra" no player chose becomes high (owner P0 2026-10-28)
	enum class Migration { Current, None, Kept, Migrated };
	Migration Migrate(const Hardware& hw) const {
		if (SettingNumber(settings.get("KardashevGfxVersion")).value_or(1.0f) >= VERSION) return Migration::Current;
		auto result = Migration::None;
		if (Lower(settings.get("KardashevGfxPreset")) == "ultra") {
			result = settings.get("KardashevGfxChosen") == "1" ? Migration::Kept : Migration::Migrated;
			if (result == Migration::Migrated) {
				Apply("high", hw, false);
				settings.set("KardashevGfxMigrated", "ultra>high");
			}
		}
		settings.set("KardashevGfxVersion", std::to_string(VERSION));
		return result;
	}

	// what the frame-rate step-down offers for the next start: the preset below; "": none
	static std::string Below(const std::string& given) {
		const auto name = Lower(given);
		for (size_t i = 1; i < std::size(NAMES); ++i) if (name == NAMES[i]) return NAMES[i - 1];
		return {};
	}
	static bool Integrated(const Hardware& hw) {
		const auto s = Lower(hw.gpu + " " + hw.vendor);
		const auto has = [&s](const char* part) { return s.find(part) != std::string::npos; };
		if (has("llvmpipe") || has("software") || has("microsoft basic")) return true;
		if (has("intel") && !has("arc")) return true;
		if (has("radeon(tm) graphics") || has("radeon graphics")) return true;
		const size_t vega = s.find("vega ");         // "vega 8 graphics"
		if (vega == std::string::npos) return false;
		size_t i = vega + 5;
		while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) != 0) ++i;
		return i > vega + 5 && s.substr(i).starts_with(" graphics");
	}
	// DESIGN (docs/release/DISPLAY.md "Recommended preset"): never above high; one step lower on a screen above 1440p
	static Recommendation Recommend(const Hardware& hw) {
		int level = 3;
		Recommendation out;
		const auto cap = [&](int most, const char* code, std::vector<int> args) {
			level = std::min(level, most);
			out.reasons.push_back({code, std::move(args)});
		};
		const auto below = [&](int have, const char* code, std::initializer_list<std::pair<int, int>> steps) {
			if (have <= 0) return;
			for (const auto& [figure, most]: steps) {
				if (have >= figure) continue;
				cap(most, code, {have});
				return;
			}
		};
		if (Integrated(hw)) cap(0, "shared_memory", {});
		if (hw.vram > 0) below(hw.vram, "vram", {{2048, 0}, {4096, 1}, {8192, 2}});
		else if (!Integrated(hw)) cap(1, "vram_unknown", {});
		below(hw.cores, "threads", {{4, 0}, {6, 1}});
		below(hw.ram, "memory", {{6000, 0}, {12000, 1}});
		level = std::min(level, 2);
		if (std::max(hw.pixels, hw.nativePixels) > 2560.0f * 1440.0f * 1.2f && level > 0) cap(level - 1, "big_screen", {});
		if (out.reasons.empty()) out.reasons.push_back({"fast", {}});
		out.preset = NAMES[level];
		return out;
	}

private:
	static constexpr int VERSION = 2;
	Settings settings;
};

// LuaUI/fx/fx_settings.lua: one on/off setting an effect
struct Effect { const char* id; const char* key; const char* label; bool def; };
inline constexpr Effect EFFECTS[] = {{"lights", "KardashevFxLights", "Dynamic lights (muzzle flashes)", true}, {"bloom", "KardashevFxBloom", "Bloom", false},
	{"atmosphere", "KardashevFxAtmosphere", "Atmosphere and fog", true}, {"water", "KardashevFxWater", "Water reflections", true},
	{"decals", "KardashevFxDecals", "Ground decals (scorch marks, tracks, build footprints)", true}, {"blasts", "KardashevFxBlasts", "Explosion smoke and debris", true},
	{"buildfx", "KardashevFxBuild", "Build and reclaim beams", true}, {"shields", "KardashevFxShields", "Shield detail (hit ripples, flicker, collapse)", true},
	{"cloak", "KardashevFxCloak", "Cloak haze, ally outlines, decloak flash", true}, {"shake", "KardashevFxShake", "Camera shake", true},
	{"guard", "KardashevFxGuard", "Limit effects when FPS is below 60", true},
	{"automarks", "KardashevAutoMarks", "Fade tracks, scorch marks and building plates when FPS is low", FxGuard::AUTO_MARKS_DEFAULT}};
inline bool EffectOn(const std::string& text, bool def) {
	const auto v = Lower(BuildStamp::Trim(text));
	if (v == "1" || v == "true") return true;
	return v == "0" || v == "false" ? false : def;
}

} // namespace KT1::Core::Front

#endif
