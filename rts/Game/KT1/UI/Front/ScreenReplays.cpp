/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The replay browser (code/LuaUI/frontend/screens/replays.lua): the recordings of the write folder, what each says of itself,
// Watch, Rename (a label in the profile) and Delete.

#include "FrontScreens.h"
#include "GameFiles.h"

#include "Game/GameVersion.h"
#include "Game/KT1/Core/Front/Demo.h"
#include "Game/KT1/Core/Front/ReplayStamp.h"
#include "Game/KT1/Core/Front/ResumedFrom.h"
#include "Game/KT1/Host/HudMatchReads.h"
// KT1 lint: allow draw-sim-include the game's name, fixed before the match
#include "Sim/Misc/ModInfo.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/DataDirLocater.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"
#include "System/LoadSave/LoadSaveHandler.h"
#include "System/Platform/Misc.h"

#include <zlib.h>

#include "Game/KT1/Core/Common/Utf8File.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>

namespace KT1::Front {
namespace {

namespace F = Core::Front;

constexpr size_t HEADERS = 40;               // DESIGN: the newest; a file is read whole
constexpr size_t HEAD_BYTES = 1 << 17;       // DESIGN: the header and the start script
constexpr size_t LABEL = 40;                 // DESIGN: letters of a label
constexpr int NEAR = 180;                    // DESIGN: a marker's start within 3 minutes
constexpr int MINUTE = 60;   // DESIGN: seconds
constexpr float OPENING = 30.0f;             // KT1 lint: allow frame-literal seconds the toast stays
struct Column { const char* key; int width; };
constexpr Column COLUMNS[] = {{"replays.col_date", 190}, {"replays.col_map", 260}, {"replays.col_players", 260}, {"replays.col_length", 110}, {"replays.col_game", 210}, {"", 100}};   // DESIGN: dp, the column's width

struct Replay {
	std::string file, name, label;
	F::DemoName is;
	std::optional<F::DemoInfo> info;
	int length = 0;                           // 0: not known
	std::string result;
	bool inspected = false, unreadable = false, hasGame = true, hasMap = true;
	const char* saveMissing = "";   // the text key why its save cannot be used (SaveMissing)
	std::optional<std::string> engineFolder;  // an installed engine of its recorded version (25-004)
};

// the start of a gzip stream, up to `most` bytes; what a cut file holds is kept
std::string Unpack(const std::string& data, size_t most) {
	std::string out;
	z_stream z{};
	if (inflateInit2(&z, 15 + 32) != Z_OK) return out;   // DESIGN: zlib's largest window, the header told by itself
	z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
	z.avail_in = static_cast<uInt>(data.size());
	std::vector<char> block(1 << 16);          // DESIGN: 64 KB at a time
	int state = Z_OK;
	while (state == Z_OK && out.size() < most) {
		z.next_out = reinterpret_cast<Bytef*>(block.data());
		z.avail_out = static_cast<uInt>(block.size());
		state = inflate(&z, Z_NO_FLUSH);
		out.append(block.data(), block.size() - z.avail_out);
		if (z.avail_out == block.size()) break;
	}
	inflateEnd(&z);
	return out;
}
// the engines installed beside this one (engine/recoil-fork-<commit>), with their version files; this one left out
std::vector<F::EngineFolder> InstalledEngines() {
	namespace fs = std::filesystem;
	std::vector<F::EngineFolder> out;
	std::error_code ec;
	const fs::path mine = fs::path(Platform::GetProcessExecutablePath()).lexically_normal();
	const fs::path here = mine.has_filename() ? mine : mine.parent_path();
	for (const auto& e: fs::directory_iterator(here.parent_path(), ec)) {
		if (!e.is_directory(ec) || fs::equivalent(e.path(), here, ec)) continue;
		F::EngineFolder f{e.path().filename().string(), ""};
		std::ifstream version(e.path() / F::VERSION_FILE);
		if (version) std::getline(version, f.version);
		out.push_back(std::move(f));
	}
	return out;
}
std::string Clock(int seconds) {
	const auto two = [](int v) { return (v < 10 ? "0" : "") + std::to_string(v); };   // DESIGN: two digits
	const int h = seconds / (MINUTE * MINUTE), m = seconds / MINUTE % MINUTE, s = seconds % MINUTE;
	return h > 0 ? std::to_string(h) + ":" + two(m) + ":" + two(s) : std::to_string(m) + ":" + two(s);
}
// without " 0.0.3" at the end
std::string MapText(const std::string& map) {
	const size_t space = map.rfind(' ');
	if (space == std::string::npos) return map;
	int dots = 0;
	bool version = space + 1 < map.size();
	for (size_t i = space + 1; i < map.size(); ++i) {
		if (map[i] == '.') ++dots;
		else version = version && std::isdigit(static_cast<unsigned char>(map[i])) != 0;
	}
	if (!version || dots != 2) return map;     // DESIGN: three numbers
	const size_t end = map.find_last_not_of(" \t", space);
	return end == std::string::npos ? "" : map.substr(0, end + 1);
}

class Replays final: public Screen {
public:
	explicit Replays(Host& h): host(h), th(h) {}

