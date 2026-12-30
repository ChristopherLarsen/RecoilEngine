/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The sound manager (code/LuaUI/Widgets/snd_manager.lua, audio plan v2 4.5): cues from the match (Audio/Cues), the HUD and the
// player's orders become engine sounds (SoundPlayer); volume sliders, alert voice queue, subtitles, loops, ambience, tutorial lines.

#include "Game/KT1/Audio/Cues/CueAudio.h"
#include "Game/KT1/Audio/Manager/MatchResult.h"
#include "Game/KT1/Audio/Manager/VoicePolicy.h"
#include "Game/KT1/Audio/Manager/ZoomGate.h"
#include "Game/KT1/Audio/Sounds/LoopLook.h"
#include "Game/KT1/Audio/Sounds/UnitKeys.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Game/KT1/Core/HudAlerts/Alerts.h"
#include "Game/KT1/Core/HudQuick/Strip.h"
#include "Game/KT1/Core/HudSelect/Select.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/Host/UiLooks.h"
#include "Game/KT1/KT1Register.h"
#include "SoundPlayer.h"
#include "Sounds.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <set>

namespace KT1 {
namespace {

namespace C = Audio::Rules;
namespace M = HudMatch;
namespace U = HudUnits;
using Sounds::At;
using Sounds::Options;
using Sounds::Subject;

constexpr float CHECK = 0.25f;             // DESIGN: seconds between the looks for a ready shot and a full army
constexpr float SHOT_GAP = 1.05f, CAP_GAP = 60.5f;   // DESIGN: without the roster's own values
constexpr float SUMMARY = 10.0f;           // DESIGN: seconds between the debug lines
constexpr int RIGHT = 16;                  // DESIGN: the order option's coded bit
constexpr float LANE_REACH = 1575.0f;        // DESIGN (port 23-001): elmos from the camera a lane pass is heard at (the old hum reach +5%)
constexpr size_t LANE_MOST = 264;            // DESIGN (port 23-001): lane kinds started per viewer across all lanes at once, the rest dropped (the old pool, +8)
constexpr float SHARED_ONE = 0.7f;         // DESIGN (port 23-031): a shared loop's loudness for one unit
constexpr float SHARED_FULL = 8.0f;        // DESIGN: the further units that bring it to full
constexpr float EXPERIMENTAL = 4.0f;       // DESIGN (port 23-024): the experimentals' tier
constexpr int AMOVE = 39404;               // DESIGN: the game's attack-move
constexpr int GUARD_GROUND = 39415;        // DESIGN: the game's guard of a spot
constexpr int PARENTS = 3;                 // DESIGN: a click's element and two above it
constexpr float LEFT = 12.0f, TOP = 240.0f, LINE = 14.0f, TEXT = 12.0f;   // DESIGN: the debug text, pixels

float NodeNumber(const Data::Node* node, float def) {
	return node == nullptr || node->kind != Data::Node::Kind::Number ? def : std::strtof(node->text.c_str(), nullptr);
}

// the orders that are answered (CMD.MOVE, ATTACK, PATROL, FIGHT, GUARD, RECLAIM, REPAIR, CAPTURE, RESURRECT)
bool Answered(int cmd) {
	constexpr int LIST[] = {10, 20, 15, 16, 25, 90, 40, 130, 125, AMOVE, GUARD_GROUND};   // DESIGN: the engine's ids
	return std::find(std::begin(LIST), std::end(LIST), cmd) != std::end(LIST);
}

// the menus run as a game: no ambience and no match voices there (owner 2026-10-28)
bool FrontEnd() { return M::ModOption("frontend") == "1" || M::ModOption("setup_menu") == "1"; }

class SoundManager final: public HudKit::Panel, public CueAudio::Manager, public Sounds::Api {
public:
	SoundManager(): Panel(PanelInfo("SoundManager", "LuaUI/Widgets/snd_manager.lua")) {
		player.onVoice = [this](const Sounds::Voice& v) { lines.push_back(v); };
	}
	~SoundManager() override { Leave(); }

