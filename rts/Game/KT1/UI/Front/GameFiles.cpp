/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "GameFiles.h"

#include "FrontScreens.h"

#include "Game/GameVersion.h"
#include "Game/KT1/Core/Front/Demo.h"
#include "Game/KT1/Core/Front/Saves.h"
#include "Game/KT1/Core/HudSpecbar/Replay.h"
#include "Game/KT1/Host/HudMatchReads.h"
// KT1 lint: allow draw-sim-include the game's name, fixed before the match
#include "Sim/Misc/ModInfo.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace KT1::Front {
namespace {

namespace F = Core::Front;
namespace M = HudMatch;

constexpr float NOTE_WAIT = 10.0f;            // DESIGN: seconds for the save's file to appear before it counts as failed
constexpr float CHAIN_WAIT = 2.0f;            // DESIGN: seconds, the engine writes the save a moment later
constexpr float LONG = 30.0f;                 // KT1 lint: allow frame-literal seconds a restart's toast stays
constexpr float SAVED = 3.0f, PICK = 2.0f;    // DESIGN: seconds of the toasts
constexpr size_t MOST = 30;                   // KT1 lint: allow frame-literal recordings the dialog lists
constexpr const char* OTHER_BUILD = "This saved game was made with a different version of the game and cannot be loaded. Saved games only load with the version that wrote them.";
constexpr const char* SSF = ".ssf";

std::string Cut(const std::string& path, const std::string& end) {
	auto name = path.substr(path.find_last_of("/\\") + 1);
	if (name.ends_with(end)) name.resize(name.size() - end.size());
	return name;
}
std::string Beside(const std::string& save, const char* end) { return save.substr(0, save.size() - std::string(SSF).size()) + end; }
std::string UserPath(const std::string& file) {
	return dataDirsAccess.LocateFile(file, FileQueryFlags::WRITE);
}
F::SaveNote Mine() {
	const auto build = Facts::Build();
	return {modInfo.humanName, build.describe.empty() ? Facts::GameVersion() : build.describe, SpringVersion::GetFull()};
}

} // namespace

// Relative raw scans merge every installed data directory, but deletion and playback target the write folder.
static std::vector<std::string> UserFiles(const std::string& dir, const char* pattern, const std::string& recording = {}) {
	const auto folder = UserPath(dir);
	if (folder.empty()) return {};
	return F::DialogFiles(dir, CFileHandler::DirList(folder, pattern, SPRING_VFS_RAW, false), recording);
}

std::vector<std::string> UserRecordings() {
	return UserFiles("demos/", "*.sdfz", M::DemoName());
}

std::vector<GameFiles::File> GameFiles::Saves() {
	std::vector<File> out;
	for (const auto& f: UserFiles("Saves/", "*.ssf")) out.push_back({f, Cut(f, SSF)});
	std::stable_sort(out.begin(), out.end(), [](const File& a, const File& b) { return F::Lower(a.name) < F::Lower(b.name); });
	return out;
}
// the note beside it (Q79 5a, Q128): an engine save loads only in the build that wrote it
bool GameFiles::Fits(const File& f) { return Mine().Fits(Facts::Read(UserPath(Beside(f.path, ".meta.lua")), SPRING_VFS_RAW)); }
unsigned GameFiles::Written(const std::string& file) {
	const auto at = UserPath(file);
	return FileSystem::FileExists(at) ? FileSystem::GetFileModificationTime(at) : 0;
}
// a save's date, and whether this version can load it
std::string GameFiles::Detail(const File& f) {
	if (!f.path.ends_with(SSF)) return {};
	const std::time_t when = Written(f.path);
	char day[32] = {};   // DESIGN: room for the date
	if (const auto* t = std::localtime(&when); t != nullptr && when != 0) std::strftime(day, sizeof(day), "  %Y-%m-%d %H:%M", t);
	return std::string(day) + (Fits(f) ? std::string() : "  (" + T("game.other_version") + ")");
}

void GameFiles::Update(float dt) {
	for (auto it = notes.begin(); it != notes.end();) {
		it->second.left -= dt;
		const auto& request = *it->second.request;
		const bool made = request.status == F::SaveRequest::Status::Saved;
		const bool failed = request.Failed(it->second.left <= 0.0f);
		if (made) {
			host.Echo("note written for save " + it->first);
			host.Toast(T("game.saved_as", One(it->first)), SAVED);
		} else if (failed) {
			host.Echo("save " + it->first + " failed: could not finish writing the save");
			chain = {};   // leaving now would lose the game
			Say("game.save_title", T("game.save_failed", One(it->first)));
		}
		it = made || failed ? notes.erase(it) : std::next(it);
	}
	if (!chain || !notes.empty()) return;
	chainLeft -= dt;
	if (chainLeft <= 0.0f) std::exchange(chain, {})();
}

