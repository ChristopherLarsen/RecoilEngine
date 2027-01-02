/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the rule registry (game-build docs/engine/rules/INDEX.md). See KT1Rule.h for a rule's life.
//
// Switch: mod option kt1_<key> ("1"/"true" on, "0"/"false" off, "check"; unset: kt1_fam_<family> for a rule of a family,
// else the rule's defaultOn; Core/Registry/Switch.h). Off: the engine rule
// does nothing and its Lua gadget runs (the gadget asks Spring.KT1.IsActive("<Name>") and stands down when it is true).
// Check (LUA-FREE §3.2): the engine rule runs and IsActive is false, so its Lua runs too and a proof compares the two.
// Config: read once per game when the rule is on, from the file mod option kt1_jsonconfig names (Data/Check.h):
// gamedata/kt1/<key>.lua ("0", unset) or data/kt1/<key>.json ("1"; then an unsynced rule's file is read again on /kt1
// reload and, in a dev archive, when it changes). "check" reads both for every rule, logs [KT1CHECK] JsonConfig and runs
// on the Lua values.
//
// Lua (every handle, from LuaSyncedRead):
//   Spring.KT1.Rules()        -> { {name, version, synced, replaces, enabled, option, family, timer}, ... } in registry
//                                order ("" family: none)
//   Spring.KT1.IsActive(name) -> true when the engine rule exists and is on (not in check mode: its Lua keeps running)
//   Spring.KT1.Enabled(name)  -> true while the engine rule runs (on or check, and not turned off by SetEnabled)
//   Spring.KT1.Mode(name)     -> "off" | "on" | "check", the switch as the game set it; nil when there is no such rule
//   Spring.KT1.SetEnabled(name, on) -> unsynced Lua only, unsynced rules only (capture A/B); true when done
//   Spring.KT1.<Name>         the rule's own table (its PushLua)

#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "KT1Registry.h"
#include "KT1Register.h"
#include "KT1Systems.h"
#include "Host/HostReset.h"
#include "Host/LobbySwitches.h"
#include "Host/PassHost.h"
#include "Host/PassWatch.h"
#include "Host/RunPlan.h"
#include "Host/SimEvents.h"
#include "Core/Registry/Persist.h"
#include "Core/Registry/ArchiveDefaults.h"
#include "System/Exceptions.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <istream>
#include <ostream>
#include <string_view>

#include "Core/Common/Rate.h"
#include "Data/DataEngine.h"
#include "Data/Number.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/Sync/SyncedPrimitiveBase.h"
#include "System/TimeProfiler.h"

