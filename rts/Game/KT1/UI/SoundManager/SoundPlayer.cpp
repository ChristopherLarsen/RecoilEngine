/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "SoundPlayer.h"

#include <cmath>

#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

namespace KT1::Sounds {
namespace {

// the unit death cue and its three moments (killed, explosion, destroyed): all take the unit's class variant and race set
bool IsDeathEvent(const std::string& event) {
	return event == "death" || event.rfind("death_", 0) == 0;
}

constexpr float HEARD = 0.02f;             // DESIGN: the quietest ambience gain played
constexpr float QUIET_RETRY = 0.5f;        // DESIGN: seconds
constexpr float STAGGER = 1.5f;            // DESIGN: seconds between the layers' starts at most
constexpr float EVALUATE = 1.0f;           // DESIGN: seconds
constexpr float RATE_WEIGHT = 0.5f;        // DESIGN: the old and the new cue rate count the same
constexpr float BED_PRIORITY = -50.0f;     // DESIGN: the ambience's
constexpr float NEAR = 500.0f;             // DESIGN: elmos the water test looks around
constexpr int RANDOM = 4096;               // DESIGN: steps of a random fraction
constexpr size_t RECENT = 10;              // DESIGN: lines kept for the overlay
constexpr size_t SHOWN = 8;                // DESIGN: lines the overlay shows

std::optional<std::size_t> Any(std::size_t n) { return static_cast<std::size_t>(SoundReads::Random(static_cast<int>(n))); }
std::optional<std::string_view> View(const std::string& s) { return s.empty() ? std::nullopt : std::optional<std::string_view>(s); }

std::vector<std::pair<std::string, std::string>> Maps() {
	std::vector<std::pair<std::string, std::string>> out;
	CFileHandler file("data/map_list.json", SPRING_VFS_ZIP);
	std::string text, error;
	if (!file.LoadStringData(text)) return out;
	Data::Node root;
	if (!Data::ReadObject("{\"maps\":" + text + "}", root, error)) return out;
	for (const auto& m: root.items.front().items) {
		const auto* name = m.Find("name");
		const auto* biome = m.Find("biome");
		if (name != nullptr && biome != nullptr) out.emplace_back(name->text, biome->text);
	}
	return out;
}

} // namespace

bool Player::Load() {
	if (data) return true;
	const auto* table = HudData::Table("gamedata/sound_events");
	if (table == nullptr) return false;
	const auto cueMap = Audio::ReadMappedCueCatalog(*table);
	const auto choices = Audio::ReadDefaultCueCatalog(*table);
	auto read = C::ReadSoundData(*table);
	if (!cueMap || !choices || !read) return false;
	mapped = *cueMap;
	items = *choices;
	data = std::move(read);
	LOG("[SND] sound manager ready: %d events, %d items (native)", static_cast<int>(data->events.size()), static_cast<int>(data->items.size()));
	return true;
}

float Player::Now() const { return playback.Read(HudKit::Now()); }

void Player::SetPaused(bool pause) {
	if (playback.SetPaused(pause, HudKit::Now())) SoundReads::PauseMatch(pause);
}

float Player::CameraHeight() const {
	const auto at = HudMarks::CameraPos();
	return at.y - HudUnits::Height(at.x, at.z);
}

bool Player::Visible(const At& at, int team) const {
	if (HudMatch::FullView()) return true;
	if (team >= 0 && (team == HudMatch::MyTeam() || HudMatch::Allied(team, HudMatch::MyTeam()))) return true;
	return SoundReads::InLos(at);
}

std::string Player::TeamFaction(int team) const {
	const auto army = HudMatch::Army(team);
	return army ? C::SideFaction(army->side) : std::string();
}

const C::UnitSounds& Player::Sounds(int def) {
	static const C::UnitSounds NONE{};
	if (!data) return NONE;
	const auto found = classes.find(def);
	if (found != classes.end()) return found->second;
	const auto facts = SoundReads::Facts(def);
	return classes.emplace(def, C::Classify(*data, facts ? &*facts : nullptr)).first->second;
}

const C::Channel* Player::ChannelOf(const std::string& name) const {
	if (!data) return nullptr;
	const auto found = data->channels.find(name);
	return found == data->channels.end() ? nullptr : &found->second;
}

std::optional<float> Player::Drop(const std::string& event, const char* reason, const std::string& channel) {
	++total.dropped;
	++reasons[reason];
	++perEvent[event].dropped;
	if (!channel.empty()) ++perChannel[channel].dropped;
	if (debug) recent.push_back("DROP " + event + " " + reason);
	if (recent.size() > RECENT) recent.pop_front();
	return std::nullopt;
}

void Player::Held(const std::string& event, unsigned n) {
	cues += n;
	if (!data) return;
	const auto ev = data->events.find(event);
	total.dropped += static_cast<int>(n);
	reasons["zoom"] += static_cast<int>(n);
	perEvent[event].dropped += static_cast<int>(n);
	perChannel[ev == data->events.end() ? "weapons" : ev->second.channel].dropped += static_cast<int>(n);
}

// a unit whose family is a guess, a race without its own sounds or an event without a cue: logged once a kind
void Player::Fallback(const std::string& why, int def, const std::string& event) {
	const auto* d = HudUnits::Find(def);
	const std::string name = d == nullptr ? "event:" + event : d->name;
	if (fallbacks[name + "|" + why]++ == 0) LOG("[SND] fallback: %s - %s", name.c_str(), why.c_str());
}

bool Player::Engine(const std::string& item, float volume, const std::optional<At>& at, const std::string& channel) {
	if (!SoundReads::Play(item, volume, at, channel)) {
		if (device.Failed(item, HudKit::Now())) LOG("[SND] audio device lost: sounds are dropped until the engine takes one again");
		return false;
	}
	if (device.Ok()) {
		ambience.next.clear();             // the layers start again
		LOG("[SND] audio device back");
	}
	return true;
}

// port 23-028: a spoken line lowers the world under it
float Player::Duck(float db, float now) const {
	return voiceEnabled && now < spokenUntil ? std::pow(10.0f, db / 20.0f) : 1.0f;   // DESIGN: decibels to amplitude
}

// KT1 lint: allow function-size one cue, one ladder of reasons to drop it
std::optional<float> Player::Play(const std::string& event, const Subject& subject, const Options& o) {
	if (!data) return Drop(event, "no_data");
	const auto found = data->events.find(event);
	if (found == data->events.end()) return Drop(event, "unknown_event");
	const auto& ev = found->second;
	const auto& ch = ev.channel;
	const bool ui = ch == "ui";
	if (!ui && Paused()) return Drop(event, "paused", ch);
	const float now = ui ? HudKit::Now() : Now();
	auto& limits = ui ? uiAdmission : admission;
	if (device.Blocked(HudKit::Now())) return Drop(event, "device", ch);
	const bool spoken = ch == "voice" || ch == "alerts";
	const bool world = !spoken && ch != "ui";
	if (world && over) return Drop(event, "over", ch);   // port 23-033

	int def = subject.def, team = subject.team;
	std::optional<At> at = subject.at;
	if (subject.unit >= 0) {
		const auto unit = SoundReads::Unit(subject.unit);
		if (!unit || unit->def == 0) return Drop(event, "no_unit", ch);
		// A remembered radar contact can have a known definition over visible terrain.
		if (world && ev.los && !o.seen && !unit->audible) return Drop(event, "los", ch);
		def = unit->def;
		team = unit->team;
		at = unit->at;
	}
	if (o.at) at = o.at;
	if (!world) at.reset();   // interface and speech follow the listener, regardless of camera distance
	static const C::UnitSounds none;
	C::UnitSounds point;
	if (def == 0) {
		point.faction = team >= 0 ? TeamFaction(team) : std::string();
		if (point.faction.empty()) point.faction = data->defaultFaction;
		point.family.clear();
	}
	const auto& cls = def != 0 ? Sounds(def) : point;
	const auto& faction = o.faction.empty() ? cls.faction : o.faction;
	const auto variant = !o.variant.empty() ? o.variant : IsDeathEvent(event) && def != 0 ? cls.variant : std::string();

	if (ev.ownerOnly && team >= 0 && team != HudMatch::MyTeam()) return Drop(event, "not_owner", ch);
	if (ev.los && at && !o.seen && !Visible(*at, team)) return Drop(event, "los", ch);
	const std::string unitKey = subject.unit >= 0 ? event + std::to_string(subject.unit) : std::string();
	const Audio::PlaybackRate rate{ev.rate, ev.unitRate};
	switch (limits.CheckRate(event, View(unitKey), rate, now)) {
		case Audio::RateCheck::Event: return Drop(event, "rate", ch);
		case Audio::RateCheck::Unit: return Drop(event, "rate_unit", ch);
		case Audio::RateCheck::Allowed: break;
	}

	const auto* kind = HudUnits::Find(def);
	Audio::CueQuery query{event, {View(cls.cueFamily), View(cls.cueSize), View(cls.voiceKind)}, faction, View(variant), View(o.cueKey), {}};
	if (kind != nullptr) query.unitName = kind->name;
	const auto cue = o.mapped ? Audio::SelectMappedCue(mapped.cues, mapped.overrides, query, Any) : std::nullopt;
	const bool isCue = cue && cue->item;
	std::optional<Audio::ResolvedSoundItem> item;
	if (isCue) {
		item = Audio::ResolvedSoundItem{*cue->item, {}};
		if (items.items.contains(*cue->item)) item->metadata = *cue->item;
	} else if (const auto choices = items.events.find(event); choices != items.events.end()) {
		item = Audio::SelectDefaultSound(choices->second, items.items, View(cls.family), View(variant), faction, Any);
	}
	if (!item) return Drop(event, "no_item", ch);
	if (!isCue) Fallback("event table (no cue for " + event + ")", def, event);
	else if (cls.coarse) Fallback("coarse family guess", def, event);
	else if (cue->key.rfind(faction + ".", 0) != 0 && (event == "fire" || IsDeathEvent(event) || event == "move_start" || event == "move_loop" || event == "build_start"))
		Fallback("race set " + faction + " pending, played " + cue->key.substr(0, cue->key.find('.')), def, event);
	const auto pitched = Audio::ApplySoundPitch(*item, items.items, items.pitch, faction, query.unitName);

	const C::Item* meta = nullptr;
	if (pitched.metadata) if (const auto m = data->items.find(*pitched.metadata); m != data->items.end()) meta = &m->second;
	const C::Tier* tier = nullptr;
	if (meta != nullptr) if (const auto t = data->tiers.find(meta->tier); t != data->tiers.end()) tier = &t->second;
	if (tier != nullptr && at && tier->zoomCut && !o.seen && CameraHeight() > *tier->zoomCut) return Drop(event, "zoom", ch);
	if (tier != nullptr && tier->budget > 0.0f && !limits.SpendTier(meta->tier, tier->budget, density, now)) return Drop(event, "budget", ch);
	const float priority = tier != nullptr ? tier->priority : 0.0f, length = meta != nullptr ? meta->length : 1.0f;   // DESIGN: see Audio::Rules::Item
	const auto* channel = ChannelOf(ch);
	if (channel == nullptr) return Drop(event, "no_channel", ch);
	if (!limits.AdmitVoice(ch, channel->maxVoices, priority, now)) return Drop(event, "voices", ch);

	const float volume = world ? o.volume * Duck(data->duckEffects, now) : o.volume;
	if (!Engine(pitched.name, volume, o.flat ? std::nullopt : at, channel->engine)) return Drop(event, "device", ch);
	if (spoken && voiceEnabled && volume > 0.0f) spokenUntil = std::max(spokenUntil, now + length);
	limits.RecordPlayed(event, View(unitKey), {ch, pitched.name, priority, now + length}, now);
	++total.played;
	++perChannel[ch].played;
	++perEvent[event].played;
	if (debug) {
		recent.push_back("PLAY " + event + " " + pitched.name);
		// a run's proof: which unit played which item, once each. The engine took it (Engine above)
		if (const std::string line = (kind != nullptr ? kind->name : std::string("-")) + " " + event + " " + pitched.name; logged.insert(line).second)
			LOG("[SND] play %s", line.c_str());
	}
	if (recent.size() > RECENT) recent.pop_front();
	if (onVoice && (ch == "voice" || ch == "alerts")) onVoice({isCue ? cue->key : std::string(), event, length});
	return length;
}

const std::string* Player::BuildLoopKey(int def) {
	for (const auto& faction: {Sounds(def).faction, std::string("human")}) {
		const auto found = mapped.cues.find(faction + ".engineer.build_loop.s");
		if (found != mapped.cues.end() && !found->second.empty()) return &found->first;
	}
	return nullptr;
}

std::string Player::PickItem(const std::string& key, const std::string& fallback) const {
	const auto found = mapped.cues.find(key);
	if (found == mapped.cues.end() || found->second.empty()) return fallback;
	return found->second[*Any(found->second.size())];
}

void Player::StartAmbience() {
	if (ambience.started) return;
	ambience.started = true;
	ambience.biome = C::MapBiome(Maps(), SoundReads::MapName());
	LOG("[SND] ambience biome %s (map %s)", ambience.biome.c_str(), SoundReads::MapName().c_str());
}

void Player::Ambience(float now) {
	if (!ambience.started || !data || over) return;
	const auto* bed = ChannelOf("ambience");
	if (bed == nullptr) return;
	const auto& a = data->ambience;
	if (now >= ambience.eval) {
		ambience.eval = now + EVALUATE;
		auto state = HudMatch::CameraState().state;
		const auto at = HudMarks::CameraPos();
		const bool map = state.contains("px") && state.contains("pz");
		const float x = map ? state["px"] : at.x, z = map ? state["pz"] : at.z;
		ambience.water = false;
		constexpr float AROUND[][2] = {{0, 0}, {NEAR, 0}, {-NEAR, 0}, {0, NEAR}, {0, -NEAR}};   // DESIGN: the points looked at
		for (const auto& d: AROUND) ambience.water = ambience.water || HudUnits::Height(x + d[0], z + d[1]) < 0.0f;
		ambience.rate = RATE_WEIGHT * ambience.rate + RATE_WEIGHT * static_cast<float>(cues - ambience.base);
		ambience.base = cues;
	}
	const float height = CameraHeight();
	for (const std::string& family: {ambience.biome, std::string("common")}) {
		const auto biome = a.biomes.find(family);
		const auto* list = family == "common" ? &a.common : biome == a.biomes.end() ? nullptr : &biome->second;
		if (list == nullptr) continue;
		for (const auto& id: *list) {
			const auto layer = a.layers.find(id);
			if (layer == a.layers.end()) continue;
			const auto next = ambience.next.find(id);
			if (next == ambience.next.end()) {
				ambience.next[id] = now + static_cast<float>(SoundReads::Random(RANDOM)) / RANDOM * STAGGER;
				continue;
			}
			if (now < next->second) continue;
			const float gain = C::LayerGain(a, layer->second, height, ambience.water, ambience.rate);
			ambience.gains[id] = gain;
			if (gain < HEARD) {
				next->second = now + QUIET_RETRY;
				continue;
			}
			const auto item = PickItem("shared." + family + "." + id, layer->second.item);
			const auto meta = data->items.find(item);
			const float length = meta == data->items.end() ? a.length : meta->second.length;
			if (device.Blocked(HudKit::Now()) || !admission.AdmitVoice("ambience", bed->maxVoices, BED_PRIORITY, now)
					|| !Engine(item, std::min(1.0f, gain) * Duck(data->duckAmbience, now), std::nullopt, bed->engine)) {
				ambience.next[id] = now + QUIET_RETRY;
				continue;
			}
			admission.TrackVoice({"ambience", item, BED_PRIORITY, now + length});
			++perChannel["ambience"].played;
			ambience.next[id] = now + length - a.fade;
		}
	}
}

void Player::Summary() const {
	LOG("[SND] summary: played %d dropped %d", total.played, total.dropped);
	for (const auto& [e, n]: perEvent) LOG("[SND] event %s played %d dropped %d", e.c_str(), n.played, n.dropped);
	for (const auto& [r, n]: reasons) LOG("[SND] dropped %s %d", r.c_str(), n);
	for (const auto& [c, n]: perChannel) LOG("[SND] channel %s played %d dropped %d", c.c_str(), n.played, n.dropped);
}

std::vector<std::string> Player::Overlay(float now) {
	using Core::HudKit::Fmt;
	admission.Prune(now);
	uiAdmission.Prune(HudKit::Now());
	std::vector<std::string> out;
	out.push_back(Fmt("SOUND  played %d  dropped %d  density %.1f  zoom %.0f", total.played, total.dropped, density, CameraHeight()));
	for (const char* ch: {"weapons", "units", "voice", "alerts", "ui", "ambience"}) {
		int n = 0;
		for (const auto& voice: (std::string_view(ch) == "ui" ? uiAdmission : admission).Active()) n += voice.channel == ch ? 1 : 0;
		const auto& c = perChannel[ch];
		const auto* channel = ChannelOf(ch);
		out.push_back(Fmt("  %-8s %2d/%-2d active   played %-5d dropped %d", ch, n, channel == nullptr ? 0 : static_cast<int>(channel->maxVoices), c.played, c.dropped));
	}
	std::string drops = "  drops:";
	for (const auto& [r, n]: reasons) drops += " " + r + "=" + std::to_string(n);
	out.push_back(reasons.empty() ? drops + " none" : drops);
	std::string layers;
	for (const auto& [id, gain]: ambience.gains) if (gain >= HEARD) layers += Fmt("%s%s %.2f", layers.empty() ? "" : ", ", id.c_str(), gain);
	out.push_back(Fmt("  ambience: %s%s cues/s %.0f  [%s]", ambience.biome.c_str(), ambience.water ? " (water)" : "", ambience.rate, layers.c_str()));
	for (size_t i = recent.size() > SHOWN ? recent.size() - SHOWN : 0; i < recent.size(); ++i) out.push_back("  " + recent[i]);
	return out;
}

} // namespace KT1::Sounds