	void Enter() override {
		th.rerender = [this] { Render(); };
		th.Reset();
		Scan();
		Render();
	}
	void Update(float) override { th.Update(); }
	bool Key(int key, bool shift) override {
		if (th.Key(key, shift)) return true;
		const auto* r = Selected();
		if (key != Key::ENTER || r == nullptr || !Cannot(*r).empty()) return false;
		Watch(*r);
		return true;
	}
	std::vector<Value> Call(const std::string& access, const std::vector<Value>& args) override {
		auto* given = args.empty() ? nullptr : Named(args[0].At(Value("name")).Str());
		if (access == "Count") return {Value(static_cast<int>(list.size()))};
		if (access == "Select" && !args.empty()) {
			sel = args[0].Int(0);
			Render();
		}
		if (access == "Selected" && Selected() != nullptr) return {Row(*Selected())};
		if (access == "List") {
			Value out = Value::Table();
			int n = 0;
			for (const auto& r: list) out.Set(Value(++n), Row(r));
			return {out};
		}
		if (access == "SetLabel" && given != nullptr && args.size() > 1) SetLabel(*given, args[1].Text());
		if (access == "RenameDialog" && given != nullptr) Rename(*given);
		if (access == "Watch" && given != nullptr) {
			Inspect(*given);
			if (Cannot(*given).empty()) Watch(*given);
		}
		if (access == "CopyAs" && given != nullptr && args.size() > 1) CopyAs(*given, args[1].Text());
		if (access == "Rendered") Render();
		if (access == "Focused" && !th.focus.empty()) return {Value(th.focus)};
		return {};
	}

private:
	Replay* Selected() { return sel >= 1 && sel <= static_cast<int>(list.size()) ? &list[sel - 1] : nullptr; }
	Replay* Named(const std::string& name) {
		for (auto& r: list) if (r.name == name) return &r;
		return nullptr;
	}
	static Value Row(const Replay& r) {
		Value out = Value::Table();
		const auto set = [&out](const char* key, Value v) { out.Set(Value(key), std::move(v)); };
		set("file", Value(r.file));
		set("name", Value(r.name));
		set("date", Value(r.is.date));
		set("map", Value(r.is.map));
		set("version", Value(r.is.version));
		if (!r.label.empty()) set("label", Value(r.label));
		if (r.length > 0) set("length", Value(r.length));
		if (!r.result.empty()) set("result", Value(r.result));
		set("hasGame", Value(r.hasGame));
		set("hasMap", Value(r.hasMap));
		if (!r.info) return out;
		if (!r.info->game.empty()) set("game", Value(r.info->game));
		if (!r.info->map.empty()) set("demoMap", Value(r.info->map));
		Value players = Value::Table();
		int n = 0;
		for (const auto& p: r.info->players) players.Set(Value(++n), Value(p));
		set("players", players);
		return out;
	}
	// the engine's folder is not the write folder
	static std::string Path(const std::string& file) {
		return dataDirsAccess.LocateFile(file, FileQueryFlags::WRITE);
	}
	Value Kept(const char* key) const {
		const Value& v = host.Recall(key);
		return v.IsTable() ? v : Value::Table();
	}