namespace KT1 {

static std::string Lower(const char* s) {
	std::string r(s);
	std::transform(r.begin(), r.end(), r.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return r;
}

Rule::Rule(const RuleInfo& i) : info(i), key(Lower(i.name)), option("kt1_" + Lower(i.name)), timer(std::string("KT1::") + i.name) {}
const char* Rule::ModeName(Mode m) { return Core::Registry::SwitchName(m); }

Data::Report Rule::ReadConfig(std::string_view text, Data::Strictness strictness) {
	struct NoKeys { void Describe(Data::Schema&) {} } none;
	return Data::ParseInto(text, strictness, none);
}

namespace {
	struct Registration { const char* name; int order; MakeRuleFn make; };
	std::vector<Registration>& Pending() { static std::vector<Registration> v; return v; }
	struct FamilyEntry { const char* name; const char* family; };
	std::vector<FamilyEntry>& Families() { static std::vector<FamilyEntry> v; return v; }
}

void RegisterSystem(const char* name, int order, MakeRuleFn make) {
	Pending().push_back({name, order, make});
}

void SetSystemFamily(const char* name, const char* family) {
	Families().push_back({name, family});
}

Registry& Registry::Get() {
	static Registry reg;
	if (!reg.built) {
		reg.built = true;
		RegisterAllSystems();   // generated from every sources.cmake fragment
		auto& p = Pending();
		std::sort(p.begin(), p.end(), [](const Registration& a, const Registration& b) { return a.order < b.order; });
		for (size_t i = 0; i < p.size(); ++i) {
			for (size_t j = 0; j < i; ++j) {
				if (p[j].order == p[i].order || Lower(p[j].name) == Lower(p[i].name)) {
					LOG_L(L_FATAL, "[KT1] systems %s and %s share a run order (%d) or a name: each needs its own (KT1Register.h)", p[j].name, p[i].name, p[i].order);
					std::abort();
				}
			}
			reg.rules.push_back(p[i].make());
			reg.byName.Add(reg.rules.back()->Key(), reg.rules.back().get());
			if (Lower(reg.rules.back()->info.name) != Lower(p[i].name)) {
				LOG_L(L_FATAL, "[KT1] system registered as %s names itself %s: KT1_REGISTER_SYSTEM and RuleInfo.name must agree", p[i].name, reg.rules.back()->info.name);
				std::abort();
			}
		}
		for (const FamilyEntry& f : Families())
			if (Rule* r = reg.Find(f.name)) r->family = f.family;
		Families().clear();
		p.clear();
		build = ++builds;   // last: a rule asked for while they are made is not kept
	}
	return reg;
}

void Registry::Reset() {
	Registry& reg = Get();
	ResetSimHost();   // first: its phase functions, validators and sync columns point into the rules
	RunPlan::Reset();
	PassHost::Reset();
	build = 0;   // no Kept answers with a rule of the old build
	reg.byName.Clear();   // before the rules: it reads their names
	reg.rules.clear();
	reg.built = reg.inited = false;
	reg.layerPasses.Clear();
	reg.starts.Reset();
}

Rule* Registry::Find(const char* name) const {
	return name != nullptr ? byName.Find(name) : nullptr;
}

void Registry::EnsureInit() {
	if (inited || gameSetup == nullptr) return;   // no game yet (menu, LuaIntro): every rule reads as off
	inited = true;
	Core::Rate::SetStepsPerSecond(GAME_SPEED);   // before any system turns seconds into steps

	const auto& opts = CGameSetup::GetModOptions();
	const auto source = opts.find("kt1_jsonconfig");
	configSource = Data::ParseSource(source == opts.end() ? std::string() : std::string(source->second.c_str()));
	LOG("[KT1] config files: kt1_jsonconfig=%s", Data::SourceName(configSource));
	const auto value = [&opts](const std::string& option) {
		const auto it = opts.find(option);
		return it == opts.end() ? std::string() : std::string(it->second.c_str());
	};
	std::vector<Core::Registry::SystemSwitch> switches;
	auto* vfs = CVFSHandler::GetGlobalInstance();
	const bool requiresMatchOptions = vfs != nullptr && vfs->FileExistsInArchive(
		Core::Registry::MATCH_OPTIONS_REQUIRED_ARCHIVE, gameSetup->modName, CVFSHandler::Section::Mod);
	if (requiresMatchOptions != Core::Registry::RequiresMatchOptions(gameSetup->modName))
		throw content_error("[KT1] The required-MatchOptions package must have its own versioned game identity.");
	const bool requiresUnitCap = vfs != nullptr && vfs->FileExistsInArchive(
		Core::Registry::UNIT_CAP_REQUIRED_ARCHIVE, gameSetup->modName, CVFSHandler::Section::Mod);
	if (requiresUnitCap != Core::Registry::RequiresUnitCap(gameSetup->modName))
		throw content_error("[KT1] The required-UnitCap package must have its own versioned game identity.");
	if (requiresUnitCap && Find("UnitCap") == nullptr)
		throw content_error("[KT1] This game archive requires the native UnitCap rule.");
	for (const auto& r : rules) {
		// Older games may lack the hooks for a packaged native owner. Resolve the archive default before the usual
		// option precedence, including before H06 validates which native chunks the match requires.
		const std::string marker = Core::Registry::DefaultOnArchiveMarker(r->Key());
		const bool defaultOn = r->info.defaultOn || (vfs != nullptr &&
			vfs->FileExistsInArchive(marker, gameSetup->modName, CVFSHandler::Section::Mod));
		switches.push_back({r->info.name, r->family, r->info.synced, r->info.checkSafe, defaultOn});
	}
	for (const auto& s : switches) {
		if (s.family.empty()) continue;
		const std::string familyOption = Core::Registry::FamilyOption(s.family);
		if (const auto* blocker = Core::Registry::FamilyCheckBlocker(switches, s.family, value(familyOption))) {
			LOG_L(L_FATAL, "[KT1] %s=check, but the family's synced rule %s does not support check mode (RuleInfo.checkSafe; KT1Register.h)", familyOption.c_str(), blocker->name.c_str());
			std::abort();
		}
	}
	Data::ConfigCheck check;
	for (size_t i = 0; i < rules.size(); ++i) {
		auto& r = rules[i];
		const std::string familyValue = r->family.empty() ? std::string() : value(Core::Registry::FamilyOption(r->family));
		const Core::Registry::Resolved resolved = Core::Registry::Resolve(switches[i], value(r->option), familyValue);
		const Rule::Mode mode = resolved.mode;
		if (requiresMatchOptions && r->Key() == "matchoptions" && mode != Rule::Mode::On) {
			throw content_error(std::string("[KT1] This game archive requires native MatchOptions archive v1 in mode on; resolved ")
				+ Rule::ModeName(mode) + ". Use the pre-retirement game to start with MatchOptions off or check.");
		}
		if (requiresUnitCap && r->Key() == "unitcap" && mode != Rule::Mode::On) {
			throw content_error(std::string("[KT1] This game archive requires native UnitCap archive v1 in mode on; resolved ")
				+ Rule::ModeName(mode) + ". Use the pre-retirement game to start with UnitCap off or check.");
		}
		if (resolved.fromFamily && !r->info.synced && Core::Registry::ParseSwitch(familyValue) == Rule::Mode::Check)
			LOG("[KT1] %s: %s=check runs this unsynced rule off (no check: the draw proof is the capture A/B)", r->info.name, Core::Registry::FamilyOption(r->family).c_str());
		if (mode == Rule::Mode::Check && !r->info.checkSafe) {
			// a proof run that believes it is checking and is not is the worst case: stop, never fall back (KT1Register.h)
			LOG_L(L_FATAL, "[KT1] %s: %s=check, but the rule does not support check mode (RuleInfo.checkSafe; KT1Register.h)", r->info.name, r->option.c_str());
			std::abort();
		}
		r->mode = mode;
		r->enabled = Core::Registry::Runs(mode, r->info.runWhenOff);
	}
	// a rule's load may ask another rule's mode (Orders: AMove, Targeting, OrderRules), so every mode is resolved first
	for (auto& r : rules) {
		const Rule::Mode mode = r->mode;
		const bool on = (mode != Rule::Mode::Off);

		if (configSource == Data::Source::Check) Data::CheckRule(*r, check);
		if (on) {
			Data::LoadRule(*r, configSource, Rule::ModeName(mode));
		} else {
			LOG("[KT1] %s v%d off (Lua: %s)%s%s%s mode=off", r->info.name, r->info.version, r->info.replaces,
			    r->family.empty() ? "" : " family=", r->family.c_str(), r->enabled ? "; required work active" : "");
		}
		CTimeProfiler::RegisterTimer(r->timer.c_str());   // the rule outlives the profiler's use of the name
	}
	if (configSource == Data::Source::Check) Data::LogCheck(check);
	if (configSource == Data::Source::Json) Data::StartReload();   // before any rule's Start
	ListPasses();   // LUA-FREE H07: the switches are known; LuaRules reads the list when it loads
}

bool Registry::Runs(const char* name) {
	Registry& reg = Get();
	const Rule* r = reg.Find(name);
	if (r == nullptr || reg.inited || gameSetup == nullptr) return r != nullptr && reg.inited && r->mode == Rule::Mode::On;
	const auto& opts = CGameSetup::GetModOptions();
	const auto value = [&opts](const std::string& option) {
		const auto it = opts.find(option);
		return it == opts.end() ? std::string() : std::string(it->second.c_str());
	};
	auto* vfs = CVFSHandler::GetGlobalInstance();
	const bool defaultOn = r->info.defaultOn || (vfs != nullptr &&
		vfs->FileExistsInArchive(Core::Registry::DefaultOnArchiveMarker(r->Key()), gameSetup->modName, CVFSHandler::Section::Mod));
	const Core::Registry::SystemSwitch s{r->info.name, r->family, r->info.synced, r->info.checkSafe, defaultOn};
	const std::string familyValue = r->family.empty() ? std::string() : value(Core::Registry::FamilyOption(r->family));
	return Core::Registry::Resolve(s, value(r->option), familyValue).mode == Rule::Mode::On;
}

void Registry::CheckLoad() {
	Registry& r = Get();
	r.EnsureInit();
	std::vector<Core::Registry::PersistRow> rows;
	for (const auto& rule : r.rules)
		rows.push_back({rule->Info().name, rule->Info().synced, rule->SwitchMode(), rule->Info().persist,
			rule->Info().runWhenOff});
	const std::string m = Core::Registry::LoadBlockMessage(Core::Registry::LoadBlockers(rows));
	if (!m.empty()) throw content_error(m);   // CGame::Load logs it and shows it
}

namespace {
	constexpr int SIZE_BYTES = 4;   // DESIGN: the block's size, a little-endian uint32, written before it
	constexpr uint32_t MAX_BLOCK_BYTES = 1024u * 1024u * 1024u;   // DESIGN: 1 GiB, far above any rule state (about 40 MB at 16,000 units), so a corrupt size is refused
	constexpr char HOST_CHUNK[] = "@SimHost";   // DESIGN: no rule name starts with @
	constexpr uint32_t HOST_VERSION = 1;        // DESIGN: bump when SimEventLog Save changes
	constexpr int HEAD_BYTES = 8;   // DESIGN: the size and the block's magic, read to tell a KT1 block from AI data
	bool SavesState(const Rule& r) { return r.Enabled() && r.Info().synced && r.Info().persist == Core::Registry::Persist::Saved; }
}

void Registry::SaveState(std::ostream& out) {
	std::vector<Core::Registry::Chunk> chunks;
	{   // the sim host's own state: events raised since the last phase took them (LUA-FREE H06)
		Core::Registry::Writer w;
		SimEvents::Save(w);
		chunks.push_back({HOST_CHUNK, HOST_VERSION, w.Bytes()});
		LOG("[KT1] save: %u sim event(s) held", static_cast<unsigned>(SimEvents::Held()));
	}
	for (const auto& r : Get().rules) {
		if (!SavesState(*r)) continue;
		Core::Registry::Writer w;
		r->Save(w);
		chunks.push_back({r->Info().name, r->SaveVersion(), w.Bytes()});
	}
	const std::string block = Core::Registry::WriteBlock(chunks);
	if (block.size() > MAX_BLOCK_BYTES)   // a save the load would refuse is not written
		throw content_error("[KT1] save: the KT1 block is " + std::to_string(block.size()) + " bytes, over the load limit");
	Core::Registry::Writer size;
	size.U32(static_cast<uint32_t>(block.size()));
	out.write(size.Bytes().data(), SIZE_BYTES);
	out.write(block.data(), static_cast<std::streamsize>(block.size()));
	LOG("[KT1] save: %u rule chunk(s), %u bytes", static_cast<unsigned>(chunks.size()), static_cast<unsigned>(block.size()));
}

void Registry::ForEachChunk(const std::function<void(const std::string& name, const std::string& bytes)>& fn) {
	{
		Core::Registry::Writer w;
		SimEvents::Save(w);
		fn(HOST_CHUNK, w.Bytes());
	}
	for (const auto& r : Get().rules) {
		if (!SavesState(*r)) continue;
		Core::Registry::Writer w;
		r->Save(w);
		fn(r->Info().name, w.Bytes());
	}
}

void Registry::LoadState(std::istream& in) {
	// a save from an engine without H06 has no block: rewind, so the AI data after it still reads, and every running
	// Saved rule is then refused below as having no chunk
	std::vector<Core::Registry::Chunk> chunks;
	const std::streampos at = in.tellg();
	std::string head(HEAD_BYTES, char(0));
	in.read(head.data(), HEAD_BYTES);
	Core::Registry::Reader headReader(head);
	const uint32_t n = headReader.U32();
	if (in.gcount() != HEAD_BYTES || headReader.U32() != Core::Registry::BLOCK_MAGIC) {
		in.clear();
		in.seekg(at);
		LOG("[KT1] load: the save has no KT1 block (made by an engine without H06)");
	} else {
		if (n < SIZE_BYTES || n > MAX_BLOCK_BYTES) throw content_error("[KT1] load: the KT1 block is cut short");
		std::string block = head.substr(SIZE_BYTES);
		block.resize(n, char(0));
		in.read(block.data() + SIZE_BYTES, static_cast<std::streamsize>(n) - SIZE_BYTES);
		std::string why;
		if (in.gcount() != static_cast<std::streamsize>(n) - SIZE_BYTES || !Core::Registry::ReadBlock(block, chunks, why))
			throw content_error("[KT1] load: " + (why.empty() ? std::string("the KT1 block is cut short") : why));
	}
	if (!chunks.empty() || at != in.tellg()) {   // a block was read: it must hold the sim host's chunk
		bool host = false;
		for (const Core::Registry::Chunk& c : chunks) host = host || c.name == HOST_CHUNK;
		if (!host) throw content_error("[KT1] load: the KT1 block has no sim host chunk");
	}
	for (const Core::Registry::Chunk& c : chunks) {
		if (c.name != HOST_CHUNK) continue;
		Core::Registry::Reader reader(c.bytes);
		if (c.version != HOST_VERSION || !SimEvents::Load(reader) || !reader.AtEnd())
			throw content_error("[KT1] load: the sim host's events did not read back (another set of event readers?)");
		LOG("[KT1] load: %u sim event(s) held", static_cast<unsigned>(SimEvents::Held()));
	}
	for (const auto& r : Get().rules) {
		if (!SavesState(*r)) continue;
		const bool hasChunk = std::any_of(chunks.begin(), chunks.end(),
			[&r](const Core::Registry::Chunk& chunk) { return chunk.name == r->Info().name; });
		if (!hasChunk && r->LoadWithoutChunk()) continue;
		const std::string problem = Core::Registry::RestoreChunk(chunks, r->Info().name, r->MinLoadVersion(), r->SaveVersion(),
			[&r](Core::Registry::Reader& reader, uint32_t version) { return r->Load(reader, version); });
		if (!problem.empty()) throw content_error("[KT1] load: " + problem);
	}
	LOG("[KT1] load: %u rule chunk(s) read", static_cast<unsigned>(chunks.size()));
}

void Registry::Setup() {
	ENTER_SYNCED_CODE();
	Get().StartSynced();
	LEAVE_SYNCED_CODE();
}

bool Registry::StartSynced() {
	EnsureInit();
	if (!inited || !starts.SetupIfNeeded(rules)) return false;
	PassHost::Start();   // before LuaRules loads
	RunPlan::Start();
	return true;
}

void Registry::StartUnsynced() {
	EnsureInit();
	if (inited) starts.Unsynced(rules);
}

void Registry::GameFrame(int frame) {
	Registry& reg = Get();
	// Setup did it; a path that never ran CGame::Load (or a lost hook line) starts them here, the same on every machine
	if (reg.StartSynced()) LOG_L(L_WARNING, "[KT1] Setup was not called: synced rules start at the first frame");
	reg.StartUnsynced();   // a headless engine draws nothing
	for (auto& r : reg.rules) {
		if (!r->enabled || !r->info.synced) continue;
		ScopedTimer t(hashString(r->timer.c_str()));
		r->GameFrame(frame);
	}
}

void Registry::DrawWorld(bool drawAboveWater) {
	if (!drawAboveWater) return;   // the below-water call of a water pass: the rules draw once, in the last (above-water) pass
	Registry& reg = Get();
	reg.StartUnsynced();
	for (auto& r : reg.rules) {
		if (!r->enabled || r->info.synced) continue;
		ScopedTimer t(hashString(r->timer.c_str()));
		r->DrawWorld();
	}
}

// Spring.KT1.Rules()
static int LuaRules(lua_State* L) {
	Registry& reg = Registry::Get();
	lua_newtable(L);
	int i = 0;
	for (const auto& r : reg.All()) {
		lua_newtable(L);
		lua_pushstring(L, r->Info().name);       lua_setfield(L, -2, "name");
		lua_pushnumber(L, r->Info().version);    lua_setfield(L, -2, "version");
		lua_pushboolean(L, r->Info().synced);    lua_setfield(L, -2, "synced");
		lua_pushstring(L, r->Info().replaces);   lua_setfield(L, -2, "replaces");
		lua_pushboolean(L, r->Enabled());        lua_setfield(L, -2, "enabled");
		lua_pushstring(L, r->OptionKey().c_str()); lua_setfield(L, -2, "option");
		lua_pushstring(L, r->Family().c_str());  lua_setfield(L, -2, "family");
		lua_pushstring(L, r->TimerName().c_str()); lua_setfield(L, -2, "timer");
		lua_rawseti(L, -2, ++i);
	}
	return 1;
}

bool Registry::PlayerMessage(const std::string& msg, int player) {
	Registry& reg = Get();
	for (const auto& r : reg.rules)
		if (r->Enabled() && r->info.synced && r->PlayerMessage(msg, player)) return true;
	return false;
}

bool Registry::SetEnabled(const char* name, bool on) {
	Rule* r = Find(name);
	if (r == nullptr || r->info.synced || r->mode == Rule::Mode::Off)
		return false;   // a synced switch never changes in a run; an off rule never loaded its config or started
	r->enabled = on;
	LOG("[KT1] %s %s at run time (capture)", r->info.name, on ? "enabled" : "disabled");
	return true;
}

// Spring.KT1.IsActive(name): the engine rule replaces its Lua (on; not check, where both run)
void Registry::ListPasses() {
	layerPasses.Clear();
	for (size_t i = 0; i < rules.size(); ++i) {
		const Rule& r = *rules[i];
		if (!r.Enabled() || !r.Info().synced) continue;
		std::vector<Rule::LuaPass> list;
		r.LuaPasses(list);
		for (const Rule::LuaPass& p : list)
			if (!layerPasses.Add(p.name, p.layer, static_cast<int32_t>(i), p.callins, p.shots, p.blasts))
				LOG_L(L_ERROR, "[KT1] %s: pass \"%s\" refused (empty, or the name is taken)", r.Info().name, p.name.c_str());
	}
}

static void PushIds(lua_State* L, const char* key, const std::vector<int32_t>& ids) {
	lua_createtable(L, static_cast<int>(ids.size()), 0);
	for (size_t i = 0; i < ids.size(); ++i) { lua_pushnumber(L, static_cast<float>(ids[i])); lua_rawseti(L, -2, static_cast<int>(i) + 1); }
	lua_setfield(L, -2, key);
}

// Spring.KT1.Passes() -> { {name, layer}, ... } in the gadget handler's order (LUA-FREE H07)
static int LuaPasses(lua_State* L) {
	const auto& all = Registry::Get().Passes().All();
	lua_createtable(L, static_cast<int>(all.size()), 0);
	for (size_t i = 0; i < all.size(); ++i) {
		lua_createtable(L, 0, 3);
		lua_pushstring(L, all[i].name.c_str()); lua_setfield(L, -2, "name");
		lua_pushnumber(L, all[i].layer);        lua_setfield(L, -2, "layer");
		lua_createtable(L, static_cast<int>(all[i].callins.size()), 0);
		for (size_t c = 0; c < all[i].callins.size(); ++c) { lua_pushstring(L, all[i].callins[c].c_str()); lua_rawseti(L, -2, static_cast<int>(c) + 1); }
		lua_setfield(L, -2, "callins");
		PushIds(L, "shots", all[i].shots);
		PushIds(L, "blasts", all[i].blasts);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);
	}
	return 1;
}

// Spring.KT1.RunPass(name, frame): the pass's gadget calls it each frame at its layer; synced Lua only
static int LuaRunPass(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return 0;
	Registry& reg = Registry::Get();
	const Core::Registry::LayerPass* p = reg.Passes().Find(luaL_checkstring(L, 1));
	if (p == nullptr || p->id < 0 || static_cast<size_t>(p->id) >= reg.All().size()) return 0;
	Rule& r = *reg.All()[static_cast<size_t>(p->id)];
	if (!r.Enabled()) return 0;
	ScopedTimer t(hashString(r.TimerName().c_str()));
	r.RunPass(p->name, luaL_checkint(L, 2));
	return 0;
}

// Spring.KT1.PassCall(name, callin, ...): a pass gadget's call-in other than GameFrame; synced Lua only. Returns the rule's
// answer, or nothing (rule off, unknown pass): the pass gadget reads that as no answer.
static int LuaPassCall(lua_State* L) {
	if (!CLuaHandle::GetHandleSynced(L)) return 0;
	Registry& reg = Registry::Get();
	const Core::Registry::LayerPass* p = reg.Passes().Find(luaL_checkstring(L, 1));
	if (p == nullptr || p->id < 0 || static_cast<size_t>(p->id) >= reg.All().size()) return 0;
	Rule& r = *reg.All()[static_cast<size_t>(p->id)];
	if (!r.Enabled()) return 0;
	const std::string callin = luaL_checkstring(L, 2);
	const int top = lua_gettop(L);
	ScopedTimer t(hashString(r.TimerName().c_str()));
	const int n = r.PassCallIn(p->name, callin, L, 3);   // DESIGN: Lua stack index 3, the first call-in argument after the pass name and call-in name
	return (n > 0 && lua_gettop(L) >= top + n) ? n : 0;
}

static int LuaIsActive(lua_State* L) {
	const Rule* r = Registry::Get().Find(luaL_checkstring(L, 1));
	lua_pushboolean(L, r != nullptr && r->Enabled() && r->SwitchMode() == Rule::Mode::On);
	return 1;
}

// Spring.KT1.Enabled(name): the engine rule runs now
static int LuaEnabled(lua_State* L) {
	const Rule* r = Registry::Get().Find(luaL_checkstring(L, 1));
	lua_pushboolean(L, r != nullptr && r->Enabled());
	return 1;
}

// Spring.KT1.Mode(name)
static int LuaMode(lua_State* L) {
	const Rule* r = Registry::Get().Find(luaL_checkstring(L, 1));
	if (r == nullptr) return 0;
	lua_pushstring(L, Rule::ModeName(r->SwitchMode()));
	return 1;
}

// Spring.KT1.ReadNumber(text): the number the data loader gives a float field for this text; nothing when it refuses it
static int LuaReadNumber(lua_State* L) {
	std::size_t length = 0;
	const char* text = luaL_checklstring(L, 1, &length);
	float value = 0.0f;
	if (Data::ReadNumber(std::string_view(text, length), value) != Data::NumberError::Ok) return 0;
	lua_pushnumber(L, value);
	return 1;
}

// Spring.KT1.SetEnabled(name, on): refused from synced Lua and for synced rules
static int LuaSetEnabled(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, Registry::Get().SetEnabled(luaL_checkstring(L, 1), (luaL_checktype(L, 2, LUA_TBOOLEAN), lua_toboolean(L, 2) != 0)));
	return 1;
}