	// CueAudio::Manager: inside the sim step
	void Cue(const Core::Cues::CueEvent& e) override {
		player.CueIn();
		std::string event = e.cue;
		Options o;
		o.variant = e.variant;
		const bool weaponCue = event == "fire" || event == "impact" || event == "weapon_charge" || event == "barrel_start"
			|| event == "barrel_loop" || event == "barrel_stop" || event == "beam_start" || event == "beam_loop" || event == "beam_stop";
		if (o.variant.empty() && weaponCue) {
			const auto facts = SoundReads::Weapon(e.weapon);
			o.variant = C::WeaponVariant(e.weapon > 0 && facts ? &*facts : nullptr);
		}
		if (e.HasUnit()) {
			if (event == "move_start") loops[e.unit] = player.Now() + C::LOOP_DELAY;
			else if (event == "move_stop") loops.erase(e.unit);
			else if (event == "barrel_start") barrelLoops[e.unit] = {player.Now() + C::LOOP_DELAY, o.variant};   // port 23-007: the tracking loop, its variant remembered for its passes
			else if (event == "barrel_stop") barrelLoops.erase(e.unit);
		}
		// the unit's own sound for its layer, else the plain one, never both (DS-000269)
		if (e.HasUnit() && (event == "move_start" || event == "move_stop"))
			event = MoveEventOf(e.unit, event == "move_start" ? "start" : "stop");
		o.at = At{e.pos[0], e.pos[1], e.pos[2]};   // DESIGN: x, y, z
		Subject s;
		// A removed source is not a map point. Player rechecks the viewer's access.
		if (e.HasUnit()) s.unit = e.unit;
		else s = {-1, e.def, e.team, o.at};
		player.Play(event, s, o);
	}
	void Loop(const Core::Cues::CueLoopEvent& e) override {
		// DESIGN (port 23-001): the unit's lane as it now sounds (a new kind replaces the old); the beam is its own
		// count per unit (DESIGN review 23-001: one beam def expiring must not silence another still firing)
		if (e.kind == static_cast<uint8_t>(Core::Cues::Lane::Beam)) {
			if (e.on != 0) ++beamUnits[e.unit];
			else if (auto at = beamUnits.find(e.unit); at != beamUnits.end() && --at->second <= 0) beamUnits.erase(at);
			return;
		}
		if (e.on != 0) laneOf[e.unit] = e.kind;
		else laneOf.erase(e.unit);
	}
	void Resume(const Core::Cues::LoopOn& loop) override {
		using Kind = Core::Cues::LoopOn::Kind;
		if (loop.kind == Kind::Move) loops[loop.unit] = player.Now();   // no start one-shot to wait for
		else if (loop.kind == Kind::Lane) laneOf[loop.unit] = loop.lane;
		else if (loop.kind == Kind::Beam) ++beamUnits[loop.unit];
		else {
			const auto facts = SoundReads::Weapon(loop.weapon);
			barrelLoops[loop.unit] = {player.Now(), C::WeaponVariant(loop.weapon > 0 && facts ? &*facts : nullptr)};
		}
	}
	void Alert(const Core::Cues::CueAlertEvent& e) override {
		if (!M::FullView() && e.allyTeam != M::MyAllyTeam()) return;
		Audio::AlertRequest r{e.kind, {}, {}};
		if (e.severity[0] != 0) r.severity = e.severity;
		if (e.HasPosition()) r.position = Audio::AlertPosition{e.x, e.z};
		Request(r);
	}

	// Sounds::Api
	void Play(const std::string& event, const Subject& s, const Options& o) override { player.Play(event, s, o); }
	void Warn(const std::string& kind) override { Request({kind, {}, {}}); }

protected:
	bool Ready() const override { return loaded || (!failed && const_cast<SoundManager*>(this)->Load()); }
	HudKit::Entry Doors() const override {
		return {-30, {   // DESIGN: the widget's layer. KT1 lint: allow frame-literal (a widget layer)
			{"lua", "sound", ""},
			{"start", "", "begin"},
			{"step", "", "", {"hudModal.Top", "tut.Prompt"}},
			{"callin", "UnitCreated", "created"},
			{"callin", "UnitFinished", "finished"},
			{"callin", "RenderUnitDestroyed", "removed"},
			{"callin", "UnitDestroyed", "destroyed", {"strategic.ownsCommanderCue"}},
			{"callin", "SelectionChanged", "selected"},
			{"callin", "UnitCommand", "order", {"~6"}},
			{"callin", "UnitEnteredLos", "seen"},
			{"callin", "GameStart", "begin"},
			{"callin", "GameOver", "over"},
			{"callin", "DrawScreen", "draw"},
			{"api", "soundNative.QuietSelection", "quietselection"},
			{"api", "soundNative.Play", "play"},
			{"api", "soundNative.Alert", "alert"},
			{"shutdown", "", "end"},
		}};
	}
	void Attach() override {
		OnDocument("click", [this](const std::vector<std::string>& classes) {
			for (size_t i = 0; i < classes.size() && i < PARENTS; ++i) {
				if (!C::ButtonClass(classes[i])) continue;
				player.Play("ui_click");
				return;
			}
		});
		OnDocument("mouseover", [this](const std::vector<std::string>& classes) {
			if (!classes.empty() && C::ButtonClass(classes[0]) && classes[0].find("hit") == std::string::npos) player.Play("ui_hover");
		});
	}
	void Taken() override {
		selection = {};
		// DS-000184: SetManager gives back the loops that are on, as after a load; none is held twice
		loops.clear();
		laneOf.clear();
		beamUnits.clear();
		barrelLoops.clear();
		CueAudio::SetManager(this);
		Sounds::Current() = this;
		for (const auto& [event, cut]: {std::pair{"fire", cuts.fire}, std::pair{"impact", cuts.impact}})
			CueAudio::SetZoomCut(event, static_cast<float>(cut.value_or(0.0)));
		player.debug = M::ModOption("snd_debug") == "1";
		Sliders();
		if (M::Frame() > 0 && !FrontEnd()) player.StartAmbience();
	}
	void Released() override { Leave(); }

