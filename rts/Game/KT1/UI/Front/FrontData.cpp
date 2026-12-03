/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontData.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Data/MatchOptionsData.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/LobbySwitches.h"
#include "Game/GameVersion.h"
#include "Lua/LuaParser.h"
// KT1 lint: allow draw-sim-include the game's name and its sides, fixed before the match
#include "Sim/Misc/ModInfo.h"
// KT1 lint: allow draw-sim-include the side names, fixed before the match
#include "Sim/Misc/SideParser.h"
#include "System/FileSystem/ArchiveLoader.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/Archives/IArchive.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <memory>

namespace KT1::Front {
namespace {

namespace F = Core::Front;
namespace MO = Core::MatchOptions;
using Node = KT1::Data::Node;
using Kind = Node::Kind;

std::string Text(const Node& n, const char* key) {
	const auto* v = n.Find(key);
	return v == nullptr || v->kind != Kind::String ? std::string() : v->text;
}
float Number(const Node& n) {
	float out = 0.0f;
	return n.kind == Kind::Number && KT1::Data::ReadNumber(n.text, out) == KT1::Data::NumberError::Ok ? out : 0.0f;
}
float Number(const Node& n, const char* key) {
	const auto* v = n.Find(key);
	return v == nullptr ? 0.0f : Number(*v);
}
bool Flag(const Node& n, const char* key, bool def) {
	const auto* v = n.Find(key);
	return v == nullptr || v->kind != Kind::Bool ? def : v->boolean;
}
std::string Word(const Node& n) {                  // a string, a number's text, or a truth value
	return n.kind == Kind::Bool ? (n.boolean ? "true" : "false") : n.text;
}
const std::vector<Node>& Items(const Node& n, const char* key) {
	static const std::vector<Node> none;
	const auto* v = n.Find(key);
	return v == nullptr || v->kind != Kind::List ? none : v->items;
}

// a file whose root is a list
std::optional<Node> ReadList(const std::string& file, const char* modes) {
	const auto text = Facts::Read(file, modes);
	if (!text) return std::nullopt;
	Node root;
	std::string error;
	if (!KT1::Data::ReadObject("{\"list\":" + *text + "}", root, error) || root.items[0].kind != Kind::List) {
		LOG_L(L_ERROR, "[KT1 front] %s: %s", file.c_str(), error.c_str());
		return std::nullopt;
	}
	return std::move(root.items[0]);
}

std::vector<std::array<float, 2>> Spots(const Node& n, const char* key) {
	std::vector<std::array<float, 2>> out;
	for (const auto& p: Items(n, key)) if (p.items.size() > 1) out.push_back({Number(p.items[0]), Number(p.items[1])});
	return out;
}
F::Map ReadMap(const Node& n) {
	F::Map m;
	m.name = Text(n, "name");
	m.title = Text(n, "title");
	m.label = Text(n, "label");
	m.description = Text(n, "description");
	m.version = Text(n, "version");
	m.biome = Text(n, "biome");
	m.preview = Text(n, "preview");
	m.sizeLabel = Text(n, "sizeLabel");
	m.aiNotes = Text(n, "aiNotes");
	m.aiReady = Flag(n, "aiReady", true);
	m.maxOpponents = static_cast<int>(Number(n, "maxOpponents"));
	m.size = static_cast<int>(Number(n, "size"));
	m.sizeKm = static_cast<int>(Number(n, "sizeKm"));
	m.starts = Spots(n, "startSpots");
	m.resources = Spots(n, "resourceSpots");
	for (const auto& o: Items(n, "options")) {
		F::MapOption option{Text(o, "key"), Text(o, "label"), Text(o, "desc"), {}, {}};
		if (const auto* def = o.Find("default")) option.def = Word(*def);
		for (const auto& v: Items(o, "values")) {
			const auto* key = v.Find("key");
			if (key != nullptr) option.values.emplace_back(Word(*key), Text(v, "label"));
		}
		m.options.push_back(std::move(option));
	}
	return m;
}

std::optional<std::string> ReadFrom(IArchive& archive, const char* file) {
	const auto id = archive.FindFile(file);
	std::vector<std::uint8_t> bytes;
	if (id == archive.NumFiles() || !archive.GetFile(id, bytes)) return std::nullopt;
	return std::string(bytes.begin(), bytes.end());
}

// a map pack's data (docs/maps/MAP-PACK.md): its JSON, or the Lua an older pack has, as the same tree
std::optional<Node> ReadMeta(IArchive& archive) {
	Node root;
	std::string error;
	if (const auto json = ReadFrom(archive, "mapconfig/map_meta.json")) {
		if (!KT1::Data::ReadObject(*json, root, error)) return std::nullopt;
		return root;
	}
	const auto lua = ReadFrom(archive, "mapconfig/map_meta.lua");
	if (!lua) return std::nullopt;
	LuaParser parser(*lua, SPRING_VFS_ZIP);
	if (!parser.Execute()) return std::nullopt;
	const LuaTable t = parser.GetRoot();
	const auto add = [&root](const char* key, Kind kind, std::string text) {
		Node n;
		n.kind = kind;
		n.boolean = text == "true";
		n.text = std::move(text);
		root.keys.emplace_back(key);
		root.items.push_back(std::move(n));
	};
	root.kind = Kind::Object;
	for (const char* key: {"name", "title", "layout", "description", "biome"}) if (t.KeyExists(key)) add(key, Kind::String, t.GetString(key, ""));
	for (const char* key: {"pack_format", "players", "size_elmos"}) if (t.KeyExists(key)) add(key, Kind::Number, std::to_string(t.GetInt(key, 0)));
	if (t.KeyExists("listed")) add("listed", Kind::Bool, t.GetBool("listed", true) ? "true" : "false");
	if (t.KeyExists("starts")) {
		add("starts", Kind::List, "");
		root.items.back().items.resize(t.SubTable("starts").GetLength());
	}
	return root;
}

bool Checked(IArchive& archive) {
	const auto stamp = ReadFrom(archive, "mapconfig/pack_check.lua");
	if (!stamp) return false;
	LuaParser parser(*stamp, SPRING_VFS_ZIP);
	return parser.Execute() && parser.GetRoot().GetBool("pass", false);
}

// a community pack as a map of the list; nothing: it is not a complete pack
std::optional<F::Map> ReadPack(const std::string& name) {
	const auto file = archiveScanner->ArchiveFromName(name);
	const auto path = archiveScanner->GetArchivePath(file);
	if (path.empty()) return std::nullopt;
	const std::unique_ptr<IArchive> archive(archiveLoader.OpenArchive(path + file));
	if (!archive) return std::nullopt;
	const auto meta = ReadMeta(*archive);
	if (!meta || Number(*meta, "pack_format") != 1.0f || !Flag(*meta, "listed", true)) return std::nullopt;
	const int players = static_cast<int>(Number(*meta, "players"));
	if (players <= 1 || players > F::MOST_ARMIES || static_cast<int>(Items(*meta, "starts").size()) != players) return std::nullopt;
	const auto layout = Text(*meta, "layout");
	const int size = static_cast<int>(Number(*meta, "size_elmos"));
	if (Text(*meta, "name").empty() || Text(*meta, "title").empty() || layout.empty() || size == 0) return std::nullopt;
	if (archive->FindFile("preview.png") == archive->NumFiles()) return std::nullopt;
	F::Map m;
	m.name = name;
	m.label = Text(*meta, "title") + " (" + layout + ", community" + (Checked(*archive) ? "" : ", not checked") + ")";
	m.description = Text(*meta, "description");
	m.biome = meta->Find("biome") == nullptr ? "custom" : Text(*meta, "biome");
	m.maxOpponents = players - 1;
	m.size = size;
	m.sizeLabel = size <= 3072 ? "Small" : size <= 4096 ? "Medium" : size <= 6144 ? "Large" : "Huge";   // DESIGN: map_packs.lua
	return m;
}

// test fixtures shipped with the repository are never opened
bool Fixture(const std::string& name) {
	static constexpr const char* NAMES[] = {"SF Slopes 0.0.1", "T0 Tiny 0.0.1", "T1 Cliffs 0.0.1", "T2 FX Lab 0.0.1", "M3 Twin Shores 0.0.1", "M0 Test Flat 0.0.1"};
	return std::find(std::begin(NAMES), std::end(NAMES), name) != std::end(NAMES);
}

void LoadRaces(F::Catalog& catalog) {
	for (unsigned i = 0; i < sideParser.GetCount(); ++i) catalog.sides.push_back(sideParser.GetCaseName(i));
	LuaParser parser("design/factions.lua", SPRING_VFS_ZIP, SPRING_VFS_ZIP);
	if (!parser.Execute()) return;
	const LuaTable list = parser.GetRoot();
	for (int i = 1; i <= list.GetLength(); ++i) {
		const LuaTable r = list.SubTable(i);
		F::Race race{r.GetString("race_key", ""), r.GetString("display_name", ""), r.GetString("side", ""), {}};
		const LuaTable aliases = r.SubTable("aliases");
		for (int a = 1; a <= aliases.GetLength(); ++a) race.aliases.push_back(aliases.GetString(a, ""));
		catalog.races.push_back(std::move(race));
	}
}

F::ScriptFacts ReadFacts(bool selectorsOnly) {
	F::ScriptFacts f;
	f.game = modInfo.humanName + " " + modInfo.version;
	for (const auto& [key, value]: HudMatch::ModOptions()) f.options[key] = value;
	f.switches = F::SwitchLines(LobbySwitches::CatalogDefaults(), f.options, selectorsOnly);
	return f;
}

// the match's options as the match rule reads them
std::optional<std::pair<MO::Registry, MO::Result>> Validate(const std::map<std::string, F::Value>& given) {
	const auto text = Facts::Read("data/kt1/matchoptions.json", SPRING_VFS_ZIP);
	MO::DataReader reader;
	MO::Registry registry;
	MO::SetupValues values;
	if (!text || !reader.Read(*text, registry, values)) return std::nullopt;
	MO::ModOptions options;
	for (const auto& [key, value]: given) options[key] = value.Text();
	if (const auto spawn = options.find("spawn"); spawn != options.end()) options["start_mode"] = std::string(spawn->second);
	auto result = MO::ValidateConfig(registry, MO::Resolve(registry, options).submitted, false);
	return std::pair(std::move(registry), std::move(result));
}

} // namespace

std::optional<std::string> Facts::Read(const std::string& file, const char* modes) {
	CFileHandler in(file, modes);
	std::string text;
	if (!in.FileExists() || !in.LoadStringData(text)) return std::nullopt;
	return text;
}

std::vector<F::Map> Facts::Packaged() {
	std::vector<F::Map> out;
	if (const auto list = ReadList("data/map_list.json", SPRING_VFS_RAW_FIRST)) for (const auto& m: list->items) out.push_back(ReadMap(m));
	return out;
}

void Facts::Load() {
	catalog = {};
	LoadRaces(catalog);
	if (const auto list = ReadList("data/owned_map_revisions.json", SPRING_VFS_MOD)) {
		for (const auto& r: list->items) {
			std::vector<std::string> previous;
			for (const auto& p: Items(r, "previous")) previous.push_back(p.text);
			catalog.AddRevision(Text(r, "legacy"), Text(r, "name"), previous);
		}
	}
	F::Map flat, shores;                              // the two built-in maps
	flat.name = catalog.MapName("M0 Test Flat 0.0.1");
	flat.label = "M0 Test Flat (small, two lakes)";
	flat.maxOpponents = 2;                            // DESIGN: skirmish_setup.lua
	shores.name = catalog.MapName("M3 Twin Shores 0.0.1");
	shores.label = "M3 Twin Shores (larger, a sea with a ford)";
	shores.maxOpponents = 3;                          // DESIGN: skirmish_setup.lua
	catalog.maps = {flat, shores};
	for (auto& m: Packaged()) catalog.maps.push_back(std::move(m));
	auto known = catalog.owned;
	for (const auto& m: catalog.maps) known.insert(m.name);
	for (const auto& name: archiveScanner->GetMaps()) {
		if (known.contains(name) || Fixture(name) || name == HudMatch::MapName()) continue;
		if (auto m = ReadPack(name)) catalog.maps.push_back(std::move(*m));
	}
}

F::ScriptFacts Facts::Script() { return ReadFacts(false); }
F::ScriptFacts Facts::MenuScript() { return ReadFacts(true); }
std::string Facts::GameVersion() { return modInfo.version; }
F::BuildStamp Facts::Build() { return F::BuildStamp::Read(Read("VERSION", SPRING_VFS_ZIP).value_or(""), HudMatch::ModOption("build_describe")); }
void Facts::LogBuild() {
	const auto build = Build();
	const auto engine = SpringVersion::GetFull();
	LOG("%s", build.Machine(engine).c_str());
	if (!build.Fits(engine)) LOG("[BUILD] WARNING this engine (%s) is not the one the package was made for (%s)", engine.c_str(), build.pin.c_str());
}
std::string Facts::BuildLine() {
	return HudData::T("main.build", {{"1", modInfo.humanName + " " + Build().Short()}, {"2", SpringVersion::GetFull()}});
}
bool Facts::Rated(const F::Config& cfg) {
	for (const auto& s: cfg.slots) if (s.kind == "ai" && s.difficulty == "cheating") return false;
	const auto got = Validate(cfg.options);
	return got && got->second.ok && got->second.rated;
}
bool Facts::RatedMatch() {
	std::map<std::string, F::Value> options;
	for (const auto& [key, value]: HudMatch::ModOptions()) options[key] = F::Value(value);
	const auto got = Validate(options);
	return got && got->second.ok && got->second.rated;
}
F::Catalog Facts::Races() {
	F::Catalog out;
	LoadRaces(out);
	return out;
}
std::optional<std::string> Facts::OptionsText(const std::map<std::string, F::Value>& options) {
	const auto got = Validate(options);
	if (!got || !got->second.ok) return std::nullopt;
	return MO::SimText(got->first, got->second.config);
}
bool Facts::Installed(const std::string& map) { return !archiveScanner->GetArchiveData(map).IsEmpty(); }
bool Facts::Exists(const std::string& file) { return CFileHandler::FileExists(file, SPRING_VFS_RAW_FIRST); }
int Facts::Pick(int n) { return n <= 1 ? 0 : static_cast<int>(guRNG.NextInt(n)); }
bool Facts::Development() { return CFileHandler::FileExists("LuaRules/Gadgets/dev_mode.lua", SPRING_VFS_ZIP); }

} // namespace KT1::Front