void GameFiles::Save(const std::string& name, Fn after) {
	if (!notes.empty()) return host.Toast(T("game.save_failed", One(name)), PICK);
	host.Remember("lastSave", Value(name));
	auto request = F::SaveRequest::Prepare("Saves/" + name + SSF);
	request->note = Mine().Write();
	notes[name] = {NOTE_WAIT, request};
	host.Ask("save", {Value(name)});           // with the interface's own state (ui_save_state.lua)
	host.Echo("saving " + name);
	if (!after) return;
	chain = std::move(after);
	chainLeft = CHAIN_WAIT;
}
bool GameFiles::CheckName() {
	const auto* e = host.El("ig-save-name");
	typed = e == nullptr ? std::string() : Core::HudKit::Trim(e->GetAttribute<Rml::String>("value", ""));
	const auto why = F::Saves::Wrong(typed);
	const char* key = why == "empty" ? "game.name_enter" : why == "long" ? "game.name_long" : why == "reserved" ? "game.name_reserved" : "game.name_chars";
	if (auto* m = host.El("ig-save-msg")) m->SetInnerRML(why.empty() ? std::string() : TE(key));
	return why.empty();
}
// opens a dialog that holds the name box; Enter presses its primary button
void GameFiles::NameDialog(Dialog d, const std::string& start) {
	d.html += "<div class=\"fe-dlg-text\">" + T("game.save_name") + "</div><input id=\"ig-save-name\" type=\"text\" maxlength=\"30\" value=\"\"/><div class=\"fe-warn\" id=\"ig-save-msg\"></div>";
	host.Open(std::move(d));
	host.TextInput("ig-save-name", start, [](const std::string&) {});
	auto* input = host.El("ig-save-name");
	Listen(input, "change", [this](Rml::Event& e) {
		if (!e.GetParameter("linebreak", false)) return;
		host.BlurText();
		host.DialogKey(Key::ENTER);
	});
	if (input != nullptr) input->Focus();
}
void GameFiles::SaveDialog(Fn after) {
	saveAfter = std::move(after);
	saveName = host.Recall("lastSave").Str("skirmish");
	files = Saves();
	sel = -1;
	ShowSave();
}
// the saves there are: a click takes its name, and it can be deleted from here
void GameFiles::ShowSave() {
	saving = true;
	if (sel >= 0 && sel < static_cast<int>(files.size())) saveName = files[sel].name;
	const auto save = [this] {
		const auto list = Saves();
		const auto entry = std::find_if(list.begin(), list.end(), [this](const File& f) { return F::Lower(f.name) == F::Lower(typed); });
		if (entry == list.end()) return Save(typed, saveAfter);
		host.Confirm(T("game.overwrite_title"), T("game.overwrite_text", One(entry->name)), T("game.replace"),
			[this, existing = entry->name] { Save(existing, saveAfter); });
	};
	Dialog d;
	d.title = T("game.save_title");
	d.html = List("ig-sv", "game.no_saves", &GameFiles::ShowSave);
	d.buttons.push_back({.label = T("game.save"), .primary = true, .fn = save, .before = [this] { return CheckName(); }});
	if (!files.empty()) d.buttons.push_back({.label = T("game.delete"), .fn = [this] { Picked(&GameFiles::AskDelete); }});
	d.buttons.push_back({.label = T("game.cancel"), .cancel = true, .fn = [this] { if (saveAfter) host.Echo("save cancelled: the chain is dropped"); }});
	NameDialog(std::move(d), saveName);
}

void GameFiles::SaveReplayDialog() {
	Dialog d;
	d.title = T("game.save_replay");
	d.buttons.push_back({.label = T("game.save"), .primary = true, .fn = [this] { KeepReplay(typed); }, .before = [this] { return CheckName(); }});
	d.buttons.push_back({.label = T("game.cancel"), .cancel = true});
	NameDialog(std::move(d), F::Saves::ReplaySuggestion(M::MapName()));
}
void GameFiles::KeepReplay(const std::string& name) {
	if (!M::Replay()) {   // the recording is written when the match ends: the replay list shows it under this name
		const auto demo = M::DemoName();
		if (demo.empty()) return Say("game.save_replay", T("game.replay_failed"));
		const Value& kept = host.Recall("replayNames");
		Value labels = kept.IsTable() ? kept : Value::Table();
		labels.Set(Value(demo), Value(name));
		host.Remember("replayNames", labels);
		host.Echo("recording " + demo + " named " + name);
		return host.Toast(T("game.replay_named", One(name)), SAVED);
	}
	const std::filesystem::path from = M::LocalReplay();
	if (from.empty()) return Say("game.save_replay", T("game.replay_failed"));
	std::error_code failed;
	const auto to = from.parent_path() / (name + ".sdfz");
	const bool made = std::filesystem::copy_file(from, to, std::filesystem::copy_options::none, failed);
	host.Echo(std::string(made ? "replay copied as " : "replay not copied as ") + name);
	if (!made) return Say("game.save_replay", T("game.replay_failed"));
	host.Toast(T("game.replay_named", One(name)), SAVED);
}