	void Update(float dt) override {
		player.SetPaused(!player.Over() && M::Paused() && !FrontEnd());
		const float now = player.Now();
		CueAudio::TakeKept([this](const std::string& event, unsigned n) { player.Held(event, n); });
		prompt = ArgString(1);
		Sliders();
		extraVoices = ProfileIs("extravoices", true);   // unset: off, as the original (ui-scan UI25)
		Modal(ArgString(0));
		if (player.Paused()) return;
		if (!player.Over()) Throttles(now);
		for (const auto& row: hudAlertFeed) HudAlert(row);
		hudAlertFeed.clear();
		Tutorial();
		Tell(result.Step(M::Spectating(), M::MyTeam(), [](int army) {
			const auto facts = M::Army(army);
			return facts && facts->dead;
		}));
		queue->Step();
		if (!player.Over()) {
			player.Ambience(now);
			const bool every = UiLooks::Light() == UiLooks::PLAIN;
			if (every || turn.Take(now)) {
				const float due = every ? now : now + C::LookTurn::AHEAD;
				MoveLoops(now, due);
				LaneLoops(now, due);
				BarrelLoops(now, due);
			}
		}
		Subtitles();
		if (player.debug && now - summary > SUMMARY) {
			summary = now;
			LOG("[SND] %s", player.Overlay(now).front().c_str());
		}
	}
	int Event(const std::string& name) override {
		if (name == "created") {
			if (!ArgNil(3) && ArgNumber(3) > 0.0f) player.Play("build_start", Unit(0));   // DESIGN: argument place
		} else if (name == "finished") player.Play("build_end", Unit(0));
		else if (name == "removed") Removed(static_cast<int>(ArgNumber(0)));
		else if (name == "destroyed") Destroyed(ArgBool(0), static_cast<int>(ArgNumber(1)));
		else if (name == "selected") Selected();
		else if (name == "quietselection") selection.Quiet(M::Selection());
		else if (name == "order") Order();
		else if (name == "seen") Spotted(static_cast<int>(ArgNumber(0)));
		else if (name == "begin") {
			if ((M::Frame() > 0 || begun) && !FrontEnd()) player.StartAmbience();
			const bool started = begun;
			begun = true;                          // the second one is the match's start
			player.GameOver(false);
			result = {};
			if (started && !FrontEnd()) player.Play("match_rumble");   // PARITY: once, before the camera goes to the commander
		} else if (name == "over") Over();
		else if (name == "draw") Draw();
		else if (name == "play") return PlayFromLua();
		else if (name == "alert") {
			Audio::AlertRequest r{ArgString(0), {}, {}};
			if (!ArgString(1).empty()) r.severity = ArgString(1);
			if (!ArgNil(2) && !ArgNil(3)) r.position = Audio::AlertPosition{ArgNumber(2), ArgNumber(3)};   // DESIGN: argument places
			Request(r);
		} else if (name == "end") {
			player.Summary();
			Leave();
		}
		return 0;
	}

private:
	bool Load() {
		failed = !player.Load();
		if (failed) return false;
		loaded = true;
		const auto* table = HudData::Table("gamedata/sound_events");
		cuts = Audio::SoundZoomCuts(*table);
		float shotGap = SHOT_GAP, capGap = CAP_GAP;
		if (const auto* roster = HudData::Table("gamedata/snd_roster")) {
			shotGap = NodeNumber(roster->Find("shot_gap_s"), shotGap);
			capGap = NodeNumber(roster->Find("cap_gap_s"), capGap);
			unitKeys = C::ReadUnitKeys(*roster);
		}
		throttle = std::make_unique<Audio::VoiceThrottle>(shotGap, capGap);
		if (const auto* values = HudData::Table("gamedata/cmd_values"))
			if (const auto* shot = values->Find("shot")) shotMin = NodeNumber(shot->Find("min_stored"), -1.0f);   // negative: none
		if (const auto* script = HudData::Table("gamedata/tut_script"))
			if (const auto* list = script->Find("steps"))
				for (const auto& step: list->items) steps.push_back(step.Find("id") == nullptr ? std::string() : step.Find("id")->text);
		auto lang = M::Config("i18n_lang");
		for (const auto& code: {std::string("en"), lang.empty() ? std::string("en") : lang})
			if (const auto* texts = HudData::Table("strings/voice_" + code))
				for (size_t i = 0; i < texts->keys.size(); ++i) captions[texts->keys[i]] = texts->items[i].text;
		Audio::AlertHooks hooks;
		hooks.now = [this] { return static_cast<double>(player.Now()); };   // KT1 lint: allow double (the alert queue's clock)
		hooks.play = [this](const Audio::AlertEntry& e) -> std::optional<double> {   // KT1 lint: allow double (the alert queue's clock)
			Options o;
			o.faction = player.TeamFaction(M::MyTeam());
			return player.Play(e.event.value_or(std::string()), {}, o).value_or(0.0f);
		};
		hooks.transmission = [] { return M::IsOne(M::GameParam("transmission")); };
		hooks.sanitize = [this](const Audio::AlertPosition& p) -> std::optional<Audio::AlertPosition> {
			const auto x = static_cast<float>(p.x), z = static_cast<float>(p.z);
			return player.Visible({x, U::Height(x, z), z}, -1) ? std::optional(p) : std::nullopt;
		};
		queue = std::make_unique<Audio::AlertQueue>(player.Data().alerts, hooks);
		return true;
	}
	void Leave() {
		CueAudio::ClearManager(this);
		if (Sounds::Current() != this) return;
		player.SetPaused(false);
		Sounds::Current() = nullptr;
		for (const char* event: {"fire", "impact"}) CueAudio::SetZoomCut(event, 0.0f);
	}
	void Request(const Audio::AlertRequest& r) {
		if (!extraVoices && !C::OriginalVoice(r.kind)) return;   // ui-scan UI25: a voice the original never plays
		if (queue) queue->Request(r);
	}
	Subject Unit(int arg) const {
		Subject s;
		s.unit = static_cast<int>(ArgNumber(arg));
		return s;
	}