	// unpacking a whole recording is slow: its length and result are kept by file name and size
	void ReadHead(Replay& r, Value& lengths, Value& results) {
		r.inspected = true;
		const auto data = Facts::Read(Path(r.file), SPRING_VFS_RAW);
		if (!data || data->empty()) {          // the demo of a session still open has no bytes
			if (!data) host.Echo("replay header: cannot read " + r.file);
			r.unreadable = true;
			return;
		}
		const Value key(r.name + "|" + std::to_string(data->size()));
		const Value length = lengths.At(key), result = results.At(key);
		const bool whole = length.IsNil() || result.IsNil();
		r.info = F::DemoReader::Read(Unpack(*data, whole ? std::string::npos : HEAD_BYTES));
		if (!r.info) {
			host.Echo("replay header: cannot unpack " + r.file + " (" + std::to_string(data->size()) + " bytes)");
			return;
		}
		r.is.Tell(*r.info);
		if (length.IsNil()) lengths.Set(key, Value(r.info->length));
		if (result.IsNil()) results.Set(key, Value(r.info->Result()));
		r.length = lengths.At(key).Int(0);
		r.result = results.At(key).Str();
	}
	// the replay_marker widget's lines, for a recording that gives no length
	static std::vector<std::pair<int, int>> Marks() {
		std::vector<std::pair<int, int>> out;
		const auto text = Facts::Read("LuaUI/Config/replay_marks.txt", SPRING_VFS_RAW);
		if (!text) return out;
		for (const auto& line: F::Split(*text, '\n')) {
			const size_t tab = line.find('\t');
			if (tab != std::string::npos) out.emplace_back(std::atoi(line.c_str()), std::atoi(line.c_str() + tab + 1));
		}
		return out;
	}
	static void Resolve(Replay& r, const std::vector<std::pair<int, int>>& marks, const std::vector<F::EngineFolder>& engines) {
		if (!r.info) return;
		if (r.length <= 0) {
			int best = NEAR + 1;
			for (const auto& [start, seconds]: marks) {
				const int d = std::abs(start - r.info->startTime);
				if (d >= best) continue;
				best = d;
				r.length = seconds;
			}
		}
		r.hasGame = r.info->game.empty() || Facts::Installed(r.info->game);
		r.hasMap = r.info->map.empty() || Facts::Installed(r.info->map);
		r.saveMissing = SaveMissing(*r.info);   // once: it opens the save, and the list is drawn often
		if (const auto stamp = F::ReplayStamp::Of(*r.info)) r.engineFolder = F::ResolveEngine(*stamp, engines);
	}
	// The scan budget limits startup work only. Older recordings need the same checks before playback.
	void Inspect(Replay& r) {
		if (r.inspected) return;
		Value lengths = Kept("replayLengths"), results = Kept("replayResults");
		ReadHead(r, lengths, results);
		host.Remember("replayLengths", lengths);
		host.Remember("replayResults", results);
		Resolve(r, Marks(), InstalledEngines());
	}
	void Scan() {
		list.clear();
		const Value labels = Kept("replayNames");
		for (const auto& file: UserRecordings()) {
			Replay r;
			r.file = file;
			r.name = file.substr(file.find_last_of("/\\") + 1);
			r.is = F::DemoName::Read(r.name);
			r.label = labels.At(Value(r.name)).Str();
			list.push_back(std::move(r));
		}
		const auto newest = [](const Replay& a, const Replay& b) { return a.is.date > b.is.date; };
		std::stable_sort(list.begin(), list.end(), newest);
		Value lengths = Kept("replayLengths"), results = Kept("replayResults");
		// a copy under a name of the player's own has its date inside, so it is read before the newest are told
		size_t visible[] = {0, 0};
		for (const bool copies: {true, false}) {
			for (auto& r: list) {
				if (r.is.own.empty() == copies || visible[copies] == HEADERS) continue;
				ReadHead(r, lengths, results);
				if (!r.unreadable) ++visible[copies]; // the current session's empty file is removed below
			}
		}
		std::stable_sort(list.begin(), list.end(), newest);
		host.Remember("replayLengths", lengths);
		host.Remember("replayResults", results);
		std::erase_if(list, [](const Replay& r) { return r.unreadable; });
		const auto marks = Marks();
		const auto engines = InstalledEngines();
		for (auto& r: list) Resolve(r, marks, engines);
		if (Selected() == nullptr) sel = 0;
	}
	// why it cannot be watched; empty: it can (MCH-008 R7, v1: the recorded stamps decide, the file name is display only)
	static std::string MineGame() { return modInfo.humanName + " " + modInfo.version; }
	static bool MismatchAllowed() {
		const auto text = HudMatch::Config("DisableDemoVersionCheck");
		return text == "1" || F::Lower(text) == "true";
	}
	static std::string Cannot(const Replay& r) {
		if (!r.inspected) return {};
		if (!r.info || Path(r.file).find_first_of(";\r\n") != std::string::npos)
			return T("replays.cannot_watch_game", One("?"));
		const auto plan = Plan(r);
		if (plan.kind == F::ReplayPlan::Kind::Refuse) {
			if (plan.failed == "game") return T("replays.cannot_watch_game", One(r.info->game));
			if (plan.failed == "amounts") return T("replays.cannot_watch_amounts");
			const std::string stamp = r.info->engine.empty() ? "?" : r.info->engine;
			return T("replays.cannot_watch", One(stamp));
		}
		if (!r.hasGame) return T("replays.cannot_watch_game", One(r.info->game));
		if (*r.saveMissing != '\0') return T(r.saveMissing);
		return r.hasMap ? std::string() : T("replays.cannot_watch_map", One(r.info->map));
	}
	// here, with the engine of its version, or not at all (25-004)
	static F::ReplayPlan Plan(const Replay& r) {
		if (!r.info) return {F::ReplayPlan::Kind::Here, "", ""};
		const auto verdict = F::Decide(r.info->engine, r.info->game, SpringVersion::GetSync(), MineGame(), MismatchAllowed(), r.info->amounts);
		return F::PlanReplay(verdict, r.engineFolder, r.hasGame);
	}
	static std::string Game(const Replay& r) { return r.info && !r.info->game.empty() ? r.info->game : "?"; }
	static std::string Presence(const Replay& r) {
		if (!r.hasGame) return T("replays.missing_game");
		return r.hasMap ? std::string() : T("replays.missing_map");
	}
	static std::string Players(const Replay& r) { return r.info ? F::DemoInfo::Names(r.info->players) : "?"; }
	// what the player calls it: its label, or the name given to the copy
	static std::string Called(const Replay& r) { return r.label.empty() ? r.is.own : r.label; }
	static std::string Length(const Replay& r) { return r.length > 0 ? Clock(r.length) : "?"; }
	// shown for the selected one only, so the list gives nothing away (DESIGN, MCH-008 R9)
	static std::string Result(const Replay& r) {
		constexpr std::string_view WON = "won:";
		if (r.result.starts_with(WON)) return r.result.size() > WON.size() ? T("replays.result_won", One(r.result.substr(WON.size()))) : T("replays.result_unnamed");
		if (r.result == "none") return T("replays.result_none");
		return r.result == "unfinished" ? T("replays.result_unfinished") : "?";
	}