std::string GameFiles::List(const char* prefix, const char* none, void (GameFiles::*show)()) {
	std::string t = "<div class=\"fe-list\" style=\"height: 260dp;\">";
	if (files.empty()) t += "<div class=\"fe-item dim\">" + T(none) + "</div>";
	for (int i = 0; i < static_cast<int>(files.size()); ++i) {
		const auto id = prefix + std::to_string(i + 1);
		t += std::string("<div class=\"fe-item") + (i == sel ? " current" : "") + "\" id=\"" + id + "\">" + Esc(files[i].name) + Esc(Detail(files[i])) + "</div>";
		host.box.On(id, [this, i, show] {
			sel = i;
			host.Close();
			(this->*show)();
		});
	}
	return t + "</div>";
}
void GameFiles::Say(const char* title, const std::string& text) {
	Dialog d;
	d.title = T(title);
	d.text = text;
	d.buttons.push_back({.label = T("game.close"), .primary = true, .cancel = true});
	host.Open(std::move(d));
}
void GameFiles::Picked(void (GameFiles::*run)(const File&)) {
	if (sel < 0 || sel >= static_cast<int>(files.size())) return host.Toast(T("game.pick_save"), PICK);
	const File f = files[sel];
	(this->*run)(f);
}
// UI-358: omitted names use the quick slot. A named overwrite and any load go through the menu safeguards.
void GameFiles::ChatSlot(bool save, const std::string& slot) {
	const std::string name = slot.empty() ? F::QUICK_SAVE : slot;
	if (!F::Saves::Wrong(name).empty())
		return host.Toast(T("game.name_chars"), PICK);
	if (save && slot.empty()) return Save(name);
	const auto list = Saves();
	const auto entry = std::find_if(list.begin(), list.end(), [&](const File& f) { return F::Lower(f.name) == F::Lower(name); });
	if (!save) {
		if (entry == list.end()) return host.Toast("No save named " + name + ".", PICK);
		return AskLoad(*entry);
	}
	if (entry == list.end()) return Save(name);
	host.Confirm(T("game.overwrite_title"), T("game.overwrite_text", One(entry->name)), T("game.replace"),
		[this, existing = entry->name] { Save(existing); });
}
void GameFiles::LoadDialog() {
	saving = false;
	files = Saves();
	sel = -1;
	ShowLoad();
}
void GameFiles::ShowLoad() {
	Dialog d;
	d.title = T("game.load_title");
	d.html = List("ig-ld", "game.no_saves", &GameFiles::ShowLoad) + "<div class=\"fe-note\">" + T("game.load_note") + "</div>";
	d.buttons.push_back({.label = T("game.load"), .primary = true, .fn = [this] { Picked(&GameFiles::AskLoad); }});
	d.buttons.push_back({.label = T("game.delete"), .fn = [this] { Picked(&GameFiles::AskDelete); }});
	d.buttons.push_back({.label = T("game.cancel"), .cancel = true});
	host.Open(std::move(d));
}
void GameFiles::AskLoad(const File& f) {
	host.Confirm(T("game.load_title"), T("game.load_confirm", One(f.name)), T("game.load"), [this, f] {
		Load(f.path);
	});
}
void GameFiles::AskDelete(const File& f) {
	host.Confirm(T("game.delete_title"), T("game.delete_confirm", One(f.name)), T("game.delete"), [this, f] { Delete(f); });
}
void GameFiles::Delete(const File& f) {
	if (!notes.empty()) return host.Toast(T("game.save_title"), PICK);
	const bool removed = F::Saves::Remove(f.path, [](const std::string& file, bool required) {
		const auto at = UserPath(file);
		if (at.empty()) return false;
		if (!FileSystem::FileExists(at)) return !required;
		return FileSystem::DeleteFile(at);
	});
	if (!removed) host.Toast(T("game.delete_failed", One(f.name)), SAVED);
	if (saving) SaveDialog(std::move(saveAfter));
	else LoadDialog();
}
void GameFiles::Load(const std::string& file) {
	if (!notes.empty()) return host.Toast(T("game.save_title"), PICK);
	const auto path = UserPath(file);
	if (path.empty() || path.find_first_of(";\r\n") != std::string::npos || !FileSystem::FileExists(path))
		return Say("game.load_title", T("game.no_saves"));
	const File f{file, Cut(file, SSF)};
	if (!Fits(f)) {
		host.Echo("save " + f.name + " is from another build");
		return Say("game.load_title", OTHER_BUILD);
	}
	host.Echo("loading save " + f.name);
	host.Toast(T("game.loading"), LONG);
	// under another name the client joins as a new player, and the server ignores its speed commands
	std::string player;
	if (const auto ui = Facts::Read(Beside(path, ".ui.lua"), SPRING_VFS_RAW)) if (const auto t = F::LuaReader::Read(*ui)) player = t->At(Value("player")).Str();
	if (const auto me = M::Player(M::MyPlayer()); player.empty() && me) player = me->name;
	host.Restart("load", "app.loading_save", "[GAME]\n{\n\tSaveFile=" + path + ";\n\tIsHost=1;\n" + (player.empty() ? std::string() : "\tMyPlayerName=" + player + ";\n") + "}\n");
}