void Registry::PushLua(lua_State* L) {
	Registry& reg = Get();
	reg.EnsureInit();

	lua_pushliteral(L, "KT1");
	lua_newtable(L);
	LuaPushRawNamedCFunc(L, "Rules", LuaRules);
	LuaPushRawNamedCFunc(L, "IsActive", LuaIsActive);
	LuaPushRawNamedCFunc(L, "Passes", LuaPasses);
	LuaPushRawNamedCFunc(L, "RunPass", LuaRunPass);
	LuaPushRawNamedCFunc(L, "PassCall", LuaPassCall);
	PassWatch::PushLua(L);
	LuaPushRawNamedCFunc(L, "Enabled", LuaEnabled);
	LuaPushRawNamedCFunc(L, "Mode", LuaMode);
	LuaPushRawNamedCFunc(L, "SetEnabled", LuaSetEnabled);
	LuaPushRawNamedCFunc(L, "ReadNumber", LuaReadNumber);
	for (auto& r : reg.rules) {
		lua_pushstring(L, r->info.name);
		lua_newtable(L);
		r->PushLua(L);   // the rule's functions: present when it is off too, so callers may ask it for state (each checks Enabled)
		lua_rawset(L, -3);
	}
	LobbySwitches::PushLua(L);
	FrameCount::PushLua(L);   // Spring.KT1.FrameCount (dev counters, unsynced)
	lua_rawset(L, -3);
}

} // namespace KT1