	std::string Line(int i) {
		const auto& r = list[i - 1];
		const auto missing = Presence(r);
		const auto called = Called(r);
		const std::string cells[] = {called.empty() || called + ".sdfz" == r.is.date ? r.is.date : called + "  " + r.is.date.substr(0, 10), MapText(r.is.map), Players(r), Length(r),   // DESIGN: the date's day
			Game(r) + (missing.empty() ? "" : " - " + missing)};
		static constexpr const char* CLASS[] = {"", "", "", " num", " dim"};
		const auto id = "rp" + std::to_string(i);
		std::string t = std::string("<div class=\"rp-tr") + (i == sel ? " on" : "") + (Cannot(r).empty() ? "" : " off") + "\" id=\"" + id + "\">";
		for (size_t c = 0; c < std::size(cells); ++c)
			t += std::string("<div class=\"rp-td") + CLASS[c] + "\" style=\"width: " + std::to_string(COLUMNS[c].width) + "dp;\">" + Esc(cells[c]) + "</div>";
		host.screen.On(id, [this, i] {
			sel = i;
			Render();
		});
		return t + "</div>";
	}
	static std::string Field(const char* key, const std::string& value, const char* cls = "rp-val") {
		return "<div class=\"rp-field\"><div class=\"th-label\">" + T(key) + "</div><div class=\"" + cls + "\">" + Esc(value) + "</div></div>";
	}
	static std::string Detail(const Replay* r) {
		if (r == nullptr) return "<div class=\"th-help\">" + T("replays.pick") + "</div>";
		std::string engine = r->is.version;
		constexpr std::string_view FLAVOUR = " supcom";
		if (engine.ends_with(FLAVOUR)) engine.resize(engine.size() - FLAVOUR.size());
		const auto missing = Presence(*r), map = MapText(r->is.map);
		return "<div class=\"th-h2 rp-name\">" + Esc(Called(*r).empty() ? map : Called(*r)) + "</div>" + Field("replays.col_map", map) + Field("replays.col_date", r->is.date)
			+ Field("replays.col_players", Players(*r)) + Field("replays.col_length", Length(*r), "th-num") + Field("replays.col_game", Game(*r))
			+ Field("replays.col_present", missing.empty() ? T("replays.present") : missing) + Field("replays.col_engine", engine) + Field("replays.col_result", Result(*r));
	}
	void Render() {
		if (auto* selected = Selected()) Inspect(*selected);
		th.Begin();
		std::string t = "<div class=\"th-screen th\" id=\"rp-root\"><div class=\"rp-head\"><span class=\"th-h1\">" + T("replays.title") + "</span><span class=\"th-brand rp-brand\">"
			+ TE("main.game_name") + "</span><div class=\"th-help\">" + T("replays.subtitle") + "</div></div><div class=\"th-glass rp-listp\"><div class=\"rp-thead\">";
		for (const auto& c: COLUMNS) t += "<div class=\"rp-th\" style=\"width: " + std::to_string(c.width) + "dp;\">" + (c.key[0] == '\0' ? std::string() : TE(c.key)) + "</div>";
		t += "</div><div class=\"rp-list\">";
		if (list.empty()) t += "<div class=\"th-help rp-none\">" + T("replays.none") + "</div>";
		for (int i = 1; i <= static_cast<int>(list.size()); ++i) t += Line(i);
		t += "</div><div class=\"th-help rp-folder\">" + TE("replays.folder_write") + "</div></div>";
		const auto* r = Selected();
		const auto why = r == nullptr ? std::string() : Cannot(*r);
		t += "<div class=\"th-glass rp-detail\">" + Detail(r) + "<div class=\"th-warn rp-why\" id=\"rp-why\">" + Esc(why) + "</div></div><div class=\"rp-foot\">";
		t += th.Btn("rp-back", T("replays.back"), "cta") + "<div class=\"rp-right\">";
		t += th.Btn("rp-rename", T("replays.rename"), r != nullptr ? "cta" : "cta disabled");
		t += th.Btn("rp-copy", T("replays.copy"), r != nullptr ? "cta" : "cta disabled");
		t += th.Btn("rp-delete", T("replays.delete"), r != nullptr ? "cta" : "cta disabled");
		if (host.roomHost) t += th.Btn("rp-together", T("replays.together"), r != nullptr && why.empty() ? "cta" : "cta disabled");
		t += th.Btn("rp-watch", T("replays.watch"), r != nullptr && why.empty() ? "cta primary" : "cta disabled") + "</div></div>" + Theme::Layer() + "</div>";
		host.screen.On("rp-watch", [this] { if (const auto* s = Selected(); s != nullptr && Cannot(*s).empty()) Watch(*s); });
		host.screen.On("rp-delete", [this] { if (const auto* s = Selected()) Delete(*s); });
		host.screen.On("rp-rename", [this] { if (auto* s = Selected()) Rename(*s); });
		host.screen.On("rp-together", [this] { if (const auto* s = Selected(); s != nullptr && Cannot(*s).empty()) Together(*s); });
		host.screen.On("rp-copy", [this] { if (const auto* s = Selected()) Copy(*s); });
		host.screen.On("rp-back", [this] { host.Back(); });
		host.screen.Html(t);
		th.Apply();
	}

