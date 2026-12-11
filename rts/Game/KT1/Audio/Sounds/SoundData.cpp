/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

// KT1 engine-free

#include "SoundData.h"

#include <array>

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

namespace KT1::Audio::Rules {
namespace {

using Data::Node;

std::optional<float> Number(const Node* n) {
	float v = 0.0f;
	if (n == nullptr || n->kind != Node::Kind::Number || Data::ReadNumber(n->text, v) != Data::NumberError::Ok) return std::nullopt;
	return v;
}
float Number(const Node* n, float def) { return Number(n).value_or(def); }
std::string Text(const Node* n) { return n != nullptr && n->kind == Node::Kind::String ? n->text : std::string(); }
bool True(const Node* n) { return n != nullptr && n->kind == Node::Kind::Bool && n->boolean; }
std::vector<std::string> Texts(const Node* n) {
	std::vector<std::string> out;
	if (n != nullptr) for (const auto& item: n->items) out.push_back(Text(&item));
	return out;
}
template<class Fn> void Each(const Node* n, Fn&& fn) {
	if (n == nullptr) return;
	for (size_t i = 0; i < n->keys.size(); ++i) if (!n->keys[i].empty() && n->keys[i].front() != '_') fn(n->keys[i], n->items[i]);
}

void ReadAmbience(const Node& a, Ambience& out) {
	Each(a.Find("layers"), [&](const std::string& id, const Node& n) {
		auto& l = out.layers[id];
		l.item = Text(n.Find("item"));
		l.gain = Number(n.Find("gain"), 0.0f);
		l.water = Text(n.Find("needs")) == "water";
		l.battle = Text(n.Find("driver")) == "battle";
		if (const auto* points = n.Find("height"))
			for (const auto& p: points->items)
				if (p.items.size() > 1) l.height.emplace_back(Number(&p.items[0], 0.0f), Number(&p.items[1], 0.0f));
	});
	Each(a.Find("biomes"), [&](const std::string& id, const Node& n) { out.biomes[id] = Texts(&n); });
	out.common = Texts(a.Find("common"));
	out.fade = Number(a.Find("fade_s"), 0.0f);
	out.length = Number(a.Find("length_s"), 1.0f);   // DESIGN: as a sound without a length
	if (const auto* driver = a.Find("battle_driver")) out.fullRate = Number(driver->Find("cues_per_s_full"), 1.0f);
}

void ReadFamilies(const Node& f, Families& out) {
	Each(f.Find("classes"), [&](const std::string& id, const Node& n) {
		if (n.items.size() > 1) out.classes[id] = {Text(&n.items[0]), Text(&n.items[1])};
	});
	Each(f.Find("factions"), [&](const std::string& id, const Node& n) { out.factions[id] = Text(&n); });
	Each(f.Find("tier_size"), [&](const std::string& id, const Node& n) { out.tierSize[id] = Text(&n); });
	out.oneBand = Texts(f.Find("one_band_arch"));
	out.structures = Texts(f.Find("struct_arch"));
}

void ReadAlerts(const Node& a, Audio::AlertConfig& out) {
	out.staleSeconds = Number(a.Find("stale_s"), 0.0f);
	out.mergeRadiusMapUnits = Number(a.Find("merge_radius_mu"), 0.0f);
	out.mergeWindowSeconds = Number(a.Find("merge_window_s"), 0.0f);
	out.gapSeconds = Number(a.Find("gap_s"), 0.0f);
	out.severities = Texts(a.Find("severities"));
	Each(a.Find("kinds"), [&](const std::string& id, const Node& n) { out.kinds[id] = {Text(n.Find("event")), Text(n.Find("severity"))}; });
}

} // namespace

std::optional<SoundData> ReadSoundData(const Node& root) {
	for (const char* section: {"channels", "tiers", "events", "items", "sliders", "density", "palettes", "families", "ambience", "alerts"})
		if (root.Find(section) == nullptr) return std::nullopt;
	SoundData out;
	Each(root.Find("channels"), [&](const std::string& id, const Node& n) {
		out.channels[id] = {Text(n.Find("engine")), Number(n.Find("max_voices"), 0.0f)};
	});
	Each(root.Find("tiers"), [&](const std::string& id, const Node& n) {
		out.tiers[id] = {Number(n.Find("zoom_cut")), Number(n.Find("budget_per_s"), 0.0f), Number(n.Find("priority"), 0.0f)};
	});
	Each(root.Find("events"), [&](const std::string& id, const Node& n) {
		out.events[id] = {Text(n.Find("channel")), True(n.Find("owner_only")), True(n.Find("los")), Number(n.Find("rate_s")), Number(n.Find("rate_unit_s"))};
	});
	Each(root.Find("items"), [&](const std::string& id, const Node& n) {
		out.items[id] = {Number(n.Find("length_s"), 1.0f), Text(n.Find("tier"))};   // DESIGN: see Item
	});
	const auto* sliders = root.Find("sliders");
	for (const char* id: {"master", "effects", "music", "voice"}) {
		const auto* n = sliders->Find(id);
		if (n == nullptr) return std::nullopt;
		out.sliders.push_back({id, Text(n->Find("cvar")), Texts(n->Find("also")), Number(n->Find("default"), 0.0f)});
	}
	Each(root.Find("density"), [&](const std::string& id, const Node& n) {
		if (id == "default") out.defaultDensity = Text(&n);
		else out.density[id] = Number(&n, 1.0f);
	});
	Each(root.Find("palettes"), [&](const std::string& id, const Node& n) {
		if (id == "default") out.defaultFaction = Text(&n);
		else for (const auto& prefix: Texts(n.Find("prefix"))) out.prefixes.emplace_back(prefix, id);
	});
	ReadFamilies(*root.Find("families"), out.families);
	ReadAmbience(*root.Find("ambience"), out.ambience);
	ReadAlerts(*root.Find("alerts"), out.alerts);
	if (const auto* mix = root.Find("mix"))
		if (const auto* ducking = mix->Find("ducking"))
			Each(ducking->Find("rules"), [&](const std::string& id, const Node& n) {
				if (!True(n.Find("applies"))) return;
				if (id == "effects") out.duckEffects = Number(n.Find("db"), 0.0f);
				else if (id == "ambience") out.duckAmbience = Number(n.Find("db"), 0.0f);
			});
	return out;
}

} // namespace KT1::Audio::Rules