	// event, unit (0: none), def, team, x, y, z, variant, volume, seen, flat
	int PlayFromLua() {
		enum { EVENT, UNIT, DEF, TEAM, X, Y, Z, VARIANT, VOLUME, SEEN, FLAT };
		Subject s;
		Options o;
		std::optional<At> at;
		if (!ArgNil(X) && !ArgNil(Z)) at = At{ArgNumber(X), ArgNumber(Y), ArgNumber(Z)};
		const int legacyUnit = static_cast<int>(ArgNumber(UNIT));
		if (legacyUnit > 0) s.unit = legacyUnit;   // the Lua API reserves zero for a point
		s.def = static_cast<int>(ArgNumber(DEF));
		s.team = ArgNil(TEAM) ? -1 : static_cast<int>(ArgNumber(TEAM));
		s.at = at;
		o.at = at;
		o.variant = ArgString(VARIANT);
		o.volume = ArgNumber(VOLUME, 1.0f);
		o.seen = ArgBool(SEEN);
		o.flat = ArgBool(FLAT);
		lua_pushboolean(L, player.Play(ArgString(EVENT), s, o).has_value());
		return 1;
	}

	// The unit's death cue; a command unit's goes with its blast's flash, one removed by a script is not heard.
	void Destroyed(bool blastOwnsCommanders, int unit) {
		loops.erase(unit);
		laneOf.erase(unit);
		beamUnits.erase(unit);
		barrelLoops.erase(unit);
		spotted.erase(unit);
		const auto facts = SoundReads::Unit(unit);
		const int def = static_cast<int>(ArgNumber(2));   // DESIGN: definition argument
		const auto* d = U::Find(def);
		if ((blastOwnsCommanders && d != nullptr && d->CommandUnit()) || Sounds::RemovedWithoutBlast(unit)) return;
		// (recheck 02-080 #3) PARITY: Unit.lua plays the killed cue for every death, finished or not; only the animation is gated
		// minor-sounds: the original's three death moments replace the single death cue for units. Killed (health 0) and a
		// structure's explosion are this step (the engine blasts right after UnitDestroyed); destroyed is the unit's removal
		// (RenderUnitDestroyed, after its death animation). Each sounds only where the unit has it (DS-000270).
		// PARITY: Unit.lua OnReclaimed and OnCaptured only Destroy the unit: no cue
		if (!facts || !facts->inSight || facts->def == 0 || facts->removed) return;
		const auto known = SoundReads::Facts(facts->def);
		const C::DeathPlace place{facts->layer, known && known->building,
			known && known->canFly && U::Height(facts->at.x, facts->at.z) < 0.0f};
		const auto sounds = C::DeathSoundsOf(Keys(facts->def), place);
		const Subject who{-1, facts->def, facts->team, facts->at};
		if (!sounds.killed.empty()) player.Play(sounds.killed, who);
		if (sounds.explosion) player.Play("death_explosion", who);
		if (sounds.destroyed) pendingRemoval[unit] = {who, !sounds.killed.empty()};
	}
	// the unit left the game, its death animation done
	void Removed(int unit) {
		const auto it = pendingRemoval.find(unit);
		if (it == pendingRemoval.end()) return;
		Options o;
		o.mapped = !it->second.heard;          // the family's death sounds once per unit
		player.Play("death_destroyed", it->second.who, o);
		pendingRemoval.erase(it);
	}
	void Selected() {
		Core::HudSelect::Units own;
		for (int i = 0; !ArgNil(i); ++i) {
			if (!lua_isnumber(L, FIRST + i)) continue;
			const int unit = static_cast<int>(ArgNumber(i));
			if (U::TeamOf(unit) == M::MyTeam()) own.push_back(unit);
		}
		// PARITY:lua/ui/game/gamemain.lua:697-698 the first unit added sounds, once for each change: its click under its voice
		if (const auto first = selection.Changed(own)) {
			SoundReads::PlaySelect(*first);
			player.Play("ack_select", {*first, 0, -1, {}});
		}
	}
	void Order() {                             // unit, def, team, command, parameters..., the options' bits
		enum { UNIT, DEF, TEAM, COMMAND };
		if (static_cast<int>(ArgNumber(TEAM)) != M::MyTeam()) return;
		const int cmd = static_cast<int>(ArgNumber(COMMAND));
		const int coded = static_cast<int>(lua_tonumber(L, lua_gettop(L)));
		if (!C::UserOrder(coded)) return;
		if (cmd < 0) {
			const auto* d = U::Find(static_cast<int>(ArgNumber(DEF)));
			if (d != nullptr && d->factory) player.Play((coded & RIGHT) != 0 ? "ui_queue_remove" : "ui_queue_add");
			else player.Play("ack_build", Unit(UNIT));
		} else if (Answered(cmd)) player.Play("ack_ok", Unit(UNIT));
	}
	void Over() {
		player.GameOver(true);
		player.SetPaused(false);
		bool won = false;
		for (int i = 0; !ArgNil(i); ++i) won = won || static_cast<int>(ArgNumber(i)) == M::MyAllyTeam();
		Tell(result.Over(M::Spectating(), won));
	}
	void Tell(Audio::MatchResult::Sound sound) {
		if (sound == Audio::MatchResult::Sound::None) return;
		const char* kind = sound == Audio::MatchResult::Sound::Victory ? "victory" : "defeat";
		Request({kind, {}, {}});
		LOG("[SND] my result: %s", kind);
	}