	void Delete(const Replay& r) {
		host.Confirm(T("replays.delete_title"), T("replays.delete_confirm", One(r.name)), T("replays.delete"), [this, file = r.file, name = r.name] {
			const bool removed = FileSystem::DeleteFile(dataDirsAccess.LocateFile(file, FileQueryFlags::WRITE));
			if (removed) {
				Value labels = Kept("replayNames");
				labels.Set(Value(name), Value());
				host.Remember("replayNames", labels);
				for (const char* key: {"replayLengths", "replayResults"}) {
					Value cache = Kept(key);
					F::ForgetDemo(cache, name);
					host.Remember(key, cache);
				}
			}
			host.Echo("replay delete " + name + (removed ? " true" : " nil (" + Path(file) + ")"));
			if (!removed) {
				host.Toast(T("replays.delete_failed", One(name)), OPENING);
				return;
			}
			sel = 0;
			Scan();
			Render();
		});
	}
	// a label; the file keeps its name
	void SetLabel(Replay& r, const std::string& text) {
		Value labels = Kept("replayNames");
		r.label = F::FirstLetters(F::BuildStamp::Trim(text), LABEL);
		labels.Set(Value(r.name), r.label.empty() ? Value() : Value(r.label));
		host.Remember("replayNames", labels);
		host.Echo("replay label " + r.name + " = " + (r.label.empty() ? "nil" : r.label));
	}
	// the recording written again beside itself, under the name given; no file is overwritten
	void CopyAs(const Replay& r, const std::string& text) {
		std::string name;
		for (const char c: F::FirstLetters(F::BuildStamp::Trim(text), LABEL))
			name += std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' ? c : '_';
		if (name.empty()) return;
		const std::filesystem::path from = Path(r.file);
		std::error_code error;
		const bool copied = std::filesystem::copy_file(from, from.parent_path() / (name + ".sdfz"), error);
		host.Echo("replay copy " + r.name + " to " + name + (copied ? " true" : " nil (" + error.message() + ")"));
		host.Toast(T(copied ? "replays.copied" : "replays.copy_failed"), OPENING);
		sel = 0;
		Scan();
	}
	void Rename(const Replay& r) {
		AskName("replays.rename_title", "replays.rename_prompt", "replays.rename", r.name, r.label, [this](Replay& target, const std::string& text) { SetLabel(target, text); });
	}
	void Copy(const Replay& r) {
		AskName("replays.copy_title", "replays.copy_prompt", "replays.copy", r.name, "", [this](Replay& target, const std::string& text) { CopyAs(target, text); });
	}
	void AskName(const char* title, const char* prompt, const char* button, const std::string& name, const std::string& initial, std::function<void(Replay&, const std::string&)> done) {
		Dialog d;
		d.title = T(title);
		d.html = "<div class=\"fe-dlg-text\">" + T(prompt) + "</div><input id=\"rp-name\" class=\"fe-in\" type=\"text\" maxlength=\"40\" value=\"\"/>";
		d.buttons.push_back({.label = T(button), .primary = true, .fn = [this] { Render(); }, .before = [this, name, done] {
			auto* e = host.El("rp-name");
			const auto text = e == nullptr ? std::string() : std::string(e->GetAttribute<Rml::String>("value", ""));
			if (auto* target = Named(name)) done(*target, text);
			return true;
		}});
		d.buttons.push_back({.label = T("replays.cancel"), .cancel = true});
		host.Open(std::move(d));
		host.TextInput("rp-name", initial, [](const std::string&) {});
		auto* input = host.El("rp-name");
		Listen(input, "change", [this](Rml::Event& e) {
			if (!e.GetParameter("linebreak", false)) return;
			host.BlurText();
			host.DialogKey(Key::ENTER);
		});
		if (input != nullptr) input->Focus();
	}
	// back to the room, which starts it for everyone
	void Together(const Replay& r) {
		host.togetherFile = r.file;
		host.togetherPath = Path(r.file);
		host.Go("lobby");
	}
	void Watch(const Replay& r) {
		host.Echo("watching replay " + r.name);
		host.Toast(T("replays.opening"), OPENING);
		// the replay bar reads the demo it plays from these; the version is the stamp played as (MCH-008 v1)
		const auto path = Path(r.file);
		if (const auto plan = Plan(r); plan.kind == F::ReplayPlan::Kind::Relaunch) {
			Relaunch(r, plan.folder, path);
			return;
		}
		std::string playedAs = SpringVersion::GetSync();
		if (r.info) {
			const auto verdict = F::Decide(r.info->engine, r.info->game, playedAs, MineGame(), MismatchAllowed(), r.info->amounts);
			if (!verdict.played.empty()) playedAs = verdict.played;
		}
		HudMatch::SetConfig("KardashevReplayFile", r.file);
		HudMatch::SetConfig("KardashevReplayPath", path);
		HudMatch::SetConfig("KardashevReplayVersion", playedAs);
		HudMatch::SetConfig("KardashevReplaySeek", "");
		host.Restart("replay", "app.loading_replay", "[GAME]\n{\n\tDemoFile=" + path + ";\n}\n");
	}

