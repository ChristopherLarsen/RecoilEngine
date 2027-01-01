/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the player's profile file (LuaUI/Config/kardashev_hud.lua, kind "hud" of LuaUI/lib/profile_migrate.lua,
// version 2) and the front end's own part of it. No engine include.

#ifndef KT1_CORE_FRONT_PROFILE_H
#define KT1_CORE_FRONT_PROFILE_H

#include "LuaText.h"

namespace KT1::Core::Front {

constexpr int PROFILE_VERSION = 2;   // profile_migrate.lua CURRENT.hud

struct Profile {
	Value data = Value::Table();      // without its stamp
	bool keep = false;                // a newer or unreadable file: never written over

	// Profile names are folder names. Keep them portable across platforms.
	static bool UsableName(std::string_view name) {
		constexpr size_t MOST = 24;   // DESIGN: profile name input limit
		if (name.empty() || name.size() > MOST || name.front() == ' ' || name.back() == ' ') return false;
		std::string upper;
		for (unsigned char ch: name) {
			if (!std::isalnum(ch) && ch != ' ' && ch != '-' && ch != '_') return false;
			upper += static_cast<char>(std::toupper(ch));
		}
		if (upper == "CON" || upper == "NUL" || upper == "PRN" || upper == "AUX") return false;
		return !(upper.size() == 4 && (upper.starts_with("COM") || upper.starts_with("LPT")) && upper[3] >= '1' && upper[3] <= '9');
	}

	static Profile Read(std::optional<std::string_view> text) {
		Profile out;
		if (!text) return out;
		auto read = LuaReader::Read(*text);
		const Value stamp = read ? read->At("_v") : Value();
		const bool whole = stamp.IsNil() || (stamp.kind == Value::Kind::Number && stamp.n >= 0 && stamp.n == std::floor(stamp.n));
		if (!read || !whole || (!stamp.IsNil() && stamp.n > PROFILE_VERSION)) {
			out.keep = true;
			return out;
		}
		const int from = stamp.Int(0);
		out.data = std::move(*read);
		out.data.Set("_v", Value());
		if (from < 1) DropWrongTypes(out.data);
		if (from < 2) IconSteps(out.data);
		// Lua treats zero and "false" as true. Never skip the quit prompt or hide
		// loading tips on the strength of a malformed stored preference.
		for (const char* key: {"quickexit", "loadingtips"}) {
			const auto* value = out.data.Find(key);
			if (value && value->kind != Value::Kind::Bool) out.data.Set(key, Value());
		}
		// DS-000194: a second options row, "hidetips", said the opposite and was the only one read. A player who hid the
		// tips with it keeps them hidden.
		if (const auto* old = out.data.Find("hidetips")) {
			if (old->kind == Value::Kind::Bool && old->b) out.data.Set("loadingtips", Value(false));
			out.data.Set("hidetips", Value());
		}
		// 18-059: an older duplicate options row saved the lower-case spelling, including in v2 files.
		// The toggle and renderer have always used alwaysIcons, so an explicit setting there wins.
		if (const auto* old = out.data.Find("alwaysicons"); old && old->kind == Value::Kind::Bool) {
			if (out.data.At("alwaysIcons").IsNil()) out.data.Set("alwaysIcons", Value(old->b));
			out.data.Set("alwaysicons", Value());
		}
		return out;
	}
	// PARITY options.lua loading_tips: shown until switched off
	bool LoadingTips() const {
		const auto* value = data.Find("loadingtips");
		return !value || value->kind != Value::Kind::Bool || value->b;
	}
	std::string Write() const {
		Value all = data;
		all.Set("_v", Value(PROFILE_VERSION));
		return WriteTable(all);
	}
	Value Recall(const std::string& key) const { return data.At("fe").IsTable() ? data.At("fe").At(key) : Value(); }
	void Remember(const std::string& key, Value value) {
		Value fe = data.At("fe");
		if (!fe.IsTable()) fe = Value::Table();
		fe.Set(key, std::move(value));
		data.Set("fe", std::move(fe));
	}

private:
	static void DropWrongTypes(Value& t) {
		using K = Value::Kind;
		static constexpr std::pair<const char*, K> TYPES[] = {
			{"layout", K::String}, {"iconscale", K::Number}, {"textsize", K::Number}, {"palette", K::String}, {"ratemode", K::String},
			{"fe", K::Table}, {"templates", K::Table}, {"bars", K::Bool}, {"showfps", K::Bool}, {"minimapHidden", K::Bool},
			{"reducemotion", K::Bool}, {"captions", K::Bool}, {"udenhanced", K::Bool}, {"udmore", K::Bool}, {"udformat", K::String}, {"tooltips", K::Bool},
			{"keylabels", K::Bool}, {"snd_master", K::Number}, {"snd_effects", K::Number}, {"snd_voice", K::Number}, {"snd_music", K::Number},
			{"snd_ui", K::Number}, {"snd_ambience", K::Number}, {"snd_density", K::String}, {"snd_debug", K::Bool},
			{"hudlook", K::String}, {"ecolook", K::String}, {"adjacencylinks", K::Bool}, {"places", K::Table}};
		for (const auto& [key, kind]: TYPES) if (const auto* v = t.Find(key); v != nullptr && v->kind != kind) t.Set(key, Value());
	}
	static void IconSteps(Value& t) {   // the nearest of 100, 150 and 200 %, a tie going up
		const Value v = t.At("iconscale");
		if (v.kind != Value::Kind::Number) return;
		float best = 1.0f, distance = 1e9f;
		for (const float step: {1.0f, 1.5f, 2.0f}) {
			const float d = std::fabs(step - v.n);
			if (d < distance - 1e-6f || (std::fabs(d - distance) <= 1e-6f && step > best)) {
				best = step;
				distance = d;
			}
		}
		t.Set("iconscale", Value::Float(best));
	}
};

} // namespace KT1::Core::Front

#endif