	float SliderValue(const C::Slider& s) {
		const auto value = Profile(("snd_" + s.id).c_str());
		const auto* f = std::get_if<float>(&value);
		if (const auto kept = unmuted.find(s.id); f == nullptr && kept != unmuted.end()) return kept->second;
		const float v = C::SliderVolume(f == nullptr ? std::nullopt : std::optional<float>(*f), SoundReads::ConfigInt(s.cvar, -1), s.def);
		unmuted[s.id] = v;
		return v;
	}
	void Set(const std::string& cvar, float v) { SoundReads::SetConfigInt(cvar, static_cast<int>(std::lround(v))); }
	void Sliders() {
		const auto& data = player.Data();
		for (const auto& s: data.sliders) {
			const float v = SliderValue(s);
			if (const auto a = applied.find(s.id); a != applied.end() && a->second == v) continue;
			applied[s.id] = v;
			if (s.id == "voice") player.voiceEnabled = v > 0.0f;
			Set(s.cvar, v);
			for (const auto& cvar: s.also) Set(cvar, v);
		}
		const auto chosen = ProfileString("snd_density");
		const auto found = data.density.find(chosen.empty() ? data.defaultDensity : chosen);
		player.density = found == data.density.end() ? 1.0f : found->second;
		const auto debug = Profile("snd_debug");
		if (const auto* on = std::get_if<bool>(&debug)) player.debug = *on;
	}
	void Throttles(float now) {
		if (now < checkAt || M::Spectating() || FrontEnd()) return;
		checkAt = now + CHECK;
		const int team = M::MyTeam();
		const auto energy = M::Resources(L, team, false);
		const auto selected = M::Selection();
		const auto shot = SoundReads::SelectedShotUnit(team, selected);
		const bool ready = shot.ready && shotMin >= 0.0f && energy && energy->current >= shotMin;
		if (throttle->Shot(team, shot.unit, ready, now)) Request({"shot_ready", {}, {}});
	}
	void Modal(const std::string& top) {
		switch (modals.Top(top)) {
			case C::Modals::Change::Open: player.Play("ui_open"); break;
			case C::Modals::Change::Close: player.Play("ui_close"); break;
			case C::Modals::Change::None: break;
		}
	}
	void HudAlert(const HudAlertRow& row) {
		const auto kind = C::AlertOfText(row.text);
		if (kind.empty()) return;
		const bool spaced = Core::HudAlerts::SimPaced(kind);
		if (!spaced && !throttle->Lock(M::MyTeam(), kind, player.Now())) return;
		Audio::AlertRequest r{kind, {}, {}, spaced};
		if (const auto s = C::SeverityOfLevel(row.level); !s.empty()) r.severity = s;
		if (row.placed) r.position = Audio::AlertPosition{row.x, row.z};
		Request(r);
	}
	void Tutorial() {
		const auto value = M::GameParam("tut_step");
		const auto* step = std::get_if<float>(&value);
		if (step == nullptr || static_cast<int>(*step) == stepSeen) return;
		stepSeen = static_cast<int>(*step);
		if (stepSeen <= 0 || stepSeen > static_cast<int>(steps.size()) || !M::IsOne(M::GameParam("tut_active"))) return;
		Options o;
		o.cueKey = "shared.tutorial." + steps[stepSeen - 1];
		player.Play("tut_line", {}, o);
	}