	// starts the installed engine of the replay's version with it, then this one ends (25-004)
	void Relaunch(const Replay& r, const std::string& folder, const std::string& path) {
		namespace fs = std::filesystem;
		const fs::path exe = fs::path(Platform::GetProcessExecutablePath()).parent_path().parent_path() / folder / fs::path(Platform::GetProcessExecutableFile()).filename();
		const std::string writeDir = dataDirLocater.GetWriteDirPath();
		const std::string script = writeDir + "kt1-replay-relaunch.txt";
		{
			std::ofstream out;
			if (::KT1::Core::Utf8File::OpenWrite(out, script)) out << "[GAME]\n{\n\tDemoFile=" << path << ";\n}\n";
			if (!out) {
				host.Echo("replay relaunch: cannot write " + script);
				return;
			}
		}
		const auto stamp = F::ReplayStamp::Of(*r.info);
		host.Echo("replay relaunch: " + (stamp ? stamp->Write() : std::string("?")) + " with " + exe.string());
		std::array<std::string, 32> args;
		std::string dir = writeDir;
		while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();   // a quoted "C:\x\" would end in \"
		const auto list = F::RelaunchArgs(exe.string(), dir, configHandler->GetConfigFile(), script);
		for (size_t i = 0; i < list.size() && i < args.size(); ++i)
			args[i] = i > 0 && list[i].find(' ') != std::string::npos ? "\"" + list[i] + "\"" : list[i];   // the command line is flat
		Platform::ExecuteProcess(args, true);
		host.Echo("replay relaunch: started; closing this engine");
		host.Quit();
	}

	Host& host;
	Theme th;
	std::vector<Replay> list;
	int sel = 0;                              // from 1; 0: none
};

} // namespace

const char* SaveMissing(const F::DemoInfo& info) {
	if (info.save.empty()) return "";
	switch (F::CheckResumed(info.save, info.saveStamp, ILoadSaveHandler::StampOf(info.save))) {
		case F::ResumedFrom::Gone: return "replays.save_gone";
		case F::ResumedFrom::Overwritten: return "replays.save_overwritten";
		default: return "";
	}
}
std::optional<F::DemoInfo> ReadDemo(const std::string& file) {
	const auto data = Facts::Read(file, SPRING_VFS_RAW);
	return data ? F::DemoReader::Read(Unpack(*data, HEAD_BYTES)) : std::nullopt;
}
std::unique_ptr<Screen> MakeReplays(Host& host) { return std::make_unique<Replays>(host); }

} // namespace KT1::Front