bool GameFiles::RestartReplay(int seconds, bool paused) {
	return StartReplay(M::LocalReplay(), seconds, paused);
}
bool GameFiles::StartReplay(const std::string& path, int seconds, bool paused) {
	if (!Core::HudSpecbar::Startable(path)) {
		host.Toast(T("game.no_setup"), SAVED);
		return false;
	}
	M::SetConfig("KardashevReplayPath", path);
	M::SetConfig("KardashevReplaySeek", seconds < 0 ? std::string() : std::to_string(seconds) + (paused ? ";1" : ";0"));
	host.Echo("restarting replay " + path + (seconds < 0 ? std::string() : " to " + std::to_string(seconds) + " s"));
	host.Toast(T("replays.opening"), LONG);
	host.Restart("replay", "app.loading_replay", "[GAME]\n{\n\tDemoFile=" + path + ";\n}\n");
	return true;
}
void GameFiles::ReplayDialog() {
	files.clear();
	sel = -1;
	for (const auto& f: UserRecordings()) files.push_back({f, Cut(f, ".sdfz")});
	std::stable_sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.name > b.name; });   // the name starts with the date
	if (files.size() > MOST) files.resize(MOST);
	const Value labels = host.Recall("replayNames");
	for (auto& file: files) {
		const auto label = labels.At(Value(file.name + ".sdfz")).Str();
		if (!label.empty()) file.name = label + "  (" + file.name + ")";
	}
	ShowReplays();
}
void GameFiles::ShowReplays() {
	Dialog d;
	d.title = T("game.load_replay");
	d.html = List("ig-rp", "replays.none", &GameFiles::ShowReplays);
	d.buttons.push_back({.label = T("replays.watch"), .primary = true, .fn = [this] { Watch(); }});
	d.buttons.push_back({.label = T("game.cancel"), .cancel = true});
	host.Open(std::move(d));
}
void GameFiles::Watch() {
	if (sel < 0 || sel >= static_cast<int>(files.size())) return;
	const auto file = files[sel].path;
	const auto info = ReadDemo(UserPath(file));
	if (!info) return Say("game.load_replay", T("replays.cannot_watch_game", One("?")));
	// MCH-008 v1: the recorded stamps decide, as in the replay browser
	const auto allowText = M::Config("DisableDemoVersionCheck");
	const bool allow = allowText == "1" || F::Lower(allowText) == "true";
	const auto verdict = F::Decide(info->engine, info->game, SpringVersion::GetSync(), modInfo.humanName + " " + modInfo.version, allow, info->amounts);
	if (verdict.outcome == F::DemoDecision::Outcome::Refuse) {
		if (verdict.failed == "game") return Say("game.load_replay", T("replays.cannot_watch_game", One(info->game)));
		if (verdict.failed == "amounts") return Say("game.load_replay", T("replays.cannot_watch_amounts"));
		const std::string stamp = info->engine.empty() ? "?" : info->engine;
		return Say("game.load_replay", T("replays.cannot_watch", One(stamp)));
	}
	if (!info->map.empty() && !Facts::Installed(info->map)) return Say("game.load_replay", T("replays.cannot_watch_map", One(info->map)));
	if (const char* key = SaveMissing(*info); *key != '\0') return Say("game.load_replay", T(key));
	M::SetConfig("KardashevReplayFile", file);
	M::SetConfig("KardashevReplayVersion", verdict.played);
	StartReplay(UserPath(file), -1, false);
}

} // namespace KT1::Front