	// port 23-024: the first sight of each enemy experimental is announced
	void Spotted(int unit) {
		if (M::Spectating() || FrontEnd()) return;
		const auto facts = U::Seen(unit);
		const auto* d = U::Find(facts.def);
		const auto u = SoundReads::Unit(unit);
		if (d == nullptr || !u || !u->audible || M::Allied(facts.team, M::MyTeam())) return;
		if ((Core::HudQuick::Tier(*d) < EXPERIMENTAL && d->Param("tier") != "S") || spotted.contains(unit)) return;
		if (!throttle->Lock(M::MyTeam(), "experimental", player.Now())) return;
		spotted.insert(unit);
		Request({"experimental", {}, Audio::AlertPosition{u->at.x, u->at.z}});
	}

	// port 23-031: units of a kind share one pass of a loop, from the one nearest the camera; its loudness says how many.
	// A reach over 0 (the lane passes) also bounds the actors, nearest first; a budget over 0 kinds started (one
	// shared across a LaneLoops() sweep) caps what the viewer is started on, per kind actually started.
	// variants (23-007): a unit's own variant for its passes, where its start derived one
	// by: a pass due until then starts now
	void Shared(std::map<int, C::LoopPass>& next, const std::vector<int>& units, const std::string& event, float now, float by, float reach = 0.0f, int* budget = nullptr,
	            const std::map<int, std::string>* variants = nullptr) {
		const auto camera = HudMarks::CameraPos();
		using Group = C::LoopKind;
		const auto read = [&](int unit) -> std::optional<C::Heard> {
			const auto u = SoundReads::Unit(unit);
			if (!u || !u->audible) return std::nullopt;
			const float x = u->at.x - camera.x, y = u->at.y - camera.y, z = u->at.z - camera.z;
			return C::Heard{u->def, x * x + y * y + z * z};
		};
		const auto due = [&](int unit) {       // a kind that waits for its next pass needs no nearest unit
			const int def = SoundReads::KindOf(unit).def;
			return def >= 0 && C::PassDue(next, def, by);
		};
		const auto all = [](int) { return true; };
		const auto looks = UiLooks::Now();
		const auto kinds = looks == UiLooks::PLAIN ? C::GatherKinds(units, reach, all, read) : C::GatherKinds(units, reach, due, read);   // by definition
		if (looks == UiLooks::CHECK) {
			auto plain = C::GatherKinds(units, reach, all, read);
			std::erase_if(plain, [&](const auto& k) { return !C::PassDue(next, k.first, by); });
			UiLooks::Compared("loop kinds", plain == kinds);
		}
		std::vector<std::pair<int, Group>> ordered(kinds.begin(), kinds.end());
		if (reach > 0.0f)
			std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.second.near.distance < b.second.near.distance; });
		for (const auto& [def, g]: ordered) {
			if (!C::PassDue(next, def, by)) continue;
			if (budget != nullptr && *budget <= 0) continue;   // the viewer's lane kinds are all started: this one is dropped
			Options o;
			o.volume = SHARED_ONE + (1.0f - SHARED_ONE) * std::min(1.0f, static_cast<float>(g.count - 1) / SHARED_FULL);
			if (variants != nullptr)
				if (const auto v = variants->find(g.near.unit); v != variants->end()) o.variant = v->second;
			if (event == "build_loop")
				if (const auto* key = player.BuildLoopKey(def)) o.cueKey = *key;
			const auto length = player.Play(event, {g.near.unit, 0, -1, {}}, o);
			if (budget != nullptr && length) --*budget;   // one kind started, whoever's sweep it was in
			next[def] = C::SchedulePass(now, length);
		}
	}
	const C::UnitKeys& Keys(int def) {
		if (const auto at = keysOf.find(def); at != keysOf.end()) return at->second;
		const auto facts = SoundReads::Facts(def);
		const auto row = facts ? unitKeys.find(facts->ecoCode) : unitKeys.end();
		return keysOf[def] = row != unitKeys.end() ? row->second : C::DefaultUnitKeys(facts.value_or(C::UnitFacts{}));
	}
	std::string MoveEventOf(int unit, std::string_view what) {
		const auto u = SoundReads::Unit(unit);
		return u && u->def != 0 ? C::MoveEvent(Keys(u->def), what, u->layer) : C::MoveEvent({}, what, {});
	}
	// whether a move loop of this kind may start now, on any layer the unit could be on
	bool MoveDue(int def, float now) {
		static constexpr const char* LAYERS[] = {"", "land", "water", "sub", "seabed"};   // SoundReads::UnitAt's
		for (const char* layer: LAYERS)
			if (C::PassDue(moveNext[def == 0 ? C::MoveEvent({}, "loop", {}) : C::MoveEvent(Keys(def), "loop", layer)], def, now)) return true;
		return false;
	}
	// moving units' loops: short passes, each after the last, until they stop
	void MoveLoops(float now, float by) {
		const auto looks = UiLooks::Now();
		std::map<std::string, std::vector<int>> moving;   // by event: the layer's own loop or the plain one
		std::map<int, bool> due;                          // by definition, for this look
		bool same = true;
		std::erase_if(loops, [&](const auto& l) {
			const auto kind = SoundReads::KindOf(l.first);
			if (!kind.alive) return true;
			if (by < l.second) return false;
			if (looks != UiLooks::PLAIN) {                // most frames no kind of an army starts a pass
				bool starts = false;
				if (kind.def >= 0) {
					const auto [at, unknown] = due.try_emplace(kind.def, false);
					if (unknown) at->second = MoveDue(kind.def, by);
					starts = at->second;
				}
				if (looks == UiLooks::CHECK) {
					const auto u = SoundReads::Unit(l.first);
					const bool plain = u && u->audible && C::PassDue(moveNext[MoveEventOf(l.first, "loop")], u->def, by);
					same = same && (u ? u->def : -1) == kind.def && (starts || !plain);
				}
				if (!starts) return false;
			}
			const auto event = MoveEventOf(l.first, "loop");
			// a kind with a sound of its own on some layer: the one it is on now may still wait
			if (looks == UiLooks::PLAIN || C::PassDue(moveNext[event], kind.def, by)) moving[event].push_back(l.first);
			return false;
		});
		if (looks == UiLooks::CHECK) UiLooks::Compared("move loops", same);
		for (const auto& [event, units]: moving) Shared(moveNext[event], units, event, now, by);
	}
	// port 23-001: the units sounding one lane (a unit gone from the world leaves its lane here; a late joiner
	// starts with none, as with the build loops before)
	// one shared pass per lane, exactly like the build loops were; the sim's lanes replace the old structure scan.
	// The budget is the viewer's pool: kinds still sounding (a pass time still in the future, in any lane) are
	// charged against it first, so at most LANE_MOST lane kinds sound at once however often the sweep retries.
	void LaneLoops(float now, float by) {
		static constexpr const char* EVENTS[] = {"", "active_loop", "build_loop", "capture_loop",
		                                         "reclaim_loop", "enhance_loop", "teleport_loop"};
		int sounding = 0;
		for (uint8_t kind = 1; kind <= 7; ++kind)
			for (const auto& pass : laneNext[kind]) sounding += pass.second.Sounding(now) ? 1 : 0;
		int budget = std::max(0, static_cast<int>(LANE_MOST) - sounding);
		const auto groups = C::LoopGroups(laneOf, beamUnits, [](int id) { return U::Valid(id); });
		for (uint8_t kind = 1; kind <= 6; ++kind)
			Shared(laneNext[kind], groups[kind], EVENTS[kind], now, by, LANE_REACH, &budget);
		Shared(laneNext[7], groups.back(), "beam_loop", now, by, LANE_REACH, &budget);
	}
	// port 23-007: units tracking a target are heard while they track
	void BarrelLoops(float now, float by) {
		std::erase_if(barrelLoops, [](const auto& l) { return !U::Valid(l.first); });
		std::vector<int> tracking;
		std::map<int, std::string> variants;
		const bool some = UiLooks::Now() == UiLooks::SHORT;   // only kinds that may start a pass now
		for (const auto& [unit, start] : barrelLoops)
			if (by >= start.from && (!some || C::PassDue(barrelNext, SoundReads::KindOf(unit).def, by))) { tracking.push_back(unit); variants[unit] = start.variant; }
		Shared(barrelNext, tracking, "barrel_loop", now, by, 0.0f, nullptr, &variants);
	}

	std::string Caption(const std::string& key) const {
		const auto found = captions.find(key);
		return found == captions.end() ? std::string() : found->second;
	}
	void Subtitles() {                         // lines that started outside this step wait for it
		for (const auto& v: lines) {
			auto text = v.key.empty() ? std::string() : Caption("voice." + v.key);
			if (v.key.rfind("shared.tutorial.", 0) == 0 && !prompt.empty()) text = prompt;
			if (text.empty()) text = C::Caption(v.event);
			const auto seconds = Caption("voice." + v.key + ".seconds");
			const float length = seconds.empty() ? v.seconds : std::strtof(seconds.c_str(), nullptr);
			Call("WG.soundVoice", {Caption("voice." + v.key + ".speaker"), text, length});
		}
		lines.clear();
	}
	void Draw() {
		if (!player.debug) return;
		float y = HudKit::ViewSize().height - TOP;
		for (const auto& line: player.Overlay(player.Now())) {
			HudDraw::Text(line, LEFT, y, TEXT, {1, 1, 1, 1});   // DESIGN: white
			y -= LINE;
		}
		HudDraw::End();
	}

	Sounds::Player player;
	bool extraVoices = false;
	Audio::ZoomCuts cuts;
	std::unique_ptr<Audio::VoiceThrottle> throttle;
	std::unique_ptr<Audio::AlertQueue> queue;
	std::vector<Sounds::Voice> lines;
	std::map<std::string, std::string> captions;
	std::vector<std::string> steps;            // the tutorial's
	C::LookTurn turn;                          // the loops' looks, with KT1HudLight
	std::map<int, float> loops;                // unit -> when its move loop starts
	std::map<std::string, std::map<int, C::LoopPass>> moveNext;   // event -> definition -> the move loop's next pass
	std::map<std::string, C::UnitKeys> unitKeys;   // by unit code, gamedata/snd_roster
	std::map<int, C::UnitKeys> keysOf;         // by definition, as met
	std::array<std::map<int, C::LoopPass>, 8> laneNext;   // lane kind -> definition -> its next pass
	std::map<int, uint8_t> laneOf;             // unit -> the lane kind it sounds (the beam has its own set)
	std::map<int, int> beamUnits;              // unit -> beam loops sounding on it (one per firing beam def)
	struct LoopUnit { float from = 0.0f; std::string variant; };   // port 23-007: a tracking unit's start and its derived variant
	std::map<int, LoopUnit> barrelLoops;      // port 23-007: tracking units -> when their loop starts, with the variant
	std::map<int, C::LoopPass> barrelNext;          // definition -> the barrel loop's next pass
	std::set<int> spotted;                     // enemy experimentals already announced
	struct Pending { Subject who; bool heard = false; };   // minor-sounds: a dying unit's destroyed cue, played at its removal
	std::map<int, Pending> pendingRemoval;
	Core::HudSelect::SelectionCue selection;
	std::map<std::string, float> applied, unmuted;   // by slider; unmuted: before a pause
	Audio::MatchResult result;
	C::Modals modals;
	std::string prompt;
	float shotMin = -1.0f, checkAt = 0.0f, summary = 0.0f;
	int stepSeen = 0;
	bool loaded = false, failed = false, begun = false;
};

} // namespace

KT1_REGISTER_SYSTEM(SoundManager, 8094, SoundManager)

} // namespace KT1
